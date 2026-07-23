// Copyright Gradientspace Corp. All Rights Reserved.

#include "StableDiffusionCppSubsystem.h"
#include "StableDiffusionCpp.h"
#include "MLWeightsDownloaderSubsystem.h"

#include "Engine/Engine.h"
#include "Async/Async.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/Event.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "RHI.h"
#include "RHIStats.h"

#include <atomic>

THIRD_PARTY_INCLUDES_START
#include "stable-diffusion.h"
THIRD_PARTY_INCLUDES_END

// See StableDiffusionCpp.cpp for the full rationale. 0 (no prebuilt binaries) compiles out
// every sd_* call in this file so the module links; RunOne then fails every request with a
// "library not built" log. The cached sd_ctx_t* member stays declared (stable-diffusion.h is
// present, so the forward-declared type resolves) — only the calls are gated.
#ifndef SD_CPP_HAVE_LIB
#define SD_CPP_HAVE_LIB 0
#endif

DEFINE_LOG_CATEGORY_STATIC(LogStableDiffusionCppSubsystem, Log, All);


namespace
{
	// === Per-model weights catalog ===
	// Each entry maps to one slot in sd_ctx_params_t. Local filenames are flattened
	// (no subdirectories) so they all live side-by-side under MLWeightsDownloader's
	// shared Weights/ dir; URLs preserve the source repo's layout.

	enum class ESDWeightsRole : uint8
	{
		Model,            // sd_ctx_params_t::model_path (single-file SD/SDXL)
		DiffusionModel,   // sd_ctx_params_t::diffusion_model_path (DiT-only file)
		VAE,              // sd_ctx_params_t::vae_path
		TextEncoderLLM,   // sd_ctx_params_t::llm_path (Z-Image / Qwen3 etc.)
		CLIP_L,           // sd_ctx_params_t::clip_l_path (Flux et al.)
		T5XXL,            // sd_ctx_params_t::t5xxl_path (Flux et al.)
	};

	struct FSDWeightsFile
	{
		ESDWeightsRole Role;
		const TCHAR* Filename;  // local filename under the shared Weights/ dir
		const TCHAR* URL;       // full HTTP(S) URL
	};

