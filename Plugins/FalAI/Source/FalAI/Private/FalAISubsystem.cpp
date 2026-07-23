// Copyright Gradientspace Corp. All Rights Reserved.

#include "FalAISubsystem.h"

#include "Engine/Engine.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/Base64.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

DEFINE_LOG_CATEGORY_STATIC(LogFalAI, Log, All);


namespace
{
	// Polling cadence. Fal's queue typically reports status every 1-3 seconds, so a
	// 1 Hz poll is comfortable without flooding the API. Each tick costs one GET.
	constexpr float StatusPollIntervalSec = 1.0f;

	// Hard ceiling on total request wall-clock (POST + poll + result fetch + decode).
	// Picked to match typical hosted-diffusion latency upper bound; if the queue is
	// genuinely backed up the caller can override by cancelling + resubmitting.
	constexpr float RequestTimeoutSec = 300.0f;


	struct FFalEndpointInfo
	{
		const TCHAR* PathSlug;  // appended to https://queue.fal.run/
		bool bIsEditEndpoint;   // true → expects image_urls input (nano-banana edit)
		bool bIsInpaintEndpoint;// true → expects image_url + mask_url (qwen inpaint)
	};

	FFalEndpointInfo GetEndpointInfo(EFalAIModel Model)
	{
		switch (Model)
		{
			case EFalAIModel::NanoBananaPro:
				return { TEXT("fal-ai/nano-banana-pro"), false, false };
			case EFalAIModel::NanoBananaProEdit:
				return { TEXT("fal-ai/nano-banana-pro/edit"), true, false };
			case EFalAIModel::NanoBanana2:
				return { TEXT("fal-ai/nano-banana-2"), false, false };
			case EFalAIModel::NanoBanana2Edit:
				return { TEXT("fal-ai/nano-banana-2/edit"), true, false };
			case EFalAIModel::QwenImageEditInpaint:
				return { TEXT("fal-ai/qwen-image-edit/inpaint"), false, true };
			case EFalAIModel::BriaGenFill:
				return { TEXT("fal-ai/bria/genfill"), false, true };
			case EFalAIModel::FluxProV1Fill:
				return { TEXT("fal-ai/flux-pro/v1/fill"), false, true };
		}
		return { TEXT(""), false, false };
	}


	/** Pick the closest supported aspect_ratio for the given pixel dimensions. */
	FString DeriveAspect(int32 W, int32 H,
		const TArray<FString>& Supported, const FString& Default)
	{
		if (W <= 0 || H <= 0 || Supported.Num() == 0)
			return Default;

		const float Target = (float)W / (float)H;
		float BestDist = TNumericLimits<float>::Max();
		FString Best = Default;
		for (const FString& S : Supported)
		{
			int32 Colon = INDEX_NONE;
			if (!S.FindChar(':', Colon)) continue;
			const float A = FCString::Atof(*S.Left(Colon));
			const float B = FCString::Atof(*S.Mid(Colon + 1));
			if (B <= 0.0f) continue;
			const float D = FMath::Abs((A / B) - Target);
			if (D < BestDist) { BestDist = D; Best = S; }
		}
		return Best;
	}


	/**
	 * Encode an FImage to PNG bytes. Source is normalized to BGRA8/sRGB first since
	 * ImageWrapper's PNG path expects 8-bit and we don't need HDR fidelity for an
	 * upload to a hosted image-edit model.
	 */
	bool EncodeImageToPNG(const FImage& InImage, TArray<uint8>& OutBytes)
	{
		if (InImage.GetWidth() <= 0 || InImage.GetHeight() <= 0)
			return false;

		// CopyTo allocates a new FImage with the converted data; cheap when the source
		// is already BGRA8 (the common case from FImage::Init in this codebase).
		FImage Normalized;
		InImage.CopyTo(Normalized, ERawImageFormat::BGRA8, EGammaSpace::sRGB);

		IImageWrapperModule& IWMod =
			FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
		TSharedPtr<IImageWrapper> Png = IWMod.CreateImageWrapper(EImageFormat::PNG);
		if (!Png.IsValid()) return false;

		if (!Png->SetRaw(Normalized.RawData.GetData(), Normalized.RawData.Num(),
			Normalized.GetWidth(), Normalized.GetHeight(), ERGBFormat::BGRA, 8))
		{
			return false;
		}

		const TArray64<uint8>& Compressed = Png->GetCompressed(100);
		if (Compressed.Num() <= 0) return false;
		if (Compressed.Num() > (int64)TNumericLimits<int32>::Max())
		{
			UE_LOG(LogFalAI, Error, TEXT("Encoded PNG too large for upload (%lld bytes)"),
				(long long)Compressed.Num());
			return false;
		}

		OutBytes.SetNumUninitialized((int32)Compressed.Num());
		FMemory::Memcpy(OutBytes.GetData(), Compressed.GetData(), Compressed.Num());
		return true;
	}

	/**
	 * Decode PNG/JPEG bytes received as the generation result into a BGRA8 FImage.
	 * Format is auto-detected through ImageWrapper, so the same path handles either.
	 */
	bool DecodeImageBytes(const TArray<uint8>& Bytes, FImage& OutImage)
	{
		if (Bytes.Num() <= 0) return false;

		IImageWrapperModule& IWMod =
			FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
		const EImageFormat Fmt = IWMod.DetectImageFormat(Bytes.GetData(), Bytes.Num());
		if (Fmt == EImageFormat::Invalid) return false;

		TSharedPtr<IImageWrapper> Wrap = IWMod.CreateImageWrapper(Fmt);
		if (!Wrap.IsValid()) return false;
		if (!Wrap->SetCompressed(Bytes.GetData(), Bytes.Num())) return false;

		TArray64<uint8> Raw;
		if (!Wrap->GetRaw(ERGBFormat::BGRA, 8, Raw)) return false;

		OutImage.Init(Wrap->GetWidth(), Wrap->GetHeight(),
			ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		if (OutImage.RawData.Num() != Raw.Num()) return false;
		FMemory::Memcpy(OutImage.RawData.GetData(), Raw.GetData(), Raw.Num());
		return true;
	}


	/** Build the JSON request body for one Fal t2i or image-edit submit. */
	FString BuildRequestJson(const FString& Prompt, const TArray<FString>& ImageURLsForEdit,
		const FString& AspectRatio, int32 NumImages, int64 Seed)
	{
		FString Json;
		TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Json);
		W->WriteObjectStart();
		W->WriteValue(TEXT("prompt"), Prompt);
		if (ImageURLsForEdit.Num() > 0)
		{
			W->WriteArrayStart(TEXT("image_urls"));
			for (const FString& U : ImageURLsForEdit)
				W->WriteValue(U);
			W->WriteArrayEnd();
		}
		if (!AspectRatio.IsEmpty())
			W->WriteValue(TEXT("aspect_ratio"), AspectRatio);
		if (NumImages > 1)
			W->WriteValue(TEXT("num_images"), NumImages);
		if (Seed >= 0)
			W->WriteValue(TEXT("seed"), (double)Seed);
		W->WriteObjectEnd();
		W->Close();
		return Json;
	}

