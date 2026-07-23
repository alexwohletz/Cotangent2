// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "Templates/PimplPtr.h"
#include "Delegates/Delegate.h"
#include "ImageCore.h"
#include "MLWeightsDownloaderSubsystem.h"

#include "StableDiffusionCppSubsystem.generated.h"

struct sd_ctx_t;
class FRunnableThread;


/** Catalog of supported diffusion models. */
enum class ESDModel : uint8
{
	SDXLTurbo,    // ~2.6B U-Net, 4 steps @ 512
	SDTurbo,      // ~860M U-Net, 1-4 steps @ 512 — fastest
	ZImageTurbo,  // ~6B DiT, 8 steps @ 1024 — multi-file (DiT + VAE + Qwen3 LLM)
	FluxSchnell,  // ~12B DiT, 4 steps @ 1024 — multi-file (DiT + VAE + CLIP-L + T5-XXL)
	FluxKlein4B,  // ~4B DiT, 4 steps @ 1024 — Apache-2.0 (DiT + small-decoder VAE + Qwen3-4B)
	FluxKontextDev, // ~12B DiT, ~20 steps @ 1024 — image-edit; NON-COMMERCIAL (FLUX.1-dev license).
	                // Same 4-file recipe as FluxSchnell but guidance-distilled (uses distilled_guidance).
	FluxFillDev,    // ~12B DiT, ~20 steps @ 1024 — masked inpaint; NON-COMMERCIAL (FLUX.1-dev license).
	                // Same 4-file recipe as FluxKontextDev (shares VAE+CLIP-L+T5-XXL); fills the
	                // masked region of a source image using the 9-channel concat input path
	                // (sd_version_is_inpaint → true, VERSION_FLUX_FILL branch).
	SD2Inpaint,     // ~865M U-Net, ~25 steps @ 512 — masked inpaint; OpenRAIL++ (commercially usable).
	                // Single 5.2 GB safetensors (U-Net+VAE+OpenCLIP-H all baked in). The light-weight
	                // fallback for Fill-dev: fits ~4 GB peak VRAM, dated 2022-era quality, requires
	                // true CFG (~7.5) since it isn't guidance-distilled. Routes through the SD-family
	                // VERSION_SDX_INPAINT concat branch (sd_version_is_inpaint → true).
};

/**
 * Coarse VRAM tiers used for thresholding LowVRAM recommendations. Values are nominal
 * GB and are intentionally limited to the buckets people actually have. The system tier
 * is bucketed by rounding *down* (e.g. a 10 GB card → GB8, a 14 GB card → GB12).
 * `None` is a sentinel meaning "no threshold / never recommend LowVRAM".
 */
enum class ESDVRAMTier : uint8
{
	None = 0,
	GB8  = 8,
	GB12 = 12,
	GB16 = 16,
	GB24 = 24,
	GB32 = 32,
};

/**
 * Per-request generation options. Fields left at their sentinel values (0 / -1)
 * resolve to model-appropriate defaults inside the worker (see model defaults
 * table in StableDiffusionCppSubsystem.cpp).
 */
struct STABLEDIFFUSIONCPP_API FSDTxt2ImgOptions
{
	ESDModel Model = ESDModel::SDXLTurbo;
	FString NegativePrompt;
	int32 Width = 0;        // 0 → model default
	int32 Height = 0;       // 0 → model default
	int32 Steps = 0;        // 0 → model default
	float CfgScale = 0.0f;  // 0 → model default (1.0 for all turbo variants)
	int64 Seed = -1;        // -1 → random
	int32 BatchCount = 1;

	// If true, keep weights in system RAM and stream the active stage to VRAM on
	// demand. Compute (text encoding, sampling, VAE decode) still runs on the GPU —
	// this only affects where the weights live between stages. Reduces peak VRAM at
	// the cost of some PCIe transfer per generation. Use this for SDXL on GPUs that
	// are otherwise paging to disk. Changing this between requests rebuilds the
	// cached context.
	bool bLowVRAM = false;
};

/**
 * Static, model-specific capability/range info for driving UI controls. Returned
 * by UStableDiffusionCppSubsystem::GetModelCapabilities. The defaults match the
 * fallback table the worker applies when FSDTxt2ImgOptions is left at sentinels.
 */
struct STABLEDIFFUSIONCPP_API FSDModelCapabilities
{
	TArray<int32> SupportedSizes;	// square output sizes the model is expected to handle
	int32 DefaultSize = 512;
	int32 MinSteps = 1;
	int32 MaxSteps = 4;
	int32 DefaultSteps = 4;
	float MinCfgScale = 1.0f;
	float MaxCfgScale = 10.0f;
	float DefaultCfgScale = 1.0f;

	// If the system VRAM tier is at or below this, RecommendLowVRAMFor() returns true.
	// Use ESDVRAMTier::None for small models that always fit comfortably.
	ESDVRAMTier RecommendLowVRAMAtOrBelow = ESDVRAMTier::None;

	// True when the model accepts a kontext-style reference image and can be driven
	// through RequestImgEdit. Models with this set get vae_decode_only=false at
	// context-build time so the VAE encoder is loaded.
	bool bSupportsImgEdit = false;