	const FSDWeightsFile* GetSDCatalog(ESDModel Model, int32& OutCount)
	{
		switch (Model)
		{
			case ESDModel::SDXLTurbo:
			{
				static const FSDWeightsFile Files[] = {
					{ ESDWeightsRole::Model,
					  TEXT("sd_xl_turbo_1.0_fp16.safetensors"),
					  TEXT("https://huggingface.co/stabilityai/sdxl-turbo/resolve/main/sd_xl_turbo_1.0_fp16.safetensors") },
				};
				OutCount = UE_ARRAY_COUNT(Files);
				return Files;
			}
			case ESDModel::SDTurbo:
			{
				static const FSDWeightsFile Files[] = {
					{ ESDWeightsRole::Model,
					  TEXT("sd_turbo.safetensors"),
					  TEXT("https://huggingface.co/stabilityai/sd-turbo/resolve/main/sd_turbo.safetensors") },
				};
				OutCount = UE_ARRAY_COUNT(Files);
				return Files;
			}
			case ESDModel::FluxKlein4B:
			{
				// FLUX.2-klein-4B is the small distilled FLUX.2 variant (4 steps, cfg=1.0).
				// All three components are Apache 2.0, making this the commercially
				// shippable Flux option (vs FLUX.1-schnell whose VAE is gated under the
				// BFL non-commercial license, and FLUX.2-dev / klein-9B which are NC).
				//   DiT  — leejet's FLUX.2-klein-4B-GGUF, Q4_0 (smallest available; the
				//          repo currently has no K-quants).
				//   VAE  — black-forest-labs/FLUX.2-small-decoder (Apache 2.0). Loaded
				//          from the diffusers-canonical diffusion_pytorch_model.safetensors;
				//          renamed locally so the filename describes what it is.
				//   LLM  — unsloth's Qwen3-4B Q4_K_M GGUF. NOTE: this is the standard
				//          Qwen3-4B (post-trained), distinct from the -Instruct-2507
				//          variant we use for Z-Image — different weights, both Apache 2.0.
				static const FSDWeightsFile Files[] = {
					{ ESDWeightsRole::DiffusionModel,
					  TEXT("flux-2-klein-4b-Q4_0.gguf"),
					  TEXT("https://huggingface.co/leejet/FLUX.2-klein-4B-GGUF/resolve/main/flux-2-klein-4b-Q4_0.gguf") },
					{ ESDWeightsRole::VAE,
					  TEXT("flux2_small_decoder.safetensors"),
					  TEXT("https://huggingface.co/black-forest-labs/FLUX.2-small-decoder/resolve/main/diffusion_pytorch_model.safetensors") },
					{ ESDWeightsRole::TextEncoderLLM,
					  TEXT("Qwen3-4B-Q4_K_M.gguf"),
					  TEXT("https://huggingface.co/unsloth/Qwen3-4B-GGUF/resolve/main/Qwen3-4B-Q4_K_M.gguf") },
				};
				OutCount = UE_ARRAY_COUNT(Files);
				return Files;
			}
			case ESDModel::FluxSchnell:
			{
				// FLUX.1-schnell needs four files. Per leejet's docs/flux.md the
				// canonical low-VRAM recipe is: GGUF DiT + Flux ae VAE + clip_l +
				// t5xxl_fp16, with --clip-on-cpu (because t5xxl alone is ~9.5 GB and
				// would otherwise dominate VRAM). leejet's chart pegs Q4_K at ~6.4 GB
				// peak VRAM with --clip-on-cpu, which fits comfortably on 8 GB. Drop
				// to flux1-schnell-q3_k.gguf (~4.9 GB) for genuine 6 GB cards.
				// VAE URL is the same Comfy-Org redistribution we use for Z-Image
				// (same Flux autoencoder file); kept under a different local filename
				// so the two model paths don't trip on each other.
				static const FSDWeightsFile Files[] = {
					{ ESDWeightsRole::DiffusionModel,
					  TEXT("flux1-schnell-q4_k.gguf"),
					  TEXT("https://huggingface.co/leejet/FLUX.1-schnell-gguf/resolve/main/flux1-schnell-q4_k.gguf") },
					{ ESDWeightsRole::VAE,
					  TEXT("flux_ae.safetensors"),
					  TEXT("https://huggingface.co/Comfy-Org/z_image_turbo/resolve/main/split_files/vae/ae.safetensors") },
					{ ESDWeightsRole::CLIP_L,
					  TEXT("clip_l.safetensors"),
					  TEXT("https://huggingface.co/comfyanonymous/flux_text_encoders/resolve/main/clip_l.safetensors") },
					{ ESDWeightsRole::T5XXL,
					  TEXT("t5xxl_fp16.safetensors"),
					  TEXT("https://huggingface.co/comfyanonymous/flux_text_encoders/resolve/main/t5xxl_fp16.safetensors") },
				};
				OutCount = UE_ARRAY_COUNT(Files);
				return Files;
			}
			case ESDModel::FluxKontextDev:
			{
				// FLUX.1-Kontext-dev is BFL's dedicated image-edit model — same 12B DiT
				// architecture as FLUX.1-dev, so the file recipe matches FluxSchnell:
				// GGUF DiT + Flux ae VAE + clip_l + t5xxl. The VAE/CLIP/T5 filenames are
				// byte-identical to the schnell entry, so MLWeightsDownloader dedups them
				// by URL — only the DiT is a genuinely new download for schnell users.
				//   DiT  — QuantStack's FLUX.1-Kontext-dev-GGUF. BFL's own repo gates
				//          downloads behind a license click-through (HTTP 401 unauthenticated),
				//          same problem noted for the Flux VAE below; QuantStack is an
				//          ungated mirror so the auto-downloader works. The quant scales
				//          with VRAM: Q3_K_M (~5.4 GB) on <=8 GB cards for headroom, Q4_K_M
				//          (~6.9 GB, better quality) above. Selection is deterministic for a
				//          given VRAM state, so BlockingEnsureWeights (download) and
				//          EnsureContext (path assignment) always agree on the same file.
				// LICENSE: FLUX.1-dev Non-Commercial License — not commercially shippable
				//          (unlike FluxKlein4B). Surfaced to the user in the model picker.
				// Unlike the turbo variants this is guidance-distilled: it needs ~20 steps
				// and a distilled_guidance of ~2.5 (see GetDefaults), and runs CLIP/T5 on
				// CPU (see keep_clip_on_cpu in EnsureContext) exactly like schnell.
				const ESDVRAMTier Tier = UStableDiffusionCppSubsystem::GetSystemVRAMTier();
				// None (unknown VRAM, ==0) sorts below GB8, so it conservatively picks Q3.
				const bool bSmallVRAM =
					static_cast<uint8>(Tier) <= static_cast<uint8>(ESDVRAMTier::GB8);

				static const FSDWeightsFile FilesQ3[] = {
					{ ESDWeightsRole::DiffusionModel,
					  TEXT("flux1-kontext-dev-Q3_K_M.gguf"),
					  TEXT("https://huggingface.co/QuantStack/FLUX.1-Kontext-dev-GGUF/resolve/main/flux1-kontext-dev-Q3_K_M.gguf") },
					{ ESDWeightsRole::VAE,
					  TEXT("flux_ae.safetensors"),
					  TEXT("https://huggingface.co/Comfy-Org/z_image_turbo/resolve/main/split_files/vae/ae.safetensors") },
					{ ESDWeightsRole::CLIP_L,
					  TEXT("clip_l.safetensors"),
					  TEXT("https://huggingface.co/comfyanonymous/flux_text_encoders/resolve/main/clip_l.safetensors") },
					{ ESDWeightsRole::T5XXL,
					  TEXT("t5xxl_fp16.safetensors"),
					  TEXT("https://huggingface.co/comfyanonymous/flux_text_encoders/resolve/main/t5xxl_fp16.safetensors") },
				};
				static const FSDWeightsFile FilesQ4[] = {
					{ ESDWeightsRole::DiffusionModel,
					  TEXT("flux1-kontext-dev-Q4_K_M.gguf"),
					  TEXT("https://huggingface.co/QuantStack/FLUX.1-Kontext-dev-GGUF/resolve/main/flux1-kontext-dev-Q4_K_M.gguf") },
					{ ESDWeightsRole::VAE,
					  TEXT("flux_ae.safetensors"),
					  TEXT("https://huggingface.co/Comfy-Org/z_image_turbo/resolve/main/split_files/vae/ae.safetensors") },
					{ ESDWeightsRole::CLIP_L,
					  TEXT("clip_l.safetensors"),
					  TEXT("https://huggingface.co/comfyanonymous/flux_text_encoders/resolve/main/clip_l.safetensors") },
					{ ESDWeightsRole::T5XXL,
					  TEXT("t5xxl_fp16.safetensors"),
					  TEXT("https://huggingface.co/comfyanonymous/flux_text_encoders/resolve/main/t5xxl_fp16.safetensors") },
				};

				if (bSmallVRAM) { OutCount = UE_ARRAY_COUNT(FilesQ3); return FilesQ3; }
				OutCount = UE_ARRAY_COUNT(FilesQ4);
				return FilesQ4;
			}
			case ESDModel::FluxFillDev:
			{
				// FLUX.1-Fill-dev is BFL's dedicated masked-inpaint model — same 12B DiT
				// architecture as FLUX.1-dev / Kontext-dev, but trained with the 9-channel
				// concat input that stable-diffusion.cpp routes through the VERSION_FLUX_FILL
				// branch (see stable-diffusion.cpp:3918). File recipe is identical to
				// FluxKontextDev — only the DiT is genuinely new; VAE+CLIP-L+T5-XXL are
				// deduped by URL with whatever Kontext-dev already pulled.
				//   DiT  — second-state/FLUX.1-Fill-dev-GGUF mirror. QuantStack (the host we
				//          use for Kontext-dev) doesn't carry Fill-dev; verified 2026-06.
				//          second-state uses the bare `_K` ggml suffix (no `_M`) but the
				//          variants are functionally the medium k-quants — Q3_K is 5.36 GB,
				//          Q4_K is 6.93 GB, matching what `_K_M` would have been from a
				//          city96-style mirror. Quant scales with VRAM: Q3_K on <=8 GB cards,
				//          Q4_K above. Deterministic per VRAM state so download and
				//          context-build agree on the same file.
				// LICENSE: FLUX.1-dev Non-Commercial License — not commercially shippable
				//          (same caveat as FluxKontextDev). Surfaced to user in model picker.
				// Like the other Flux-dev variants, runs CLIP/T5 on CPU (see keep_clip_on_cpu
				// in EnsureContext), and is guidance-distilled (~20 steps, distilled_guidance
				// ~30 — BFL's recommendation for Fill-dev is higher than Kontext-dev's 2.5).
				const ESDVRAMTier Tier = UStableDiffusionCppSubsystem::GetSystemVRAMTier();
				const bool bSmallVRAM =
					static_cast<uint8>(Tier) <= static_cast<uint8>(ESDVRAMTier::GB8);

				static const FSDWeightsFile FilesQ3[] = {
					{ ESDWeightsRole::DiffusionModel,
					  TEXT("flux1-fill-dev-Q3_K.gguf"),
					  TEXT("https://huggingface.co/second-state/FLUX.1-Fill-dev-GGUF/resolve/main/flux1-fill-dev-Q3_K.gguf") },
					{ ESDWeightsRole::VAE,
					  TEXT("flux_ae.safetensors"),
					  TEXT("https://huggingface.co/Comfy-Org/z_image_turbo/resolve/main/split_files/vae/ae.safetensors") },
					{ ESDWeightsRole::CLIP_L,
					  TEXT("clip_l.safetensors"),
					  TEXT("https://huggingface.co/comfyanonymous/flux_text_encoders/resolve/main/clip_l.safetensors") },
					{ ESDWeightsRole::T5XXL,
					  TEXT("t5xxl_fp16.safetensors"),
					  TEXT("https://huggingface.co/comfyanonymous/flux_text_encoders/resolve/main/t5xxl_fp16.safetensors") },
				};
				static const FSDWeightsFile FilesQ4[] = {
					{ ESDWeightsRole::DiffusionModel,
					  TEXT("flux1-fill-dev-Q4_K.gguf"),
					  TEXT("https://huggingface.co/second-state/FLUX.1-Fill-dev-GGUF/resolve/main/flux1-fill-dev-Q4_K.gguf") },
					{ ESDWeightsRole::VAE,
					  TEXT("flux_ae.safetensors"),
					  TEXT("https://huggingface.co/Comfy-Org/z_image_turbo/resolve/main/split_files/vae/ae.safetensors") },
					{ ESDWeightsRole::CLIP_L,
					  TEXT("clip_l.safetensors"),
					  TEXT("https://huggingface.co/comfyanonymous/flux_text_encoders/resolve/main/clip_l.safetensors") },
					{ ESDWeightsRole::T5XXL,
					  TEXT("t5xxl_fp16.safetensors"),
					  TEXT("https://huggingface.co/comfyanonymous/flux_text_encoders/resolve/main/t5xxl_fp16.safetensors") },
				};

				if (bSmallVRAM) { OutCount = UE_ARRAY_COUNT(FilesQ3); return FilesQ3; }
				OutCount = UE_ARRAY_COUNT(FilesQ4);
				return FilesQ4;
			}
			case ESDModel::SD2Inpaint:
			{
				// SD2-inpainting: single monolithic checkpoint with U-Net + VAE + OpenCLIP-H
				// all baked in (no separate role files needed). The official stabilityai repo
				// is gated; webui/stable-diffusion-2-inpainting is an ungated community mirror
				// of the same file (verified 2026-06: HTTP 302 → CDN, 5.21 GB).
				//
				// Routes through stable-diffusion.cpp's SD-family inpaint branch at line 3937
				// (concat(latent_mask, masked_init_latent) into the 9-channel U-Net input).
				// Much smaller than Fill-dev (~4 GB peak VRAM at fp16 vs Q3_K's ~5.4 GB), at
				// the cost of meaningfully worse quality and prompt adherence.
				static const FSDWeightsFile Files[] = {
					{ ESDWeightsRole::Model,
					  TEXT("sd-v2-inpainting-ema.safetensors"),
					  TEXT("https://huggingface.co/webui/stable-diffusion-2-inpainting/resolve/main/512-inpainting-ema.safetensors") },
				};
				OutCount = UE_ARRAY_COUNT(Files);
				return Files;
			}
			case ESDModel::ZImageTurbo:
			{
				// Z-Image-Turbo needs three files. Sources chosen to be non-gated so the
				// auto-downloader works without HF auth:
				//   DiT  — leejet's own Z-Image-Turbo-GGUF distribution (Q4_K).
				//   VAE  — the Flux autoencoder, redistributed via Comfy-Org's z_image_turbo
				//          bundle. leejet's docs/z_image.md technically points at
				//          black-forest-labs/FLUX.1-schnell, but that repo gates downloads
				//          behind a HuggingFace license click-through (returns HTTP 401 to
				//          unauthenticated GETs). The Comfy-Org file is the same Flux VAE.
				//   LLM  — unsloth's Q4_K_M GGUF Qwen3-4B-Instruct, matching the DiT's
				//          quantization tier. NOTE: do NOT use Comfy-Org's
				//          qwen_3_4b_fp8_mixed.safetensors — leejet's Qwen3 loader doesn't
				//          parse the ComfyUI mixed-precision packaging and mis-detects
				//          n_intermediate (manifests as "[9728, 2560] vs [1, 2560]").
				static const FSDWeightsFile Files[] = {
					{ ESDWeightsRole::DiffusionModel,
					  TEXT("z_image_turbo-Q4_K.gguf"),
					  TEXT("https://huggingface.co/leejet/Z-Image-Turbo-GGUF/resolve/main/z_image_turbo-Q4_K.gguf") },
					{ ESDWeightsRole::VAE,
					  TEXT("z_image_ae.safetensors"),
					  TEXT("https://huggingface.co/Comfy-Org/z_image_turbo/resolve/main/split_files/vae/ae.safetensors") },
					{ ESDWeightsRole::TextEncoderLLM,
					  TEXT("Qwen3-4B-Instruct-2507-Q4_K_M.gguf"),
					  TEXT("https://huggingface.co/unsloth/Qwen3-4B-Instruct-2507-GGUF/resolve/main/Qwen3-4B-Instruct-2507-Q4_K_M.gguf") },
				};
				OutCount = UE_ARRAY_COUNT(Files);
				return Files;
			}
		}
		OutCount = 0;
		return nullptr;
	}