	/**
	 * Build the JSON request body for a Fal inpaint submit. Common skeleton across
	 * all inpaint models: scalar `image_url`/`mask_url` strings (not arrays), no
	 * `aspect_ratio` (output dimensions follow the input image), `prompt`/`seed`/
	 * `num_images` universal. Optional fields are gated per-model:
	 *   - negative_prompt: qwen, bria — flux-pro/v1/fill doesn't document it.
	 *   - strength/guidance_scale/num_inference_steps: qwen only.
	 * Sentinel values on Inpaint cause the corresponding field to be omitted even
	 * for the models that accept it, so the server applies its own default.
	 */
	FString BuildInpaintRequestJson(EFalAIModel Model, const FString& Prompt,
		const FString& ImageURL, const FString& MaskURL,
		int32 NumImages, int64 Seed,
		const UFalAISubsystem::FInpaintExtras& Inpaint)
	{
		const bool bAcceptsNegPrompt =
			(Model == EFalAIModel::QwenImageEditInpaint
				|| Model == EFalAIModel::BriaGenFill);
		const bool bAcceptsQwenKnobs =
			(Model == EFalAIModel::QwenImageEditInpaint);

		FString Json;
		TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Json);
		W->WriteObjectStart();
		W->WriteValue(TEXT("prompt"), Prompt);
		W->WriteValue(TEXT("image_url"), ImageURL);
		W->WriteValue(TEXT("mask_url"), MaskURL);
		if (NumImages > 1)
			W->WriteValue(TEXT("num_images"), NumImages);
		if (Seed >= 0)
			W->WriteValue(TEXT("seed"), (double)Seed);
		if (bAcceptsNegPrompt && !Inpaint.NegativePrompt.IsEmpty())
			W->WriteValue(TEXT("negative_prompt"), Inpaint.NegativePrompt);
		if (bAcceptsQwenKnobs)
		{
			if (Inpaint.Strength >= 0.0f)
				W->WriteValue(TEXT("strength"), (double)Inpaint.Strength);
			if (Inpaint.GuidanceScale >= 0.0f)
				W->WriteValue(TEXT("guidance_scale"), (double)Inpaint.GuidanceScale);
			if (Inpaint.NumInferenceSteps > 0)
				W->WriteValue(TEXT("num_inference_steps"), Inpaint.NumInferenceSteps);
		}
		W->WriteObjectEnd();
		W->Close();
		return Json;
	}

	/**
	 * Parse a JSON string. Returns null on failure; we log details at the call site
	 * since the same helper handles submit-response, status-response, and result-
	 * response payloads and the appropriate context message differs.
	 */
	TSharedPtr<FJsonObject> ParseJson(const FString& Body)
	{
		TSharedPtr<FJsonObject> Obj;
		TSharedRef<TJsonReader<>> R = TJsonReaderFactory<>::Create(Body);
		if (!FJsonSerializer::Deserialize(R, Obj) || !Obj.IsValid()) return nullptr;
		return Obj;
	}
} // namespace


// ============================================================================
// FRequestState — per-request bookkeeping. Owned by the subsystem's InFlight map
// AND captured by every HTTP/ticker lambda chain, so it stays alive across the
// async fan-out even if the subsystem itself is mid-teardown.
// ============================================================================
class UFalAISubsystem::FRequestState : public TSharedFromThis<UFalAISubsystem::FRequestState>
{
public:
	// Set at construction; never mutated after.
	int32 Handle = 0;
	EFalAIModel Model = EFalAIModel::NanoBananaPro;
	UFalAISubsystem::ERequestKind Kind = UFalAISubsystem::ERequestKind::Txt2Img;
	FString Prompt;
	FString AspectRatio;       // resolved at submit time (Txt2Img / ImgEdit only)
	int32 BatchCount = 1;
	int64 Seed = -1;
	FImage InputImage;         // ImgEdit: reference image; Inpaint: source; empty otherwise
	FImage MaskImage;          // Inpaint: white=regenerate, black=keep; empty otherwise
	UFalAISubsystem::FInpaintExtras Inpaint;
	UFalAISubsystem::FImgGenComplete OnComplete;

	// Subsystem we'll route events through. Cleared on retire.
	TWeakObjectPtr<UFalAISubsystem> OwnerWeak;

	// Server-assigned ids/urls, populated after the submit POST returns.
	FString FalRequestId;
	FString StatusURL;
	FString ResponseURL;
	FString CancelURL;

	// Currently-in-flight HTTP request (submit / status / result-fetch / image-download).
	// Kept so CancelRequest() can call CancelRequest() on it. Replaced as the request
	// progresses through stages.
	TSharedPtr<IHttpRequest> CurrentHttp;

	// FTSTicker handle for the status poller, if active. Cleared by RetireOnGameThread.
	FTSTicker::FDelegateHandle PollHandle;

	// Tracks how long this request has been alive for the soft timeout.
	double StartTimeSeconds = 0.0;

	// One-shot guard so the multiple async paths that can fire "we're done" only
	// retire the request once. All transitions set this under the assumption that
	// they're on the game thread (the only allowed terminal context).
	bool bRetired = false;

	// Sticky cancellation flag set by CancelRequest. HTTP completion lambdas check
	// it so a cancel that races with an in-flight response still produces a Cancelled
	// event rather than Failed.
	bool bCancelled = false;
};


// ============================================================================
// UFalAISubsystem
// ============================================================================

UFalAISubsystem* UFalAISubsystem::Get()
{
	if (!GEngine) return nullptr;
	return GEngine->GetEngineSubsystem<UFalAISubsystem>();
}

void UFalAISubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Preload ImageWrapper here on the game thread so the encode/decode workers
	// can call CreateImageWrapper without racing FModuleManager.
	FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
}

void UFalAISubsystem::Deinitialize()
{
	// Drop all tickers and HTTP requests. The HTTP module will still fire each
	// in-flight request's completion lambda during teardown; the captured
	// TSharedRef<FRequestState> keeps the state alive until that fires, and
	// bRetired gates against a double-callback. Listeners are about to be cleared.
	for (auto& Pair : InFlight)
	{
		FRequestState& S = *Pair.Value;
		if (S.PollHandle.IsValid())
			FTSTicker::GetCoreTicker().RemoveTicker(S.PollHandle);
		if (S.CurrentHttp.IsValid())
			S.CurrentHttp->CancelRequest();
		S.bCancelled = true;
	}
	InFlight.Empty();
	OnRequestEvent.Clear();
	Super::Deinitialize();
}


void UFalAISubsystem::SetAPIKey(const FString& InAPIKey) { APIKey = InAPIKey; }
FString UFalAISubsystem::GetAPIKey() const { return APIKey; }
bool UFalAISubsystem::HasAPIKey() const { return !APIKey.IsEmpty(); }


FFalAIModelCapabilities UFalAISubsystem::GetModelCapabilities(EFalAIModel Model)
{
	FFalAIModelCapabilities Caps;
	switch (Model)
	{
		case EFalAIModel::NanoBananaPro:
			Caps.SupportedSizes = { 512, 1024, 2048 };
			Caps.DefaultSize = 1024;
			// Fal exposes nano-banana-pro with the same aspect-ratio enum as the edit
			// endpoint; both wrap the same Google model. Order matters only for ties in
			// DeriveAspect — closer ratios sort the same regardless.
			Caps.SupportedAspects = {
				TEXT("1:1"), TEXT("16:9"), TEXT("9:16"),
				TEXT("4:3"), TEXT("3:4"), TEXT("21:9"), TEXT("9:21") };
			Caps.DefaultAspect = TEXT("1:1");
			Caps.bSupportsImgEdit = false;
			Caps.FalEndpoint = TEXT("fal-ai/nano-banana-pro");
			break;

		case EFalAIModel::NanoBananaProEdit:
			Caps.SupportedSizes = { 512, 1024, 2048 };
			Caps.DefaultSize = 1024;
			Caps.SupportedAspects = {
				TEXT("1:1"), TEXT("16:9"), TEXT("9:16"),
				TEXT("4:3"), TEXT("3:4"), TEXT("21:9"), TEXT("9:21") };
			Caps.DefaultAspect = TEXT("1:1");
			Caps.bSupportsImgEdit = true;
			Caps.FalEndpoint = TEXT("fal-ai/nano-banana-pro/edit");
			break;

		case EFalAIModel::NanoBanana2:
		case EFalAIModel::NanoBanana2Edit:
			// Nano Banana 2 uses a 'resolution' enum (0.5K/1K/2K/4K) rather than free pixel
			// sizes; the values listed here are advisory for UI defaults only — the request
			// body doesn't carry pixel dims, the server picks from 'resolution' (left at
			// 1K default). Aspect set mirrors the OpenAPI enum, including the extreme
			// 4:1/1:4/8:1/1:8 entries; DeriveAspect picks the closest match.
			Caps.SupportedSizes = { 512, 1024, 2048, 4096 };
			Caps.DefaultSize = 1024;
			Caps.SupportedAspects = {
				TEXT("1:1"),  TEXT("16:9"), TEXT("9:16"),
				TEXT("4:3"),  TEXT("3:4"),  TEXT("3:2"),  TEXT("2:3"),
				TEXT("5:4"),  TEXT("4:5"),  TEXT("21:9"),
				TEXT("4:1"),  TEXT("1:4"),  TEXT("8:1"),  TEXT("1:8") };
			Caps.DefaultAspect = TEXT("1:1");
			Caps.bSupportsImgEdit = (Model == EFalAIModel::NanoBanana2Edit);
			Caps.FalEndpoint = (Model == EFalAIModel::NanoBanana2Edit)
				? TEXT("fal-ai/nano-banana-2/edit")
				: TEXT("fal-ai/nano-banana-2");
			break;

		case EFalAIModel::QwenImageEditInpaint:
			// Output dimensions follow the input image — these square sizes are advisory
			// only for UI elements that drive a generated-size dropdown, the request body
			// does not carry image_size today (see BuildInpaintRequestJson). Aspects are
			// listed for completeness but unused by the inpaint code path.
			Caps.SupportedSizes = { 512, 1024, 2048 };
			Caps.DefaultSize = 1024;
			Caps.SupportedAspects = {
				TEXT("1:1"), TEXT("16:9"), TEXT("9:16"),
				TEXT("4:3"), TEXT("3:4") };
			Caps.DefaultAspect = TEXT("1:1");
			Caps.bSupportsImgEdit = false;
			Caps.bSupportsInpaint = true;
			Caps.FalEndpoint = TEXT("fal-ai/qwen-image-edit/inpaint");
			break;

		case EFalAIModel::BriaGenFill:
			// Bria GenFill takes image_url+mask_url+prompt; no aspect/size knobs in the
			// documented schema. Sizes/aspects mirror qwen-inpaint for UI parity but are
			// not forwarded to the request body. BuildInpaintRequestJson drops the
			// qwen-only strength/guidance_scale/num_inference_steps fields when this
			// model is selected.
			Caps.SupportedSizes = { 512, 1024, 2048 };
			Caps.DefaultSize = 1024;
			Caps.SupportedAspects = {
				TEXT("1:1"), TEXT("16:9"), TEXT("9:16"),
				TEXT("4:3"), TEXT("3:4") };
			Caps.DefaultAspect = TEXT("1:1");
			Caps.bSupportsImgEdit = false;
			Caps.bSupportsInpaint = true;
			Caps.FalEndpoint = TEXT("fal-ai/bria/genfill");
			break;

		case EFalAIModel::FluxProV1Fill:
			// Flux Pro Fill takes image_url+mask_url+prompt; documented schema has no
			// aspect/size, no negative_prompt, and no qwen-style strength/steps knobs.
			// BuildInpaintRequestJson gates all of those out for this model. Sizes/
			// aspects below are advisory UI metadata only.
			Caps.SupportedSizes = { 512, 1024, 2048 };
			Caps.DefaultSize = 1024;
			Caps.SupportedAspects = {
				TEXT("1:1"), TEXT("16:9"), TEXT("9:16"),
				TEXT("4:3"), TEXT("3:4") };
			Caps.DefaultAspect = TEXT("1:1");
			Caps.bSupportsImgEdit = false;
			Caps.bSupportsInpaint = true;
			Caps.FalEndpoint = TEXT("fal-ai/flux-pro/v1/fill");
			break;
	}
	return Caps;
}