	// True when the model is a 9-channel inpaint model (FLUX_FILL, SD1/2/SDXL-inpaint,
	// FLEX_2) — i.e. sd_version_is_inpaint returns true in stable-diffusion.cpp. Driven
	// through RequestInpaint, which feeds init_image + mask_image into the concat
	// path. Same vae_decode_only=false implication as bSupportsImgEdit (the source
	// image still needs VAE-encoding). A model can have both flags set in principle,
	// but currently each catalog entry has at most one.
	bool bSupportsInpaint = false;
};

/**
 * Per-request options for an image-edit (kontext-style) generation. Same shape as
 * FSDTxt2ImgOptions today; carries a separate type so future edit-only fields can
 * be added without touching the t2i API. The caller passes the input image as a
 * separate parameter to RequestImgEdit (mirroring how Prompt is passed).
 *
 * Defaults to FluxKlein4B because it's currently the only edit-capable model in
 * the catalog (Apache-2.0). Calling RequestImgEdit with a model that doesn't have
 * FSDModelCapabilities::bSupportsImgEdit set fails with a logged error.
 */
struct STABLEDIFFUSIONCPP_API FSDImgEditOptions
{
	ESDModel Model = ESDModel::FluxKlein4B;
	FString NegativePrompt;
	int32 Width = 0;        // 0 → model default
	int32 Height = 0;       // 0 → model default
	int32 Steps = 0;        // 0 → model default
	float CfgScale = 0.0f;  // 0 → model default
	int64 Seed = -1;        // -1 → random
	int32 BatchCount = 1;
	bool bLowVRAM = false;
};

/**
 * Per-request options for a masked-inpaint generation. Driven through RequestInpaint,
 * which passes a source image (preserved outside the mask) and a mask image (white =
 * repaint, black = preserve) alongside the prompt. The model fills the masked region
 * conditioned on the surrounding image content + the prompt.
 *
 * Defaults to FluxFillDev — currently the only inpaint-trained model in the catalog.
 * Calling RequestInpaint with a model that doesn't have FSDModelCapabilities::bSupportsInpaint
 * fails with a logged error.
 *
 * Strength is intentionally not exposed: FLUX.1-Fill-dev is a guidance-distilled
 * 9-channel concat model, and the canonical recipe is strength=1.0 (full denoise from
 * noise, with the masked init latent fed as conditioning). The worker hardcodes 1.0.
 */
struct STABLEDIFFUSIONCPP_API FSDInpaintOptions
{
	ESDModel Model = ESDModel::FluxFillDev;
	FString NegativePrompt;
	int32 Width = 0;        // 0 → model default
	int32 Height = 0;       // 0 → model default
	int32 Steps = 0;        // 0 → model default
	float CfgScale = 0.0f;  // 0 → model default
	int64 Seed = -1;        // -1 → random
	int32 BatchCount = 1;
	bool bLowVRAM = false;
};

/**
 * EngineSubsystem that owns the lifetime of a single stable-diffusion.cpp context
 * and serializes generation requests through a dedicated worker thread.
 *
 * Generations are serial: a worker thread pulls FIFO from an internal queue and
 * runs them one at a time, so the cached sd_ctx_t is only ever touched from one
 * thread. The result delegate fires on the game thread, on a frame after the
 * request was enqueued.
 *
 * The native context is created lazily on the first request and freed in
 * Deinitialize() (on the worker thread, before it exits). If a request switches
 * to a different model, the cached context is torn down and rebuilt.
 *
 * Missing weight files are auto-downloaded on demand. While a download is in
 * flight, the worker blocks on it (the request just waits — generation is async
 * already, so callers see the download time as part of their normal latency).
 * Subscribe to OnWeightsDownloadEvent to drive UI feedback.
 */