	TArray<FSDWeightsFile> GetSDFilesFor(ESDModel Model)
	{
		int32 Count = 0;
		const FSDWeightsFile* Files = GetSDCatalog(Model, Count);
		TArray<FSDWeightsFile> Out;
		Out.Append(Files, Count);
		return Out;
	}


	// Guarded because GetDefaults (below) is referenced only from RunOne, which is
	// compiled out when SD_CPP_HAVE_LIB is 0 — leaving these as unreferenced
	// anonymous-namespace symbols would trip C4505 (warning-as-error). sample_method_t
	// and the *_SAMPLE_METHOD enums come from stable-diffusion.h, which is always present.
#if SD_CPP_HAVE_LIB
	struct FModelDefaults
	{
		int32 Width;
		int32 Height;
		int32 Steps;
		float CfgScale;
		sample_method_t Sampler;
		// Flux-dev-family distilled guidance (sd_guidance_params_t::distilled_guidance).
		// 0 → leave at sd_img_gen_params_init's default; only the guidance-distilled
		// FLUX.1-dev/Kontext path sets this. The turbo/schnell variants ignore it.
		float DistilledGuidance = 0.0f;
	};

	// Per-model fallbacks for any field left at its sentinel value in FSDTxt2ImgOptions.
	// All current entries are turbo/distilled variants → cfg=1.0. Flux uses plain EULER
	// per leejet's docs/flux.md; the others use EULER_A.
	FModelDefaults GetDefaults(ESDModel Model)
	{
		switch (Model)
		{
			case ESDModel::SDTurbo:     return { 512, 512, 1, 1.0f, EULER_A_SAMPLE_METHOD };
			case ESDModel::ZImageTurbo: return { 512, 512, 8, 1.0f, EULER_A_SAMPLE_METHOD };
			case ESDModel::FluxSchnell: return { 512, 512, 4, 1.0f, EULER_SAMPLE_METHOD };
			case ESDModel::FluxKlein4B: return { 512, 512, 4, 1.0f, EULER_SAMPLE_METHOD };
			// Kontext-dev is guidance-distilled, not timestep-distilled: it needs real
			// step counts (~20) and a distilled guidance of ~2.5 (BFL's recommended
			// value), with true CFG (txt_cfg) left at 1.0. EULER, like the other Flux.
			case ESDModel::FluxKontextDev: return { 512, 512, 20, 1.0f, EULER_SAMPLE_METHOD, 2.5f };
			// Fill-dev is also guidance-distilled (same 12B DiT base as Kontext-dev),
			// but BFL's recommended distilled_guidance is higher — 30 is the value from
			// the diffusers FluxFillPipeline default. ~20 steps, EULER, txt_cfg=1.0.
			case ESDModel::FluxFillDev:    return { 512, 512, 20, 1.0f, EULER_SAMPLE_METHOD, 30.0f };
			// SD2-inpainting: classical (non-distilled) SD2 U-Net, needs real CFG. 7.5 is
			// the canonical SD1/2 default. EULER_A converges nicely at 25 steps for inpaint;
			// distilled_guidance left at sentinel (only Flux-dev variants read it).
			case ESDModel::SD2Inpaint:     return { 512, 512, 25, 7.5f, EULER_A_SAMPLE_METHOD };
			case ESDModel::SDXLTurbo:
			default:                    return { 512, 512, 4, 1.0f, EULER_A_SAMPLE_METHOD };
		}
	}
#endif // SD_CPP_HAVE_LIB
}


/**
 * Worker that owns the cached sd_ctx_t and pumps the request queue. Lives entirely
 * on its own dedicated thread; the game thread only touches it through the
 * synchronized Enqueue/RequestStop entry points.
 */
class UStableDiffusionCppSubsystem::FWorker : public FRunnable
{
public:
	// Mode selector for RunOne. Determines how InputImage / MaskImage are interpreted.
	enum class ERequestMode : uint8
	{
		Txt2Img,   // InputImage / MaskImage unused
		ImgEdit,   // InputImage → ref_images[0]; MaskImage unused
		Inpaint,   // InputImage → init_image; MaskImage → mask_image; strength=1.0
	};

	struct FRequest
	{
		FString Prompt;
		FSDTxt2ImgOptions Options;
		ERequestMode Mode = ERequestMode::Txt2Img;
		// Used by ImgEdit (→ ref_images) and Inpaint (→ init_image). Empty for Txt2Img.
		FImage InputImage;
		// Used only by Inpaint (→ mask_image). White-where-repaint, black-where-preserve;
		// the worker reads the red channel only.
		FImage MaskImage;
		FTxt2ImgComplete OnComplete;
	};

	explicit FWorker(UStableDiffusionCppSubsystem* InOwner)
		: OwnerWeak(InOwner)
	{
		WakeEvent = FPlatformProcess::GetSynchEventFromPool(/*bIsManualReset=*/false);
	}

	virtual ~FWorker()
	{
		if (WakeEvent) {
			FPlatformProcess::ReturnSynchEventToPool(WakeEvent);
			WakeEvent = nullptr;
		}
	}

	void Enqueue(FRequest&& Req)
	{
		{
			FScopeLock Lock(&QueueLock);
			Queue.Add(MoveTemp(Req));
		}
		PendingCount.fetch_add(1, std::memory_order_relaxed);
		if (WakeEvent) WakeEvent->Trigger();
	}

	int32 GetPendingCount() const
	{
		return PendingCount.load(std::memory_order_relaxed);
	}

	void RequestStop()
	{
		bShutdown.store(true, std::memory_order_release);
		if (WakeEvent) WakeEvent->Trigger();

		// Unblock any in-flight download wait. Held under a lock so we don't race
		// with BlockingEnsureWeights publishing/clearing the coord pointer.
		FScopeLock L(&InFlightLock);
		if (InFlightDownload.IsValid() && InFlightDownload->Event) {
			InFlightDownload->Event->Trigger();
		}
	}

	void SetFreeContextAfterEachGeneration(bool bFree)
	{
		bFreeContextAfterEachGen.store(bFree, std::memory_order_relaxed);
	}

	bool GetFreeContextAfterEachGeneration() const
	{
		return bFreeContextAfterEachGen.load(std::memory_order_relaxed);
	}