bool UFalAISubsystem::IsBusy() const { return InFlight.Num() > 0; }
int32 UFalAISubsystem::GetInFlightCount() const { return InFlight.Num(); }


int32 UFalAISubsystem::RequestTxt2Img(const FString& Prompt,
	const FFalAITxt2ImgOptions& Options, FImgGenComplete OnComplete)
{
	const FFalAIModelCapabilities Caps = GetModelCapabilities(Options.Model);
	if (Caps.bSupportsImgEdit || Caps.bSupportsInpaint)
	{
		// Calling t2i on an edit/inpaint-only endpoint would 4xx server-side; reject
		// early so the caller's diagnostic is unambiguous.
		UE_LOG(LogFalAI, Error,
			TEXT("RequestTxt2Img: model %d is an image-conditioned endpoint; use RequestImgEdit/RequestInpaint"),
			(int)Options.Model);
		if (OnComplete)
		{
			AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
				CB(false, FImage());
			});
		}
		return 0;
	}
	return StartRequest(Options.Model, ERequestKind::Txt2Img, Prompt,
		FImage(), FImage(),
		Options.Width, Options.Height, Options.Seed, Options.BatchCount,
		Options.AspectRatio, FInpaintExtras(), MoveTemp(OnComplete));
}

int32 UFalAISubsystem::RequestImgEdit(const FString& Prompt, const FImage& InputImage,
	const FFalAIImgEditOptions& Options, FImgGenComplete OnComplete)
{
	const FFalAIModelCapabilities Caps = GetModelCapabilities(Options.Model);
	if (!Caps.bSupportsImgEdit)
	{
		UE_LOG(LogFalAI, Error,
			TEXT("RequestImgEdit: model %d does not support image edit (bSupportsImgEdit=false)"),
			(int)Options.Model);
		if (OnComplete)
		{
			AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
				CB(false, FImage());
			});
		}
		return 0;
	}
	if (InputImage.GetWidth() <= 0 || InputImage.GetHeight() <= 0
		|| InputImage.RawData.Num() <= 0)
	{
		UE_LOG(LogFalAI, Error, TEXT("RequestImgEdit: InputImage is empty"));
		if (OnComplete)
		{
			AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
				CB(false, FImage());
			});
		}
		return 0;
	}
	return StartRequest(Options.Model, ERequestKind::ImgEdit, Prompt,
		InputImage, FImage(),
		Options.Width, Options.Height, Options.Seed, Options.BatchCount,
		Options.AspectRatio, FInpaintExtras(), MoveTemp(OnComplete));
}

int32 UFalAISubsystem::RequestInpaint(const FString& Prompt, const FImage& InputImage,
	const FImage& MaskImage, const FFalAIInpaintOptions& Options, FImgGenComplete OnComplete)
{
	const FFalAIModelCapabilities Caps = GetModelCapabilities(Options.Model);
	if (!Caps.bSupportsInpaint)
	{
		UE_LOG(LogFalAI, Error,
			TEXT("RequestInpaint: model %d does not support inpaint (bSupportsInpaint=false)"),
			(int)Options.Model);
		if (OnComplete)
		{
			AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
				CB(false, FImage());
			});
		}
		return 0;
	}
	if (InputImage.GetWidth() <= 0 || InputImage.GetHeight() <= 0
		|| InputImage.RawData.Num() <= 0)
	{
		UE_LOG(LogFalAI, Error, TEXT("RequestInpaint: InputImage is empty"));
		if (OnComplete)
		{
			AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
				CB(false, FImage());
			});
		}
		return 0;
	}
	if (MaskImage.GetWidth() <= 0 || MaskImage.GetHeight() <= 0
		|| MaskImage.RawData.Num() <= 0)
	{
		UE_LOG(LogFalAI, Error, TEXT("RequestInpaint: MaskImage is empty"));
		if (OnComplete)
		{
			AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
				CB(false, FImage());
			});
		}
		return 0;
	}
	FInpaintExtras Extras;
	Extras.Strength          = Options.Strength;
	Extras.GuidanceScale     = Options.GuidanceScale;
	Extras.NumInferenceSteps = Options.NumInferenceSteps;
	Extras.NegativePrompt    = Options.NegativePrompt;
	return StartRequest(Options.Model, ERequestKind::Inpaint, Prompt,
		InputImage, MaskImage,
		/*Width=*/0, /*Height=*/0, Options.Seed, Options.BatchCount,
		/*AspectRatio=*/FString(), Extras, MoveTemp(OnComplete));
}


// -- Forward decls for the lambda chain ---------------------------------------
static void PostSubmit(TSharedRef<UFalAISubsystem::FRequestState> S,
	const FString& RequestJson);
static void StartPolling(TSharedRef<UFalAISubsystem::FRequestState> S);
static void FetchResult(TSharedRef<UFalAISubsystem::FRequestState> S);
static void FetchImageBytes(TSharedRef<UFalAISubsystem::FRequestState> S,
	const FString& ImageURL);
static void EmitEvent(UFalAISubsystem::FRequestState& S, EFalAIRequestStatus Status,
	const FString& FailureReason = FString(), int32 QueuePosition = -1);

static void BindAuthHeaders(IHttpRequest& Req, const FString& APIKey)
{
	// Fal accepts "Authorization: Key {key}" for both queue submits and status/result
	// polling on the same domain. We send it on every request so retries (HTTP 401 from
	// a brand-new key not yet propagated, etc.) don't surprise us with cryptic failures.
	Req.SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Key %s"), *APIKey));
	Req.SetHeader(TEXT("Accept"), TEXT("application/json"));
}