UCLASS()
class STABLEDIFFUSIONCPP_API UStableDiffusionCppSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()
public:
	/**
	 * Result delegate. bSuccess=false means the generation failed (model not loaded,
	 * native call failed, download failed, etc.) — Image is unspecified in that case.
	 * Always invoked on the game thread.
	 */
	using FTxt2ImgComplete = TFunction<void(bool bSuccess, const FImage& Image)>;

	/**
	 * Push a Txt2Img request onto the worker queue. Returns immediately. Requests are
	 * processed serially in FIFO order. Options.Model selects which model to run; if
	 * its weights aren't on disk yet, the worker downloads them first (firing events
	 * through OnWeightsDownloadEvent) and then proceeds with generation.
	 */
	void RequestTxt2Img(const FString& Prompt, const FSDTxt2ImgOptions& Options, FTxt2ImgComplete OnComplete);

	/**
	 * Push an image-edit (kontext-style) request onto the worker queue. Identical
	 * lifecycle and threading rules as RequestTxt2Img — the only difference is that
	 * the input image is passed as a reference for the diffusion model to condition
	 * on (mapped to sd_img_gen_params_t::ref_images).
	 *
	 * InputImage may be any FImage; it's converted to RGB byte layout internally.
	 * stable-diffusion.cpp resizes it to the requested output size on its side
	 * (auto_resize_ref_image is always on).
	 *
	 * Fails with a logged error and bSuccess=false on the callback if Options.Model
	 * doesn't have FSDModelCapabilities::bSupportsImgEdit.
	 */
	void RequestImgEdit(const FString& Prompt, const FImage& InputImage,
		const FSDImgEditOptions& Options, FTxt2ImgComplete OnComplete);

	/**
	 * Push a masked-inpaint request onto the worker queue. SourceImage is preserved
	 * outside the mask; MaskImage selects the region to repaint (white = repaint,
	 * black = preserve). Both images must be the same dimensions; the worker will
	 * not resize them. They are mapped to sd_img_gen_params_t::init_image and
	 * mask_image, and the strength is fixed at 1.0 (canonical for FLUX_FILL — the
	 * masked init latent is fed as conditioning, not as a noise starting point).
	 *
	 * Same lifecycle and threading rules as RequestTxt2Img.
	 *
	 * Both images must be FImage in ERawImageFormat::BGRA8. The mask is converted
	 * by reading the red channel only (which equals green and blue for grayscale
	 * masks); fully white pixels = repaint, fully black = preserve.
	 *
	 * Fails with a logged error and bSuccess=false on the callback if Options.Model
	 * doesn't have FSDModelCapabilities::bSupportsInpaint, or if the two images
	 * don't have matching dimensions.
	 */
	void RequestInpaint(const FString& Prompt, const FImage& SourceImage,
		const FImage& MaskImage, const FSDInpaintOptions& Options, FTxt2ImgComplete OnComplete);

	/** True if the worker is currently running a generation or has any queued. */
	bool IsBusy() const;

	/**
	 * If a worker request is currently blocked downloading one or more weights files,
	 * cancel every URL in the in-flight batch. The MLWeightsDownloader cancels each
	 * matching HTTP request, which causes its completion lambda to fire with the
	 * standard Failed event; the worker unblocks via that path and the in-flight
	 * Txt2Img / ImgEdit dispatch completes with bSuccess=false on the game thread
	 * via its normal failure handling. Partial files on disk are deleted by
	 * MLWeightsDownloader's standard failure handling.
	 *
	 * Returns true if anything was actually cancelled; false (no-op) if no download
	 * is currently in flight. Safe to call from the game thread at any time.
	 */
	bool CancelInFlightDownload();

	/**
	 * True if a worker request is currently blocked downloading weights. UI uses this
	 * to decide whether a Cancel button should do anything.
	 */
	bool IsDownloadingWeights() const;

	/**
	 * If true, the worker frees the sd_ctx_t after each completed generation,
	 * forcing the model to reload on the next request (slower, but reclaims VRAM).
	 * Defaults to false: the context is safe to reuse serially across generations.
	 */
	void SetFreeContextAfterEachGeneration(bool bFree);
	bool GetFreeContextAfterEachGeneration() const;

	/**
	 * Multicast subscribers for weights-download progress. AddRaw / AddUObject /
	 * AddSP / AddLambda are all supported via FMLWeightsDownloadDelegate. Events
	 * always fire on the game thread, and are forwarded from the underlying
	 * MLWeightsDownloader subsystem (the same plugin's UI types serve every model).
	 */
	FMLWeightsDownloadDelegate OnWeightsDownloadEvent;

	/** Convenience accessor. Returns null if the subsystem hasn't been created yet. */
	static UStableDiffusionCppSubsystem* Get();

	/**
	 * Static capability/range info for the given model — supported output sizes,
	 * step ranges, cfg ranges, and per-field defaults. Pure data, safe to call
	 * from any thread without a live subsystem.
	 */
	static FSDModelCapabilities GetModelCapabilities(ESDModel Model);

	/**
	 * Total dedicated GPU VRAM, bucketed (rounded down) into one of the tiers in
	 * ESDVRAMTier. Returns ESDVRAMTier::None if the RHI hasn't initialized yet or
	 * the platform doesn't report dedicated VRAM. Backed by RHIGetTextureMemoryStats.
	 */
	static ESDVRAMTier GetSystemVRAMTier();

	/**
	 * Convenience: true when the current system's VRAM tier is at or below the
	 * model's RecommendLowVRAMAtOrBelow capability. False if either the model has
	 * no threshold or the system VRAM tier is unknown.
	 */
	static bool RecommendLowVRAMFor(ESDModel Model);

	//~ Begin UEngineSubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End UEngineSubsystem

private:
	class FWorker;
	TPimplPtr<FWorker> Worker;
	FRunnableThread* WorkerThread = nullptr;

	// Cached on the subsystem so SetFreeContextAfterEachGeneration() can be called
	// before the worker exists; the value is forwarded into the worker on creation.
	bool bFreeContextAfterEachGen = false;

	void EnsureWorkerStarted();

	// Called from the game-thread HTTP completion lambda inside FWorker; broadcasts
	// to listeners synchronously (already on the game thread).
	void BroadcastDownloadEvent(const FMLWeightsDownloadEvent& Event);
	friend class FWorker;
};