	//~ Begin FRunnable
	virtual uint32 Run() override
	{
		while (!bShutdown.load(std::memory_order_acquire))
		{
			FRequest Current;
			bool bGotOne = false;
			{
				FScopeLock Lock(&QueueLock);
				if (Queue.Num() > 0) {
					Current = MoveTemp(Queue[0]);
					Queue.RemoveAt(0);
					bGotOne = true;
				}
			}

			if (!bGotOne) {
				if (WakeEvent) WakeEvent->Wait();
				continue;
			}

			FImage Result;
			const bool bOk = RunOne(Current, Result);
			PendingCount.fetch_sub(1, std::memory_order_relaxed);

			if (bFreeContextAfterEachGen.load(std::memory_order_relaxed) && CachedCtx) {
#if SD_CPP_HAVE_LIB
				free_sd_ctx(CachedCtx);
#endif
				CachedCtx = nullptr;
				CachedModel.Reset();
				bCachedCtxFailed = false;
			}

			if (!bShutdown.load(std::memory_order_acquire) && Current.OnComplete) {
				FTxt2ImgComplete Callback = MoveTemp(Current.OnComplete);
				FImage Moved = MoveTemp(Result);
				AsyncTask(ENamedThreads::GameThread,
					[bOk, Img = MoveTemp(Moved), CB = MoveTemp(Callback)]() mutable {
						CB(bOk, Img);
					});
			}
		}

		// Free the native context on the worker thread that created it, before exiting.
		if (CachedCtx) {
#if SD_CPP_HAVE_LIB
			free_sd_ctx(CachedCtx);
#endif
			CachedCtx = nullptr;
		}
		return 0;
	}

	virtual void Stop() override { RequestStop(); }
	//~ End FRunnable

private:
	TWeakObjectPtr<UStableDiffusionCppSubsystem> OwnerWeak;

	FCriticalSection QueueLock;
	TArray<FRequest> Queue;	// guarded by QueueLock

	FEvent* WakeEvent = nullptr;	// auto-reset; pulse each Enqueue / RequestStop
	std::atomic<bool> bShutdown{ false };
	std::atomic<int32> PendingCount{ 0 };

	/**
	 * Per-download coordination: shared between the worker (which waits on Event) and
	 * the HTTP completion lambda (which triggers it). Holding this in a TSharedRef on
	 * both sides means the FEvent outlives whichever side finishes last, so the
	 * worker can safely shut down with a lambda still in flight on the game thread.
	 */
	struct FDownloadCoord
	{
		FEvent* Event = nullptr;
		std::atomic<bool> bOk{ false };
		// Every URL in the batch this worker is currently blocked on, set by
		// BlockingEnsureWeights before publishing the coord; read by the subsystem's
		// CancelInFlightDownload so it can cancel each ML request individually.
		// Multi-entry for SD because some models pull a clip / vae / lora file
		// alongside the diffusion weights.
		TArray<FString> URLs;

		FDownloadCoord()
		{
			Event = FPlatformProcess::GetSynchEventFromPool(/*bIsManualReset=*/true);
		}
		~FDownloadCoord()
		{
			if (Event) {
				FPlatformProcess::ReturnSynchEventToPool(Event);
				Event = nullptr;
			}
		}
	};
	mutable FCriticalSection InFlightLock;
	TSharedPtr<FDownloadCoord> InFlightDownload;  // guarded by InFlightLock

public:
	// URLs of the batch currently in flight (empty if no download is active). Used
	// by the subsystem's CancelInFlightDownload to drive per-URL ML cancellation.
	TArray<FString> GetInFlightDownloadURLs() const
	{
		FScopeLock L(&InFlightLock);
		return InFlightDownload.IsValid() ? InFlightDownload->URLs : TArray<FString>();
	}

private:

	sd_ctx_t* CachedCtx = nullptr;
	TOptional<ESDModel> CachedModel;
	bool bCachedLowVRAM = false;
	bool bCachedCtxFailed = false;

	std::atomic<bool> bFreeContextAfterEachGen{ false };

	/**
	 * Block the worker until every file required by Model is on disk. Dispatches the
	 * download from the game thread (the MLWeightsDownloader subsystem and HTTP module
	 * both need it), forwards lifecycle events out through the subsystem's multicast
	 * delegate, and waits on the coord's event.
	 */
	bool BlockingEnsureWeights(ESDModel Model)
	{
		TSharedRef<FDownloadCoord> Coord = MakeShared<FDownloadCoord>();

		// Build the per-file request list from the SD catalog. The MLWeightsDownloader
		// dedups by URL across all callers, so two SD models that share a file (or
		// SD + ONNX requesting the same URL) will only fetch it once.
		const TArray<FSDWeightsFile> Files = GetSDFilesFor(Model);
		TArray<FMLDownloadRequest> Requests;
		Requests.Reserve(Files.Num());
		Coord->URLs.Reserve(Files.Num());
		for (const FSDWeightsFile& F : Files) {
			FMLDownloadRequest R;
			R.URL = F.URL;
			R.Filename = F.Filename;
			Coord->URLs.Add(F.URL);  // recorded before publish so CancelInFlightDownload sees the full batch
			Requests.Add(MoveTemp(R));
		}

		{
			FScopeLock L(&InFlightLock);
			InFlightDownload = Coord;
		}

		TWeakObjectPtr<UStableDiffusionCppSubsystem> OwnerCopy = OwnerWeak;
		AsyncTask(ENamedThreads::GameThread, [Coord, OwnerCopy, Requests = MoveTemp(Requests)]() mutable {
			UMLWeightsDownloaderSubsystem* MLDS = UMLWeightsDownloaderSubsystem::Get();
			if (!MLDS) {
				UE_LOG(LogStableDiffusionCppSubsystem, Error,
					TEXT("MLWeightsDownloader subsystem unavailable"));
				Coord->bOk.store(false, std::memory_order_release);
				if (Coord->Event) Coord->Event->Trigger();
				return;
			}

			MLDS->EnsureFilesDownloaded(MoveTemp(Requests),
				[Coord, OwnerCopy](const FMLWeightsDownloadEvent& E)
				{
					if (UStableDiffusionCppSubsystem* SS = OwnerCopy.Get())
						SS->BroadcastDownloadEvent(E);

					if (E.Status == EMLDownloadStatus::Completed) {
						Coord->bOk.store(true, std::memory_order_release);
						if (Coord->Event) Coord->Event->Trigger();
					}
					else if (E.Status == EMLDownloadStatus::Failed) {
						Coord->bOk.store(false, std::memory_order_release);
						if (Coord->Event) Coord->Event->Trigger();
					}
				});
		});

		Coord->Event->Wait();

		{
			FScopeLock L(&InFlightLock);
			InFlightDownload.Reset();
		}
		return Coord->bOk.load(std::memory_order_acquire);
	}

	/** Apply a downloaded file's local path to the matching sd_ctx_params_t slot. */
	static void AssignFilePath(sd_ctx_params_t& OutParams, const FSDWeightsFile& File,
	                           const FTCHARToUTF8& PathUtf8)
	{
		switch (File.Role)
		{
			case ESDWeightsRole::Model:           OutParams.model_path           = PathUtf8.Get(); break;
			case ESDWeightsRole::DiffusionModel:  OutParams.diffusion_model_path = PathUtf8.Get(); break;
			case ESDWeightsRole::VAE:             OutParams.vae_path             = PathUtf8.Get(); break;
			case ESDWeightsRole::TextEncoderLLM:  OutParams.llm_path             = PathUtf8.Get(); break;
			case ESDWeightsRole::CLIP_L:          OutParams.clip_l_path          = PathUtf8.Get(); break;
			case ESDWeightsRole::T5XXL:           OutParams.t5xxl_path           = PathUtf8.Get(); break;
		}
	}