int32 UFalAISubsystem::StartRequest(EFalAIModel Model, ERequestKind Kind, const FString& Prompt,
	const FImage& InputImage, const FImage& MaskImage,
	int32 Width, int32 Height, int64 Seed, int32 BatchCount,
	const FString& AspectRatioIn, const FInpaintExtras& InpaintIn,
	FImgGenComplete OnComplete)
{
	check(IsInGameThread());

	if (!HasAPIKey())
	{
		UE_LOG(LogFalAI, Error, TEXT("StartRequest: no API key configured (call SetAPIKey)"));
		if (OnComplete)
		{
			AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
				CB(false, FImage());
			});
		}
		return 0;
	}

	const FFalEndpointInfo EP = GetEndpointInfo(Model);
	if (EP.PathSlug == nullptr || FCString::Strlen(EP.PathSlug) == 0)
	{
		UE_LOG(LogFalAI, Error, TEXT("StartRequest: unknown model %d"), (int)Model);
		if (OnComplete)
		{
			AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
				CB(false, FImage());
			});
		}
		return 0;
	}

	const int32 Handle = NextHandle++;
	const FFalAIModelCapabilities Caps = GetModelCapabilities(Model);
	// Inpaint endpoints don't take an aspect ratio — output mirrors the input image.
	const FString ResolvedAspect = (Kind == ERequestKind::Inpaint)
		? FString()
		: (AspectRatioIn.IsEmpty()
			? DeriveAspect(Width, Height, Caps.SupportedAspects, Caps.DefaultAspect)
			: AspectRatioIn);

	TSharedRef<FRequestState> State = MakeShared<FRequestState>();
	State->Handle = Handle;
	State->Model = Model;
	State->Kind = Kind;
	State->Prompt = Prompt;
	State->AspectRatio = ResolvedAspect;
	State->BatchCount = FMath::Max(1, BatchCount);
	State->Seed = Seed;
	State->Inpaint = InpaintIn;
	State->OnComplete = MoveTemp(OnComplete);
	State->OwnerWeak = this;
	State->StartTimeSeconds = FPlatformTime::Seconds();
	if (Kind == ERequestKind::ImgEdit || Kind == ERequestKind::Inpaint)
		State->InputImage = InputImage;
	if (Kind == ERequestKind::Inpaint)
		State->MaskImage = MaskImage;

	InFlight.Add(Handle, State);
	EmitEvent(*State, EFalAIRequestStatus::Submitted);

	UE_LOG(LogFalAI, Log,
		TEXT("submitting request %d (model=%s, kind=%d, aspect=%s, batch=%d)"),
		Handle, EP.PathSlug, (int)Kind, *ResolvedAspect, State->BatchCount);

	// Image encoding for image-conditioned requests is CPU-bound and can be tens-of-ms
	// on a 1024² PNG; hop to the thread pool so we don't stall a frame. t2i can build
	// the JSON inline.
	//
	// The encode worker reads InputImage / MaskImage / Prompt / AspectRatio / BatchCount
	// / Seed / Inpaint from the state via StateRef. These are set here in StartRequest
	// and never mutated afterwards, so the worker's read is race-free against the game
	// thread for the duration of the encode.
	if (Kind == ERequestKind::ImgEdit)
	{
		TSharedRef<FRequestState> StateRef = State;
		Async(EAsyncExecution::ThreadPool, [StateRef]() mutable
		{
			TArray<uint8> PngBytes;
			const bool bOk = EncodeImageToPNG(StateRef->InputImage, PngBytes);
			FString DataURI;
			if (bOk)
			{
				// "data:image/png;base64,...". Base64 inflates by 4/3; a 2 MB PNG → ~2.7 MB
				// body, comfortably under HTTP module's default limits.
				DataURI = TEXT("data:image/png;base64,") + FBase64::Encode(PngBytes);
			}

			AsyncTask(ENamedThreads::GameThread,
				[StateRef, bOk, DataURI = MoveTemp(DataURI)]() mutable
				{
					if (StateRef->bRetired) return;
					if (!bOk)
					{
						if (UFalAISubsystem* SS = StateRef->OwnerWeak.Get())
							SS->RetireRequest(StateRef->Handle, false, FImage(),
								EFalAIRequestStatus::Failed,
								TEXT("input image encode failed"));
						return;
					}
					TArray<FString> URLs;
					URLs.Add(MoveTemp(DataURI));
					const FString Json = BuildRequestJson(
						StateRef->Prompt, URLs, StateRef->AspectRatio,
						StateRef->BatchCount, StateRef->Seed);
					PostSubmit(StateRef, Json);
				});
		});
	}
	else if (Kind == ERequestKind::Inpaint)
	{
		// Encode both source and mask. Two PNG encodes can roughly double the worker
		// time vs. ImgEdit but it stays well under a frame on the thread pool.
		TSharedRef<FRequestState> StateRef = State;
		Async(EAsyncExecution::ThreadPool, [StateRef]() mutable
		{
			TArray<uint8> SrcPng, MaskPng;
			const bool bSrcOk  = EncodeImageToPNG(StateRef->InputImage, SrcPng);
			const bool bMaskOk = EncodeImageToPNG(StateRef->MaskImage,  MaskPng);
			FString SrcURI, MaskURI;
			if (bSrcOk)  SrcURI  = TEXT("data:image/png;base64,") + FBase64::Encode(SrcPng);
			if (bMaskOk) MaskURI = TEXT("data:image/png;base64,") + FBase64::Encode(MaskPng);

			AsyncTask(ENamedThreads::GameThread,
				[StateRef, bSrcOk, bMaskOk,
				 SrcURI  = MoveTemp(SrcURI),
				 MaskURI = MoveTemp(MaskURI)]() mutable
				{
					if (StateRef->bRetired) return;
					if (!bSrcOk || !bMaskOk)
					{
						if (UFalAISubsystem* SS = StateRef->OwnerWeak.Get())
							SS->RetireRequest(StateRef->Handle, false, FImage(),
								EFalAIRequestStatus::Failed,
								!bSrcOk ? TEXT("source image encode failed")
								        : TEXT("mask image encode failed"));
						return;
					}
					const FString Json = BuildInpaintRequestJson(
						StateRef->Model, StateRef->Prompt, SrcURI, MaskURI,
						StateRef->BatchCount, StateRef->Seed, StateRef->Inpaint);
					PostSubmit(StateRef, Json);
				});
		});
	}
	else
	{
		const FString Json = BuildRequestJson(
			Prompt, /*ImageURLs=*/{}, ResolvedAspect, State->BatchCount, Seed);
		PostSubmit(State, Json);
	}

	return Handle;
}


// -- POST the queue submit ----------------------------------------------------
static void PostSubmit(TSharedRef<UFalAISubsystem::FRequestState> S, const FString& RequestJson)
{
	check(IsInGameThread());
	if (S->bRetired) return;

	UFalAISubsystem* SS = S->OwnerWeak.Get();
	if (!SS) return;

	const FFalEndpointInfo EP = GetEndpointInfo(S->Model);
	const FString URL = FString::Printf(TEXT("https://queue.fal.run/%s"), EP.PathSlug);

	TSharedRef<IHttpRequest> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(URL);
	Req->SetVerb(TEXT("POST"));
	Req->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	BindAuthHeaders(Req.Get(), SS->GetAPIKey());
	Req->SetContentAsString(RequestJson);

	S->CurrentHttp = Req;

	TWeakPtr<UFalAISubsystem::FRequestState> WeakState = S;
	Req->OnProcessRequestComplete().BindLambda(
		[WeakState](FHttpRequestPtr InReq, FHttpResponsePtr Resp, bool bConnected)
		{
			check(IsInGameThread());
			TSharedPtr<UFalAISubsystem::FRequestState> St = WeakState.Pin();
			if (!St.IsValid() || St->bRetired) return;
			UFalAISubsystem* Owner = St->OwnerWeak.Get();
			if (!Owner) return;

			if (St->bCancelled)
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Cancelled, TEXT("cancelled by caller"));
				return;
			}

			const int32 Code = Resp.IsValid() ? Resp->GetResponseCode() : -1;
			if (!bConnected || !Resp.IsValid() || !EHttpResponseCodes::IsOk(Code))
			{
				const FString Body = Resp.IsValid() ? Resp->GetContentAsString() : FString();
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Failed,
					FString::Printf(TEXT("submit HTTP %d (connected=%d) body=%s"),
						Code, bConnected ? 1 : 0, *Body));
				return;
			}

			const TSharedPtr<FJsonObject> Obj = ParseJson(Resp->GetContentAsString());
			if (!Obj.IsValid())
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Failed,
					FString::Printf(TEXT("submit response was not valid JSON: %s"),
						*Resp->GetContentAsString()));
				return;
			}

			Obj->TryGetStringField(TEXT("request_id"), St->FalRequestId);
			Obj->TryGetStringField(TEXT("status_url"), St->StatusURL);
			Obj->TryGetStringField(TEXT("response_url"), St->ResponseURL);
			Obj->TryGetStringField(TEXT("cancel_url"), St->CancelURL);

			if (St->StatusURL.IsEmpty() || St->ResponseURL.IsEmpty())
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Failed,
					TEXT("submit response missing status_url / response_url"));
				return;
			}

			UE_LOG(LogFalAI, Log,
				TEXT("request %d queued (fal id=%s)"), St->Handle, *St->FalRequestId);
			EmitEvent(*St, EFalAIRequestStatus::Queued);
			StartPolling(St.ToSharedRef());
		});

	Req->ProcessRequest();
}


// -- Status polling -----------------------------------------------------------
static void PollOnce(TSharedRef<UFalAISubsystem::FRequestState> S);

static void StartPolling(TSharedRef<UFalAISubsystem::FRequestState> S)
{
	check(IsInGameThread());
	if (S->bRetired) return;

	TWeakPtr<UFalAISubsystem::FRequestState> WeakState = S;
	S->PollHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([WeakState](float /*DT*/) -> bool
		{
			TSharedPtr<UFalAISubsystem::FRequestState> St = WeakState.Pin();
			if (!St.IsValid() || St->bRetired) return false;  // unregister
			PollOnce(St.ToSharedRef());
			return true;  // keep ticking; PollOnce handles unregistering on terminal status
		}),
		StatusPollIntervalSec);

	// Fire one immediately so very fast generations don't wait a full interval.
	PollOnce(S);
}

static void PollOnce(TSharedRef<UFalAISubsystem::FRequestState> S)
{
	check(IsInGameThread());
	if (S->bRetired) return;

	// Soft timeout: enforced from the poller because that's the only loop guaranteed
	// to run for the entire request lifetime (HTTP completions are one-shot).
	const double Elapsed = FPlatformTime::Seconds() - S->StartTimeSeconds;
	if (Elapsed > RequestTimeoutSec)
	{
		if (UFalAISubsystem* Owner = S->OwnerWeak.Get())
		{
			Owner->RetireRequest(S->Handle, false, FImage(),
				EFalAIRequestStatus::Failed,
				FString::Printf(TEXT("request timed out after %.0fs"), Elapsed));
		}
		return;
	}

	UFalAISubsystem* SS = S->OwnerWeak.Get();
	if (!SS) return;

	TSharedRef<IHttpRequest> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(S->StatusURL);
	Req->SetVerb(TEXT("GET"));
	BindAuthHeaders(Req.Get(), SS->GetAPIKey());

	S->CurrentHttp = Req;

	TWeakPtr<UFalAISubsystem::FRequestState> WeakState = S;
	Req->OnProcessRequestComplete().BindLambda(
		[WeakState](FHttpRequestPtr InReq, FHttpResponsePtr Resp, bool bConnected)
		{
			check(IsInGameThread());
			TSharedPtr<UFalAISubsystem::FRequestState> St = WeakState.Pin();
			if (!St.IsValid() || St->bRetired) return;
			UFalAISubsystem* Owner = St->OwnerWeak.Get();
			if (!Owner) return;

			if (St->bCancelled)
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Cancelled, TEXT("cancelled by caller"));
				return;
			}

			const int32 Code = Resp.IsValid() ? Resp->GetResponseCode() : -1;
			if (!bConnected || !Resp.IsValid() || !EHttpResponseCodes::IsOk(Code))
			{
				// Transient errors during polling can be retried on the next tick; only
				// treat a 4xx as fatal (the status URL is wrong or auth changed).
				if (Code >= 400 && Code < 500)
				{
					Owner->RetireRequest(St->Handle, false, FImage(),
						EFalAIRequestStatus::Failed,
						FString::Printf(TEXT("status HTTP %d"), Code));
				}
				return;
			}

			const TSharedPtr<FJsonObject> Obj = ParseJson(Resp->GetContentAsString());
			if (!Obj.IsValid())
				return;	// just retry next tick

			FString Status;
			Obj->TryGetStringField(TEXT("status"), Status);
			int32 QPos = -1;
			Obj->TryGetNumberField(TEXT("queue_position"), QPos);

			if (Status.Equals(TEXT("COMPLETED"), ESearchCase::IgnoreCase))
			{
				if (St->PollHandle.IsValid())
				{
					FTSTicker::GetCoreTicker().RemoveTicker(St->PollHandle);
					St->PollHandle.Reset();
				}
				FetchResult(St.ToSharedRef());
			}
			else if (Status.Equals(TEXT("FAILED"), ESearchCase::IgnoreCase)
				|| Status.Equals(TEXT("ERROR"), ESearchCase::IgnoreCase))
			{
				FString Err;
				Obj->TryGetStringField(TEXT("error"), Err);
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Failed,
					Err.IsEmpty() ? Status : Err);
			}
			else if (Status.Equals(TEXT("IN_PROGRESS"), ESearchCase::IgnoreCase))
			{
				EmitEvent(*St, EFalAIRequestStatus::InProgress, FString(), QPos);
			}
			else
			{
				// IN_QUEUE or any new status string the server adds. Re-emit Queued
				// so listeners that drive a progress bar see the updated position.
				EmitEvent(*St, EFalAIRequestStatus::Queued, FString(), QPos);
			}
		});

	Req->ProcessRequest();
}