	bool EnsureContext(ESDModel RequestedModel, bool bLowVRAM)
	{
#if !SD_CPP_HAVE_LIB
		(void)RequestedModel; (void)bLowVRAM;
		return false;
#else
		if (CachedCtx && CachedModel.IsSet() && CachedModel.GetValue() == RequestedModel
			&& bCachedLowVRAM == bLowVRAM)
			return true;

		// Different model or LowVRAM flag than cached — tear down and rebuild.
		// NOTE: leejet/stable-diffusion.cpp issue #223 — building a fresh sd_ctx_t
		// after freeing a previous one can leave TAESD preview broken (black output)
		// even though the new model itself loads cleanly. We don't currently set
		// taesd_path, so this doesn't bite us; revisit when TAESD preview is enabled.
		if (CachedCtx) {
			free_sd_ctx(CachedCtx);
			CachedCtx = nullptr;
			CachedModel.Reset();
		}

		if (bCachedCtxFailed && CachedModel.IsSet() && CachedModel.GetValue() == RequestedModel
			&& bCachedLowVRAM == bLowVRAM)
			return false;

		// Make sure all files required by this model are on disk before touching native.
		// Don't sticky-cache this as a failure — HTTP errors are usually transient and
		// the next request should retry the download.
		if (!BlockingEnsureWeights(RequestedModel)) {
			UE_LOG(LogStableDiffusionCppSubsystem, Error,
				TEXT("weights download failed for model %d"), (int)RequestedModel);
			return false;
		}

		// Build path strings; keep the FTCHARToUTF8 instances alive until after new_sd_ctx
		// (the sd_ctx_params_t struct holds raw const char* pointers).
		const TArray<FSDWeightsFile> Files = GetSDFilesFor(RequestedModel);
		TArray<FString> LocalPaths;
		LocalPaths.Reserve(Files.Num());
		TArray<TSharedPtr<FTCHARToUTF8>> PathUtf8s;
		PathUtf8s.Reserve(Files.Num());

		sd_ctx_params_t CtxParams;
		sd_ctx_params_init(&CtxParams);
		CtxParams.n_threads = -1; // auto
		// sd_ctx_params_init defaults this to true (intended for the CLI's one-shot
		// new_sd_ctx → generate_image → free_sd_ctx flow). With it on, generate_image
		// frees the CLIP/VAE/diffusion param buffers as it runs, so the second call
		// on the same context dereferences freed VRAM and crashes on CUDA.
		CtxParams.free_params_immediately = false;

		// For edit- or inpaint-capable models, load the VAE encoder too — kontext-style
		// edit passes the reference image through it, and Fill-style inpaint passes
		// the source image through it. Costs a few hundred MB of weights but avoids
		// needing a separate context for t2i vs edit/inpaint.
		const FSDModelCapabilities ModelCaps = GetModelCapabilities(RequestedModel);
		CtxParams.vae_decode_only = !(ModelCaps.bSupportsImgEdit || ModelCaps.bSupportsInpaint);

		// Tiled, IO-aware attention. Mathematically identical to vanilla attention but
		// avoids materializing the full N×N matrix in memory. Critical for the DiT path
		// (Z-Image at 1024² is otherwise VRAM-bound on attention) and a free win for
		// the SD/SDXL U-Nets — same output, lower peak VRAM, often faster.
		CtxParams.diffusion_flash_attn = true;

		// Low-VRAM mode: weights live in system RAM and are streamed to the GPU per
		// stage; sampling/encoding/decoding all still execute on the GPU. This is the
		// same setup leejet's 4 GB Z-Image recipe uses (`--offload-to-cpu` only). We
		// deliberately do *not* set keep_vae_on_cpu here — that forces VAE to *run*
		// on CPU, which trades a few hundred MB of VRAM for dramatically slower
		// decode. Reserve that for genuinely <4 GB territory, which we don't target.
		CtxParams.offload_params_to_cpu = bLowVRAM;

		// Flux has a T5-XXL text encoder (~9.5 GB at fp16) that would dominate VRAM
		// if it ran on the GPU. Per leejet's docs/flux.md, --clip-on-cpu is the
		// canonical mode and the chart's "6.4 GB Q4_K" figure assumes it's set.
		// Always force CLIP/T5 to CPU for Flux regardless of bLowVRAM. Applies to all
		// full-size T5-XXL models (schnell, Kontext-dev, Fill-dev); klein-4B uses a
		// small Qwen3 LLM and doesn't need this.
		CtxParams.keep_clip_on_cpu = (RequestedModel == ESDModel::FluxSchnell
			|| RequestedModel == ESDModel::FluxKontextDev
			|| RequestedModel == ESDModel::FluxFillDev);

		for (const FSDWeightsFile& File : Files) {
			FString Local = UMLWeightsDownloaderSubsystem::GetFilesystemPathForFilename(FString(File.Filename));
			if (!FPlatformFileManager::Get().GetPlatformFile().FileExists(*Local)) {
				UE_LOG(LogStableDiffusionCppSubsystem, Error,
					TEXT("expected weight file missing after download: %s"), *Local);
				bCachedCtxFailed = true;
				CachedModel = RequestedModel;
				bCachedLowVRAM = bLowVRAM;
				return false;
			}
			LocalPaths.Add(MoveTemp(Local));
			TSharedPtr<FTCHARToUTF8> Utf8 = MakeShared<FTCHARToUTF8>(*LocalPaths.Last());
			PathUtf8s.Add(Utf8);
			AssignFilePath(CtxParams, File, *Utf8);
		}

		sd_ctx_t* Ctx = new_sd_ctx(&CtxParams);
		if (Ctx == nullptr) {
			UE_LOG(LogStableDiffusionCppSubsystem, Error, TEXT("new_sd_ctx failed for model %d"), (int)RequestedModel);
			bCachedCtxFailed = true;
			CachedModel = RequestedModel;
			bCachedLowVRAM = bLowVRAM;
			return false;
		}

		CachedCtx = Ctx;
		CachedModel = RequestedModel;
		bCachedLowVRAM = bLowVRAM;
		bCachedCtxFailed = false;
		return true;
#endif // SD_CPP_HAVE_LIB
	}