// -- Fetch the COMPLETED result (parses out the image URL) --------------------
static void FetchResult(TSharedRef<UFalAISubsystem::FRequestState> S)
{
	check(IsInGameThread());
	if (S->bRetired) return;

	UFalAISubsystem* SS = S->OwnerWeak.Get();
	if (!SS) return;

	TSharedRef<IHttpRequest> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(S->ResponseURL);
	Req->SetVerb(TEXT("GET"));
	BindAuthHeaders(Req.Get(), SS->GetAPIKey());

	S->CurrentHttp = Req;

	TWeakPtr<UFalAISubsystem::FRequestState> WeakState = S;
	Req->OnProcessRequestComplete().BindLambda(
		[WeakState](FHttpRequestPtr InReq, FHttpResponsePtr Resp, bool bConnected)
		{
			check(IsInGameThread());
			TSharedPtr<UFalAISubsystem::FRequestState> St = WeakState.Pin();
			if (!St.IsValid() || St->bRetired) return;
			UFalAISubsystem* Owner = St->OwnerWeak.Get();
			if (!Owner) return;

			if (St->bCancelled)
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Cancelled, TEXT("cancelled by caller"));
				return;
			}

			const int32 Code = Resp.IsValid() ? Resp->GetResponseCode() : -1;
			if (!bConnected || !Resp.IsValid() || !EHttpResponseCodes::IsOk(Code))
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Failed,
					FString::Printf(TEXT("result HTTP %d"), Code));
				return;
			}

			const TSharedPtr<FJsonObject> Obj = ParseJson(Resp->GetContentAsString());
			if (!Obj.IsValid())
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Failed,
					TEXT("result response was not valid JSON"));
				return;
			}

			// Fal's nano-banana family returns {"images": [{"url": ..., ...}], ...}.
			// We take images[0] and ignore the rest — RequestImgEdit only delivers a
			// single image even when BatchCount > 1 (mirrors SD's interface).
			const TArray<TSharedPtr<FJsonValue>>* ImagesArr = nullptr;
			if (!Obj->TryGetArrayField(TEXT("images"), ImagesArr)
				|| !ImagesArr || ImagesArr->Num() == 0)
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Failed,
					TEXT("result JSON has no images[]"));
				return;
			}

			const TSharedPtr<FJsonObject>* First = nullptr;
			if (!(*ImagesArr)[0]->TryGetObject(First) || !First)
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Failed,
					TEXT("result JSON images[0] not an object"));
				return;
			}

			FString ImageURL;
			(*First)->TryGetStringField(TEXT("url"), ImageURL);
			if (ImageURL.IsEmpty())
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Failed,
					TEXT("result JSON images[0].url is empty"));
				return;
			}

			EmitEvent(*St, EFalAIRequestStatus::DownloadingResult);

			// Some Fal models inline the image as a data URI; for those we can skip the
			// extra GET and decode directly. nano-banana-pro currently returns a CDN url.
			if (ImageURL.StartsWith(TEXT("data:")))
			{
				const int32 Comma = ImageURL.Find(TEXT(","));
				if (Comma == INDEX_NONE)
				{
					Owner->RetireRequest(St->Handle, false, FImage(),
						EFalAIRequestStatus::Failed,
						TEXT("malformed data URI in images[0].url"));
					return;
				}
				TArray<uint8> Bytes;
				if (!FBase64::Decode(ImageURL.Mid(Comma + 1), Bytes))
				{
					Owner->RetireRequest(St->Handle, false, FImage(),
						EFalAIRequestStatus::Failed,
						TEXT("data URI base64 decode failed"));
					return;
				}
				FImage Out;
				if (!DecodeImageBytes(Bytes, Out))
				{
					Owner->RetireRequest(St->Handle, false, FImage(),
						EFalAIRequestStatus::Failed,
						TEXT("data URI image bytes decode failed"));
					return;
				}
				Owner->RetireRequest(St->Handle, true, Out,
					EFalAIRequestStatus::Completed, FString());
				return;
			}

			FetchImageBytes(St.ToSharedRef(), ImageURL);
		});

	Req->ProcessRequest();
}