	bool RunOne(const FRequest& Req, FImage& OutImage)
	{
#if !SD_CPP_HAVE_LIB
		(void)Req; (void)OutImage;
		UE_LOG(LogStableDiffusionCppSubsystem, Error,
			TEXT("StableDiffusionCpp library not built. Run Plugins/GSMLToolkit/_build_ggml + "
			     "_build_stablediffusioncpp build.bat + install.bat, then rebuild the project."));
		return false;
#else
		FStableDiffusionCppModule& SD = FStableDiffusionCppModule::Get();
		if (!SD.IsLibraryLoaded()) {
			UE_LOG(LogStableDiffusionCppSubsystem, Error, TEXT("Native library not loaded"));
			return false;
		}

		if (!EnsureContext(Req.Options.Model, Req.Options.bLowVRAM))
			return false;

		const FModelDefaults Def = GetDefaults(Req.Options.Model);
		const int32 W = (Req.Options.Width  > 0) ? Req.Options.Width  : Def.Width;
		const int32 H = (Req.Options.Height > 0) ? Req.Options.Height : Def.Height;
		const int32 Steps = (Req.Options.Steps > 0) ? Req.Options.Steps : Def.Steps;
		const float Cfg = (Req.Options.CfgScale > 0.0f) ? Req.Options.CfgScale : Def.CfgScale;
		const int32 Batch = FMath::Max(1, Req.Options.BatchCount);

		const FTCHARToUTF8 PromptUtf8(*Req.Prompt);
		const FTCHARToUTF8 NegUtf8(*Req.Options.NegativePrompt);

		sd_img_gen_params_t GenParams;
		sd_img_gen_params_init(&GenParams);
		GenParams.prompt = PromptUtf8.Get();
		GenParams.negative_prompt = NegUtf8.Get();
		GenParams.width = W;
		GenParams.height = H;
		GenParams.batch_count = Batch;
		GenParams.seed = Req.Options.Seed;
		GenParams.sample_params.sample_method = Def.Sampler;
		GenParams.sample_params.sample_steps = Steps;
		GenParams.sample_params.guidance.txt_cfg = Cfg;
		// Guidance-distilled Flux-dev models (Kontext-dev) read distilled_guidance rather
		// than txt_cfg; leave it at the init default for every other model (sentinel 0).
		if (Def.DistilledGuidance > 0.0f)
			GenParams.sample_params.guidance.distilled_guidance = Def.DistilledGuidance;

		// Pixel buffers + sd_image_t structs for ImgEdit / Inpaint paths. Allocated on
		// the stack alongside generate_image so they outlive the call.
		TArray<uint8> InputRGB;       // shared: ImgEdit uses for ref, Inpaint uses for init
		TArray<uint8> MaskRGB;        // Inpaint only
		sd_image_t RefImageSD = {};   // ImgEdit only
		sd_image_t InitImageSD = {};  // Inpaint only
		sd_image_t MaskImageSD = {};  // Inpaint only

		auto ConvertBGRAtoRGB = [](const FImage& In, TArray<uint8>& OutRGB) -> bool
		{
			if (In.Format != ERawImageFormat::BGRA8) {
				UE_LOG(LogStableDiffusionCppSubsystem, Error,
					TEXT("FImage must be ERawImageFormat::BGRA8 (got format %d)"),
					(int)In.Format);
				return false;
			}
			const int64 Pixels = (int64)In.GetWidth() * (int64)In.GetHeight();
			OutRGB.SetNumUninitialized(Pixels * 3);
			const uint8* Src = In.RawData.GetData();
			uint8* Dst = OutRGB.GetData();
			for (int64 i = 0; i < Pixels; ++i) {
				Dst[i * 3 + 0] = Src[i * 4 + 2]; // R ← B-slot
				Dst[i * 3 + 1] = Src[i * 4 + 1]; // G
				Dst[i * 3 + 2] = Src[i * 4 + 0]; // B ← R-slot
			}
			return true;
		};

		if (Req.Mode == ERequestMode::ImgEdit)
		{
			const FSDModelCapabilities EditCaps = UStableDiffusionCppSubsystem::GetModelCapabilities(Req.Options.Model);
			if (!EditCaps.bSupportsImgEdit) {
				UE_LOG(LogStableDiffusionCppSubsystem, Error,
					TEXT("RequestImgEdit: model %d does not support image edit (bSupportsImgEdit=false)"),
					(int)Req.Options.Model);
				return false;
			}
			if (!ConvertBGRAtoRGB(Req.InputImage, InputRGB))
				return false;

			RefImageSD.width = (uint32)Req.InputImage.GetWidth();
			RefImageSD.height = (uint32)Req.InputImage.GetHeight();
			RefImageSD.channel = 3;
			RefImageSD.data = InputRGB.GetData();

			GenParams.ref_images = &RefImageSD;
			GenParams.ref_images_count = 1;
			GenParams.auto_resize_ref_image = true;
		}
		else if (Req.Mode == ERequestMode::Inpaint)
		{
			const FSDModelCapabilities InpaintCaps = UStableDiffusionCppSubsystem::GetModelCapabilities(Req.Options.Model);
			if (!InpaintCaps.bSupportsInpaint) {
				UE_LOG(LogStableDiffusionCppSubsystem, Error,
					TEXT("RequestInpaint: model %d does not support inpaint (bSupportsInpaint=false)"),
					(int)Req.Options.Model);
				return false;
			}
			if (Req.InputImage.GetWidth() != Req.MaskImage.GetWidth()
				|| Req.InputImage.GetHeight() != Req.MaskImage.GetHeight())
			{
				UE_LOG(LogStableDiffusionCppSubsystem, Error,
					TEXT("RequestInpaint: SourceImage (%dx%d) and MaskImage (%dx%d) must have matching dimensions"),
					(int)Req.InputImage.GetWidth(), (int)Req.InputImage.GetHeight(),
					(int)Req.MaskImage.GetWidth(), (int)Req.MaskImage.GetHeight());
				return false;
			}
			if (!ConvertBGRAtoRGB(Req.InputImage, InputRGB))
				return false;
			if (Req.MaskImage.Format != ERawImageFormat::BGRA8) {
				UE_LOG(LogStableDiffusionCppSubsystem, Error,
					TEXT("RequestInpaint: MaskImage must be ERawImageFormat::BGRA8 (got format %d)"),
					(int)Req.MaskImage.Format);
				return false;
			}

			// Mask: 1 channel grayscale (read from the source's red channel, which equals
			// G and B for grayscale masks anyway). White = repaint, black = preserve.
			// leejet's path at stable-diffusion.cpp:3797 calls round() on the mask so any
			// >0.5 pixel snaps to fully-on; sub-mask anti-aliasing is not honored.
			const int64 MaskPixels = (int64)Req.MaskImage.GetWidth() * (int64)Req.MaskImage.GetHeight();
			MaskRGB.SetNumUninitialized(MaskPixels);
			{
				const uint8* Src = Req.MaskImage.RawData.GetData();
				uint8* Dst = MaskRGB.GetData();
				for (int64 i = 0; i < MaskPixels; ++i) {
					Dst[i] = Src[i * 4 + 2]; // R-slot in BGRA (== grayscale value)
				}
			}

			InitImageSD.width = (uint32)Req.InputImage.GetWidth();
			InitImageSD.height = (uint32)Req.InputImage.GetHeight();
			InitImageSD.channel = 3;
			InitImageSD.data = InputRGB.GetData();

			MaskImageSD.width = (uint32)Req.MaskImage.GetWidth();
			MaskImageSD.height = (uint32)Req.MaskImage.GetHeight();
			MaskImageSD.channel = 1;
			MaskImageSD.data = MaskRGB.GetData();

			GenParams.init_image = InitImageSD;
			GenParams.mask_image = MaskImageSD;
			// FLUX_FILL canonical recipe: strength=1.0. The masked init latent is fed into
			// the 9-channel concat input as conditioning, not as a noised denoise starting
			// point — so the standard img2img strength<1.0 t_enc truncation doesn't apply.
			GenParams.strength = 1.0f;

			// Output is forced to the input dimensions for inpaint — the model's output
			// gets composited back over the source, so a size mismatch would mean either
			// a stretched output or a partial paste. Override the model defaults that
			// were computed above.
			GenParams.width  = (int)Req.InputImage.GetWidth();
			GenParams.height = (int)Req.InputImage.GetHeight();
		}

		sd_image_t* Result = generate_image(CachedCtx, &GenParams);
		if (Result == nullptr || Result->data == nullptr) {
			UE_LOG(LogStableDiffusionCppSubsystem, Error, TEXT("generate_image returned null"));
			if (Result) free(Result);
			return false;
		}

		const int32 OutW = (int32)Result->width;
		const int32 OutH = (int32)Result->height;
		const uint32 C = Result->channel;

		bool bOk = false;
		if (C == 3 || C == 4)
		{
			// FImage uses BGRA8 byte layout (matches FColor). SD returns RGB or RGBA;
			// we swap R<->B while copying into OutImage.RawData. Alpha is taken from
			// the source when C == 4, falling back to opaque (0xFF) for 3-channel
			// output (where the model produced no alpha to begin with).
			OutImage.Init(OutW, OutH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			const int64 PixelCount = (int64)OutW * (int64)OutH;
			const uint8* Src = Result->data;
			uint8* Dst = OutImage.RawData.GetData();
			const int32 SrcStride = (int32)C;
			for (int64 i = 0; i < PixelCount; ++i)
			{
				Dst[i * 4 + 0] = Src[i * SrcStride + 2]; // B
				Dst[i * 4 + 1] = Src[i * SrcStride + 1]; // G
				Dst[i * 4 + 2] = Src[i * SrcStride + 0]; // R
				Dst[i * 4 + 3] = (C == 4) ? Src[i * SrcStride + 3] : 0xFF;
			}
			bOk = true;
		}
		else
		{
			UE_LOG(LogStableDiffusionCppSubsystem, Error, TEXT("Unexpected channel count %u"), C);
		}

		free(Result->data);
		free(Result);

		if (bOk)
			UE_LOG(LogStableDiffusionCppSubsystem, Log,
				TEXT("Generated %dx%d image (model=%d, steps=%d, channels=%u)"),
				OutW, OutH, (int)Req.Options.Model, Steps, C);

		return bOk;
#endif // SD_CPP_HAVE_LIB
	}
};


UStableDiffusionCppSubsystem* UStableDiffusionCppSubsystem::Get()
{
	if (!GEngine) return nullptr;
	return GEngine->GetEngineSubsystem<UStableDiffusionCppSubsystem>();
}

FSDModelCapabilities UStableDiffusionCppSubsystem::GetModelCapabilities(ESDModel Model)
{
	FSDModelCapabilities Caps;
	switch (Model)
	{
		case ESDModel::SDTurbo:
			Caps.SupportedSizes = { 256, 512, 1024 };
			Caps.DefaultSize = 512;
			Caps.MinSteps = 1; Caps.MaxSteps = 4; Caps.DefaultSteps = 1;
			Caps.MinCfgScale = 1.0f; Caps.MaxCfgScale = 10.0f; Caps.DefaultCfgScale = 1.0f;
			Caps.RecommendLowVRAMAtOrBelow = ESDVRAMTier::None;	// ~860M U-Net fits anywhere
			break;

		case ESDModel::ZImageTurbo:
			Caps.SupportedSizes = { 512, 1024, 2048 };
			Caps.DefaultSize = 512;
			Caps.MinSteps = 4; Caps.MaxSteps = 16; Caps.DefaultSteps = 8;
			Caps.MinCfgScale = 1.0f; Caps.MaxCfgScale = 10.0f; Caps.DefaultCfgScale = 1.0f;
			Caps.RecommendLowVRAMAtOrBelow = ESDVRAMTier::GB24;	// 6B DiT + Qwen3 LLM, tight even on 24 GB
			break;

		case ESDModel::FluxSchnell:
			Caps.SupportedSizes = { 512, 768, 1024 };
			Caps.DefaultSize = 512;
			Caps.MinSteps = 1; Caps.MaxSteps = 8; Caps.DefaultSteps = 4;
			Caps.MinCfgScale = 1.0f; Caps.MaxCfgScale = 10.0f; Caps.DefaultCfgScale = 1.0f;
			// Q4_K weights peak ~6.4 GB VRAM with keep_clip_on_cpu (which we force on
			// for Flux unconditionally, see EnsureContext). On 8 GB cards it fits but
			// has no margin, so add offload-to-cpu via LowVRAM at GB8. Above that,
			// keep_clip_on_cpu alone is sufficient.
			Caps.RecommendLowVRAMAtOrBelow = ESDVRAMTier::GB8;
			break;

		case ESDModel::FluxKlein4B:
			Caps.SupportedSizes = { 512, 768, 1024 };
			Caps.DefaultSize = 512;
			Caps.MinSteps = 1; Caps.MaxSteps = 8; Caps.DefaultSteps = 4;
			Caps.MinCfgScale = 1.0f; Caps.MaxCfgScale = 10.0f; Caps.DefaultCfgScale = 1.0f;
			// Tiny by Flux standards: Q4_0 DiT is ~2.5 GB and the Qwen3-4B Q4_K_M LLM
			// is ~2.5 GB. Without offload, peak VRAM ~5 GB — comfortable on 8 GB.
			// leejet's docs/flux2.md uses --offload-to-cpu in every klein example for
			// safety, so we mirror that on 8 GB and below.
			Caps.RecommendLowVRAMAtOrBelow = ESDVRAMTier::GB8;
			// klein-4B accepts a kontext-style reference image for editing (-r in
			// leejet's CLI). The same context handles both t2i and edit; we pay a
			// small VRAM cost for the VAE encoder by setting vae_decode_only=false.
			Caps.bSupportsImgEdit = true;
			break;

		case ESDModel::FluxKontextDev:
			Caps.SupportedSizes = { 512, 768, 1024 };
			Caps.DefaultSize = 512;
			// Guidance-distilled, so genuine step counts — not the 1-4 of the turbos.
			// ~20 is the sweet spot; allow down to 8 (faster, lower quality) and up to 40.
			Caps.MinSteps = 8; Caps.MaxSteps = 40; Caps.DefaultSteps = 20;
			// This CfgScale maps to true CFG (txt_cfg); Kontext runs it at 1.0 and steers
			// with distilled_guidance instead (fixed at 2.5 in GetDefaults, not exposed here).
			Caps.MinCfgScale = 1.0f; Caps.MaxCfgScale = 10.0f; Caps.DefaultCfgScale = 1.0f;
			// Same 12B DiT + clip-on-cpu profile as schnell: ~6.4 GB peak at Q4_K, fits
			// 8 GB with offload. Add LowVRAM at GB8.
			Caps.RecommendLowVRAMAtOrBelow = ESDVRAMTier::GB8;
			// The whole point of Kontext: it conditions on a reference image (-r in
			// leejet's CLI) for editing. Same t2i+edit shared context as klein-4B.
			Caps.bSupportsImgEdit = true;
			break;

		case ESDModel::FluxFillDev:
			Caps.SupportedSizes = { 512, 768, 1024 };
			Caps.DefaultSize = 512;
			// Same step / cfg profile as Kontext-dev — both are guidance-distilled FLUX.1-dev
			// derivatives; the difference is what the model conditions on (Fill = init+mask,
			// Kontext = ref). distilled_guidance is the dial (set to 30 in GetDefaults).
			Caps.MinSteps = 8; Caps.MaxSteps = 40; Caps.DefaultSteps = 20;
			Caps.MinCfgScale = 1.0f; Caps.MaxCfgScale = 10.0f; Caps.DefaultCfgScale = 1.0f;
			// Same 12B DiT + clip-on-cpu VRAM profile as Kontext-dev. Q3 fits 8 GB tightly
			// without offload; with LowVRAM at GB8 there's comfortable headroom.
			Caps.RecommendLowVRAMAtOrBelow = ESDVRAMTier::GB8;
			// Drives the masked-inpaint path through RequestInpaint. Sets vae_decode_only=false
			// at context-build so the encoder is loaded for the source image. klein-4B and
			// Kontext-dev are img-edit (bSupportsImgEdit), not inpaint.
			Caps.bSupportsInpaint = true;
			break;

		case ESDModel::SD2Inpaint:
			// SD2 was trained primarily at 512 (the v-prediction 768 variant is a separate
			// checkpoint, not this one). Allow 256 and 768 too for flexibility; quality will
			// degrade outside the trained resolution.
			Caps.SupportedSizes = { 256, 512, 768 };
			Caps.DefaultSize = 512;
			// Non-distilled — needs real step counts. 25 is the sweet spot; 15 is the
			// usable floor for quick previews, 50 for max quality.
			Caps.MinSteps = 15; Caps.MaxSteps = 50; Caps.DefaultSteps = 25;
			// True CFG, not distilled. 7.5 is the SD1/2 canonical default; below 3 the model
			// stops following the prompt, above 12 it starts saturating colors.
			Caps.MinCfgScale = 3.0f; Caps.MaxCfgScale = 12.0f; Caps.DefaultCfgScale = 7.5f;
			// ~4-5 GB peak at fp16: 1.3B params (U-Net + VAE + OpenCLIP-H) plus activations.
			// Fits comfortably on every supported tier; no LowVRAM threshold.
			Caps.RecommendLowVRAMAtOrBelow = ESDVRAMTier::None;
			// Drives the masked-inpaint path through RequestInpaint. Routes through leejet's
			// generic SD-inpaint concat branch (stable-diffusion.cpp:3937), not the
			// FLUX_FILL-specific branch.
			Caps.bSupportsInpaint = true;
			break;

		case ESDModel::SDXLTurbo:
		default:
			Caps.SupportedSizes = { 256, 512, 1024 };
			Caps.DefaultSize = 512;
			Caps.MinSteps = 1; Caps.MaxSteps = 8; Caps.DefaultSteps = 4;
			Caps.MinCfgScale = 1.0f; Caps.MaxCfgScale = 10.0f; Caps.DefaultCfgScale = 1.0f;
			Caps.RecommendLowVRAMAtOrBelow = ESDVRAMTier::GB12;	// ~7-8 GB peak; 12 GB cards typically swap
			break;
	}
	return Caps;
}

ESDVRAMTier UStableDiffusionCppSubsystem::GetSystemVRAMTier()
{
	FTextureMemoryStats Stats;
	RHIGetTextureMemoryStats(Stats);
	if (Stats.DedicatedVideoMemory <= 0)
		return ESDVRAMTier::None;

	const int64 GB = 1024LL * 1024LL * 1024LL;
	const int64 VRAM_GB = Stats.DedicatedVideoMemory / GB;

	if (VRAM_GB >= 32) return ESDVRAMTier::GB32;
	if (VRAM_GB >= 24) return ESDVRAMTier::GB24;
	if (VRAM_GB >= 16) return ESDVRAMTier::GB16;
	if (VRAM_GB >= 12) return ESDVRAMTier::GB12;
	return ESDVRAMTier::GB8;	// floor: <=8 GB cards bucket here too
}

bool UStableDiffusionCppSubsystem::RecommendLowVRAMFor(ESDModel Model)
{
	const FSDModelCapabilities Caps = GetModelCapabilities(Model);
	if (Caps.RecommendLowVRAMAtOrBelow == ESDVRAMTier::None)
		return false;

	const ESDVRAMTier Current = GetSystemVRAMTier();
	if (Current == ESDVRAMTier::None)
		return false;	// unknown — don't second-guess; caller can override explicitly

	return static_cast<uint8>(Current) <= static_cast<uint8>(Caps.RecommendLowVRAMAtOrBelow);
}

void UStableDiffusionCppSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Worker is created lazily on first request — no thread cost when unused.
}

void UStableDiffusionCppSubsystem::Deinitialize()
{
	if (Worker) {
		Worker->RequestStop();
	}
	if (WorkerThread) {
		// Kill(true) waits for Run() to return — the worker drains its current request,
		// then frees the cached context, then exits.
		WorkerThread->Kill(/*bShouldWait=*/true);
		delete WorkerThread;
		WorkerThread = nullptr;
	}
	Worker.Reset();
	OnWeightsDownloadEvent.Clear();
	Super::Deinitialize();
}

void UStableDiffusionCppSubsystem::EnsureWorkerStarted()
{
	if (WorkerThread != nullptr) return;
	Worker = MakePimpl<FWorker>(this);
	Worker->SetFreeContextAfterEachGeneration(bFreeContextAfterEachGen);
	WorkerThread = FRunnableThread::Create(Worker.Get(), TEXT("StableDiffusionCpp.Worker"),
		0, TPri_BelowNormal);
}

void UStableDiffusionCppSubsystem::RequestTxt2Img(const FString& Prompt,
	const FSDTxt2ImgOptions& Options, FTxt2ImgComplete OnComplete)
{
	EnsureWorkerStarted();
	FWorker::FRequest Req;
	Req.Prompt = Prompt;
	Req.Options = Options;
	Req.Mode = FWorker::ERequestMode::Txt2Img;
	Req.OnComplete = MoveTemp(OnComplete);
	Worker->Enqueue(MoveTemp(Req));
}