// -- GET the result image bytes and decode ------------------------------------
static void FetchImageBytes(TSharedRef<UFalAISubsystem::FRequestState> S,
	const FString& ImageURL)
{
	check(IsInGameThread());
	if (S->bRetired) return;

	UFalAISubsystem* SS = S->OwnerWeak.Get();
	if (!SS) return;

	TSharedRef<IHttpRequest> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(ImageURL);
	Req->SetVerb(TEXT("GET"));
	// Fal's image CDN returns content unauthenticated; sending the Auth header on a
	// cross-host GET is harmless and keeps the auth path consistent across requests.

	S->CurrentHttp = Req;

	TWeakPtr<UFalAISubsystem::FRequestState> WeakState = S;
	Req->OnProcessRequestComplete().BindLambda(
		[WeakState](FHttpRequestPtr InReq, FHttpResponsePtr Resp, bool bConnected)
		{
			check(IsInGameThread());
			TSharedPtr<UFalAISubsystem::FRequestState> St = WeakState.Pin();
			if (!St.IsValid() || St->bRetired) return;
			UFalAISubsystem* Owner = St->OwnerWeak.Get();
			if (!Owner) return;

			if (St->bCancelled)
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Cancelled, TEXT("cancelled by caller"));
				return;
			}

			const int32 Code = Resp.IsValid() ? Resp->GetResponseCode() : -1;
			if (!bConnected || !Resp.IsValid() || !EHttpResponseCodes::IsOk(Code))
			{
				Owner->RetireRequest(St->Handle, false, FImage(),
					EFalAIRequestStatus::Failed,
					FString::Printf(TEXT("image fetch HTTP %d"), Code));
				return;
			}

			// Decode off-thread; PNG/JPEG decode for a typical 1024² image is single-digit
			// ms, but staying off the game thread keeps the frame rate steady when several
			// requests resolve in the same tick.
			TArray<uint8> Bytes = Resp->GetContent();
			TWeakPtr<UFalAISubsystem::FRequestState> WS = St.ToSharedRef();
			Async(EAsyncExecution::ThreadPool, [WS, Bytes = MoveTemp(Bytes)]() mutable
			{
				FImage Out;
				const bool bOk = DecodeImageBytes(Bytes, Out);
				AsyncTask(ENamedThreads::GameThread, [WS, bOk, Out = MoveTemp(Out)]() mutable
				{
					TSharedPtr<UFalAISubsystem::FRequestState> St2 = WS.Pin();
					if (!St2.IsValid() || St2->bRetired) return;
					UFalAISubsystem* Owner2 = St2->OwnerWeak.Get();
					if (!Owner2) return;
					if (!bOk)
					{
						Owner2->RetireRequest(St2->Handle, false, FImage(),
							EFalAIRequestStatus::Failed,
							TEXT("result image decode failed"));
						return;
					}
					Owner2->RetireRequest(St2->Handle, true, Out,
						EFalAIRequestStatus::Completed, FString());
				});
			});
		});

	Req->ProcessRequest();
}


// -- Emit a progress event ----------------------------------------------------
static void EmitEvent(UFalAISubsystem::FRequestState& S, EFalAIRequestStatus Status,
	const FString& FailureReason, int32 QueuePosition)
{
	UFalAISubsystem* SS = S.OwnerWeak.Get();
	if (!SS) return;
	FFalAIRequestEvent E;
	E.Status = Status;
	E.RequestHandle = S.Handle;
	E.FalRequestId = S.FalRequestId;
	E.FailureReason = FailureReason;
	E.QueuePosition = QueuePosition;
	SS->OnRequestEvent.Broadcast(E);
}


void UFalAISubsystem::RetireRequest(int32 RequestHandle, bool bSuccess, const FImage& Image,
	EFalAIRequestStatus FinalStatus, const FString& FailureReason)
{
	check(IsInGameThread());

	TSharedRef<FRequestState>* Found = InFlight.Find(RequestHandle);
	if (Found == nullptr) return;
	TSharedRef<FRequestState> S = *Found;
	if (S->bRetired) return;
	S->bRetired = true;

	if (S->PollHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(S->PollHandle);
		S->PollHandle.Reset();
	}
	S->CurrentHttp.Reset();

	// Emit terminal event before invoking the callback so listeners that gate on
	// EFalAIRequestStatus::Completed see the state flip before user code touches it.
	EmitEvent(*S, FinalStatus, FailureReason);

	if (!bSuccess && !FailureReason.IsEmpty())
	{
		UE_LOG(LogFalAI, Error, TEXT("request %d failed: %s"), RequestHandle, *FailureReason);
	}
	else if (bSuccess)
	{
		UE_LOG(LogFalAI, Log,
			TEXT("request %d completed: %dx%d"),
			RequestHandle, Image.GetWidth(), Image.GetHeight());
	}

	if (S->OnComplete)
	{
		FImgGenComplete CB = MoveTemp(S->OnComplete);
		CB(bSuccess, Image);
	}

	InFlight.Remove(RequestHandle);
}


bool UFalAISubsystem::CancelRequest(int32 RequestHandle)
{
	check(IsInGameThread());

	TSharedRef<FRequestState>* Found = InFlight.Find(RequestHandle);
	if (Found == nullptr) return false;
	TSharedRef<FRequestState> S = *Found;
	if (S->bRetired) return false;

	S->bCancelled = true;

	// Stop the local request first so subsequent stages don't spawn. The pending
	// HTTP completion lambda will still fire (bConnected=false) and route through
	// the bCancelled branch to retire with EFalAIRequestStatus::Cancelled.
	if (S->PollHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(S->PollHandle);
		S->PollHandle.Reset();
	}
	if (S->CurrentHttp.IsValid())
	{
		S->CurrentHttp->CancelRequest();
	}

	// Best-effort server-side cancel: fire-and-forget PUT to cancel_url. We don't
	// wait for or observe the result; the local retire happens unconditionally so
	// the caller's callback fires even if cancel_url 4xxs or times out.
	if (!S->CancelURL.IsEmpty())
	{
		TSharedRef<IHttpRequest> Cancel = FHttpModule::Get().CreateRequest();
		Cancel->SetURL(S->CancelURL);
		Cancel->SetVerb(TEXT("PUT"));
		BindAuthHeaders(Cancel.Get(), APIKey);
		Cancel->ProcessRequest();
	}

	// If no HTTP request is in flight (rare race — we cancelled between stages),
	// the completion lambda won't fire and we need to retire here.
	if (!S->CurrentHttp.IsValid())
	{
		RetireRequest(RequestHandle, false, FImage(),
			EFalAIRequestStatus::Cancelled, TEXT("cancelled by caller"));
	}
	return true;
}


int32 UFalAISubsystem::CancelInFlightRequests()
{
	check(IsInGameThread());
	TArray<int32> Handles;
	InFlight.GenerateKeyArray(Handles);
	int32 N = 0;
	for (int32 H : Handles)
	{
		if (CancelRequest(H)) ++N;
	}
	return N;
}