void UStableDiffusionCppSubsystem::RequestImgEdit(const FString& Prompt,
	const FImage& InputImage, const FSDImgEditOptions& Options, FTxt2ImgComplete OnComplete)
{
	// Reject early on the calling thread so the caller doesn't have to wait for the
	// worker to surface the failure. The same check exists in RunOne too — that one
	// catches programmer error if the request was assembled directly.
	const FSDModelCapabilities Caps = GetModelCapabilities(Options.Model);
	if (!Caps.bSupportsImgEdit)
	{
		AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
			CB(false, FImage());
		});
		return;
	}

	// FSDImgEditOptions and FSDTxt2ImgOptions currently mirror each other; keeping
	// the worker on a single options struct lets t2i and edit share RunOne.
	FSDTxt2ImgOptions Forwarded;
	Forwarded.Model           = Options.Model;
	Forwarded.NegativePrompt  = Options.NegativePrompt;
	Forwarded.Width           = Options.Width;
	Forwarded.Height          = Options.Height;
	Forwarded.Steps           = Options.Steps;
	Forwarded.CfgScale        = Options.CfgScale;
	Forwarded.Seed            = Options.Seed;
	Forwarded.BatchCount      = Options.BatchCount;
	Forwarded.bLowVRAM        = Options.bLowVRAM;

	EnsureWorkerStarted();
	FWorker::FRequest Req;
	Req.Prompt      = Prompt;
	Req.Options     = Forwarded;
	Req.Mode        = FWorker::ERequestMode::ImgEdit;
	Req.InputImage  = InputImage;
	Req.OnComplete  = MoveTemp(OnComplete);
	Worker->Enqueue(MoveTemp(Req));
}

void UStableDiffusionCppSubsystem::RequestInpaint(const FString& Prompt,
	const FImage& SourceImage, const FImage& MaskImage,
	const FSDInpaintOptions& Options, FTxt2ImgComplete OnComplete)
{
	// Early-reject on the calling thread so the caller doesn't have to wait for the
	// worker to surface the failure. RunOne has the same checks for direct request assembly.
	const FSDModelCapabilities Caps = GetModelCapabilities(Options.Model);
	if (!Caps.bSupportsInpaint)
	{
		UE_LOG(LogStableDiffusionCppSubsystem, Error,
			TEXT("RequestInpaint: model %d does not support inpaint (bSupportsInpaint=false)"),
			(int)Options.Model);
		AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
			CB(false, FImage());
		});
		return;
	}
	if (SourceImage.GetWidth() != MaskImage.GetWidth()
		|| SourceImage.GetHeight() != MaskImage.GetHeight()
		|| SourceImage.GetWidth() <= 0 || SourceImage.GetHeight() <= 0)
	{
		UE_LOG(LogStableDiffusionCppSubsystem, Error,
			TEXT("RequestInpaint: SourceImage (%dx%d) and MaskImage (%dx%d) must have matching, non-zero dimensions"),
			(int)SourceImage.GetWidth(), (int)SourceImage.GetHeight(),
			(int)MaskImage.GetWidth(), (int)MaskImage.GetHeight());
		AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
			CB(false, FImage());
		});
		return;
	}

	// FSDInpaintOptions mirrors FSDTxt2ImgOptions today; forwarding keeps RunOne on a
	// single options struct (same approach as RequestImgEdit).
	FSDTxt2ImgOptions Forwarded;
	Forwarded.Model           = Options.Model;
	Forwarded.NegativePrompt  = Options.NegativePrompt;
	Forwarded.Width           = Options.Width;
	Forwarded.Height          = Options.Height;
	Forwarded.Steps           = Options.Steps;
	Forwarded.CfgScale        = Options.CfgScale;
	Forwarded.Seed            = Options.Seed;
	Forwarded.BatchCount      = Options.BatchCount;
	Forwarded.bLowVRAM        = Options.bLowVRAM;

	EnsureWorkerStarted();
	FWorker::FRequest Req;
	Req.Prompt      = Prompt;
	Req.Options     = Forwarded;
	Req.Mode        = FWorker::ERequestMode::Inpaint;
	Req.InputImage  = SourceImage;
	Req.MaskImage   = MaskImage;
	Req.OnComplete  = MoveTemp(OnComplete);
	Worker->Enqueue(MoveTemp(Req));
}

bool UStableDiffusionCppSubsystem::IsBusy() const
{
	return Worker.IsValid() && Worker->GetPendingCount() > 0;
}

void UStableDiffusionCppSubsystem::SetFreeContextAfterEachGeneration(bool bFree)
{
	bFreeContextAfterEachGen = bFree;
	if (Worker)
		Worker->SetFreeContextAfterEachGeneration(bFree);
}

bool UStableDiffusionCppSubsystem::GetFreeContextAfterEachGeneration() const
{
	return bFreeContextAfterEachGen;
}

void UStableDiffusionCppSubsystem::BroadcastDownloadEvent(const FMLWeightsDownloadEvent& Event)
{
	// MLWeightsDownloader fires its callback on the game thread already; broadcast
	// directly so listeners are invoked synchronously on the GT.
	OnWeightsDownloadEvent.Broadcast(Event);
}

bool UStableDiffusionCppSubsystem::IsDownloadingWeights() const
{
	if (!Worker.IsValid()) return false;
	return Worker->GetInFlightDownloadURLs().Num() > 0;
}

bool UStableDiffusionCppSubsystem::CancelInFlightDownload()
{
	if (!Worker.IsValid()) return false;
	const TArray<FString> URLs = Worker->GetInFlightDownloadURLs();
	if (URLs.Num() == 0) return false;

	// MLWeightsDownloader::CancelInFlightDownload requires the game thread (it touches
	// the live IHttpRequest map). Every cancellation is a no-op for URLs that aren't
	// actually in flight at this moment — we just blast the whole batch and let the
	// downloader filter. The matching ML request then fires its Failed event, the
	// worker unblocks up the stack, and the in-flight Txt2Img/ImgEdit callback fires
	// with bSuccess=false via the normal failure path.
	check(IsInGameThread());
	UMLWeightsDownloaderSubsystem* MLDS = UMLWeightsDownloaderSubsystem::Get();
	if (!MLDS) return false;
	for (const FString& URL : URLs) {
		MLDS->CancelInFlightDownload(URL);
	}
	return true;
}
