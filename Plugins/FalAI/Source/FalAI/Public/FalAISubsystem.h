// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "Templates/PimplPtr.h"
#include "Delegates/Delegate.h"
#include "ImageCore.h"

#include "FalAISubsystem.generated.h"


/** Catalog of supported Fal.ai hosted models. */
enum class EFalAIModel : uint8
{
	// Google's Nano Banana Pro, hosted on Fal. Text-to-image generation endpoint
	// (fal-ai/nano-banana-pro). Accepts a single prompt and returns one or more
	// generated images. Use NanoBananaProEdit for image-conditioned editing.
	NanoBananaPro,

	// Same Nano Banana Pro model, image-edit endpoint (fal-ai/nano-banana-pro/edit).
	// Conditions on one or more reference images (passed as data URIs in the JSON
	// body, since FHttpModule has no native multipart-form support). This is the
	// primary use case for the FalAI subsystem.
	NanoBananaProEdit,

	// Nano Banana 2 (fal-ai/nano-banana-2). Same JSON body shape as nano-banana-pro
	// for the fields we send (prompt / aspect_ratio / num_images / seed); the endpoint
	// also accepts resolution / output_format / safety_tolerance / thinking_level which
	// we leave at server defaults. Text-to-image only — use NanoBanana2Edit for
	// image-conditioned editing.
	NanoBanana2,

	// Nano Banana 2 image-edit endpoint (fal-ai/nano-banana-2/edit). Accepts up to
	// 14 reference images via image_urls; otherwise identical body shape to the t2i
	// variant.
	NanoBanana2Edit,

	// Qwen Image Edit, inpaint endpoint (fal-ai/qwen-image-edit/inpaint). Takes a
	// single source image plus a binary mask (white = inpaint, black = keep) and
	// regenerates the masked region from `prompt`. Body shape differs from the
	// nano-banana edit endpoints: a single `image_url` string (not an `image_urls`
	// array) and a `mask_url` string, no `aspect_ratio` (output dimensions follow
	// the input image). Drive via RequestInpaint, not RequestImgEdit.
	QwenImageEditInpaint,

	// Bria GenFill, inpaint endpoint (fal-ai/bria/genfill). Same image_url+mask_url
	// shape as qwen-image-edit/inpaint but a strict subset of fields — only prompt,
	// negative_prompt, seed, num_images are accepted (no strength/guidance_scale/
	// num_inference_steps). The worker drops those qwen-only fields before building
	// the body when this model is selected, so setting them on FFalAIInpaintOptions
	// is silently ignored rather than risking a server-side 4xx. Drive via
	// RequestInpaint.
	BriaGenFill,

	// FLUX.1 [pro] Fill, inpaint endpoint (fal-ai/flux-pro/v1/fill). Same
	// image_url+mask_url+prompt shape as the other inpaint endpoints. Documented
	// schema does NOT include negative_prompt or any of the qwen-style knobs;
	// all of those are dropped at body-build time for this model. Flux-specific
	// knobs (output_format / safety_tolerance / enhance_prompt) are not exposed
	// via FFalAIInpaintOptions today — the server defaults (jpeg / "2" / off)
	// are used. Drive via RequestInpaint.
	FluxProV1Fill,
};


/**
 * Per-request options for a text-to-image generation. Fields left at their sentinel
 * values (0 / -1 / empty) resolve to model-appropriate defaults inside the worker.
 *
 * Width/Height are advisory: Fal's hosted models take an `aspect_ratio` string
 * (e.g. "1:1", "16:9") rather than explicit pixel dimensions. If AspectRatio is
 * empty the worker picks the closest supported aspect from Width/Height; if both
 * are zero/empty the model's default aspect is used.
 */
struct FALAI_API FFalAITxt2ImgOptions
{
	EFalAIModel Model = EFalAIModel::NanoBananaPro;
	int32 Width = 0;          // 0 → model default (used to derive aspect_ratio if AspectRatio is empty)
	int32 Height = 0;         // 0 → model default
	int64 Seed = -1;          // -1 → random (server-side)
	int32 BatchCount = 1;     // → JSON num_images; callback delivers only the first image
	FString AspectRatio;      // explicit override (e.g. "16:9"); empty → derived from Width/Height
};


/**
 * Per-request options for an image-edit generation. Same shape as the t2i options
 * today; carries a separate type so future edit-only fields can be added without
 * touching the t2i API. The reference image is passed as a separate parameter to
 * RequestImgEdit (mirroring how Prompt is passed).
 *
 * Defaults to NanoBananaProEdit — the only edit-capable model in the catalog.
 * Calling RequestImgEdit with a model whose FFalAIModelCapabilities::bSupportsImgEdit
 * is false fails synchronously with bSuccess=false on the callback.
 */
struct FALAI_API FFalAIImgEditOptions
{
	EFalAIModel Model = EFalAIModel::NanoBananaProEdit;
	int32 Width = 0;
	int32 Height = 0;
	int64 Seed = -1;
	int32 BatchCount = 1;
	FString AspectRatio;
};


/**
 * Per-request options for an inpaint generation. Output dimensions follow the
 * input image, so no Width/Height/AspectRatio fields are exposed — the masked
 * region of the source is regenerated in place.
 *
 * Floats default to -1 / empty as a "leave unset" sentinel; the worker omits
 * those fields from the JSON body so the server applies its own defaults
 * (qwen-image-edit/inpaint: strength=0.93, guidance_scale=4, steps=30).
 *
 * Defaults to QwenImageEditInpaint — the only inpaint-capable model in the
 * catalog. RequestInpaint with a model whose FFalAIModelCapabilities::bSupportsInpaint
 * is false fails synchronously with bSuccess=false on the callback.
 */
struct FALAI_API FFalAIInpaintOptions
{
	EFalAIModel Model = EFalAIModel::QwenImageEditInpaint;
	int64 Seed = -1;
	int32 BatchCount = 1;

	// Inpaint-specific tuning. Sentinel values (-1.0f / -1 / empty) leave the
	// field out of the request body and use the server-side default.
	float Strength = -1.0f;           // 0..1; default 0.93 — higher = more deviation from source pixels
	float GuidanceScale = -1.0f;      // default 4
	int32 NumInferenceSteps = -1;     // default 30
	FString NegativePrompt;           // default " " (server-side)
};


/**
 * Static, model-specific capability info for driving UI controls. Returned by
 * UFalAISubsystem::GetModelCapabilities. Pure data; safe from any thread.
 */
struct FALAI_API FFalAIModelCapabilities
{
	TArray<int32> SupportedSizes;     // square output sizes the model handles well in UI defaults
	int32 DefaultSize = 1024;
	TArray<FString> SupportedAspects; // strings the Fal endpoint accepts (e.g. "1:1", "16:9")
	FString DefaultAspect = TEXT("1:1");

	// True when the model accepts a reference image and is driven via RequestImgEdit.
	bool bSupportsImgEdit = false;

	// True when the model accepts a source image + mask image pair and is driven
	// via RequestInpaint. Mutually exclusive with bSupportsImgEdit in current
	// catalog entries — inpaint endpoints take image_url+mask_url, edit endpoints
	// take image_urls[].
	bool bSupportsInpaint = false;

	// Fal endpoint slug appended to https://queue.fal.run/, e.g. "fal-ai/nano-banana-pro"
	// or "fal-ai/nano-banana-pro/edit". Returned so callers can log it.
	FString FalEndpoint;
};


/** Lifecycle status of an in-flight request, surfaced through OnRequestEvent. */
enum class EFalAIRequestStatus : uint8
{
	Submitted,         // POST sent; awaiting initial response
	Queued,            // Fal returned a request_id; request is in queue
	InProgress,        // Fal status says IN_PROGRESS
	DownloadingResult, // generation finished; fetching the result image bytes
	Completed,         // result image was decoded and delivered to the callback
	Failed,            // any failure path (HTTP error, parse error, decode error, ...)
	Cancelled,         // CancelRequest / CancelInFlightRequests was honored
};


/**
 * Progress event for a single request. Fired on the game thread. The RequestHandle
 * matches the int32 returned by RequestTxt2Img / RequestImgEdit so callers can
 * route events to the right local task.
 */
struct FALAI_API FFalAIRequestEvent
{
	EFalAIRequestStatus Status = EFalAIRequestStatus::Submitted;
	int32 RequestHandle = 0;
	FString FalRequestId;      // server-assigned id; empty until Queued or later
	FString FailureReason;     // populated on Failed
	int32 QueuePosition = -1;  // -1 when unknown
};


DECLARE_MULTICAST_DELEGATE_OneParam(FFalAIRequestDelegate, const FFalAIRequestEvent& /*Event*/);


/**
 * EngineSubsystem that submits image-generation requests to Fal.ai's queue API and
 * delivers the decoded result image to a TFunction callback on the game thread.
 *
 * Lifecycle for a request:
 *   1. POST JSON body to https://queue.fal.run/{endpoint}
 *   2. Parse {request_id, status_url, response_url} from the response
 *   3. Poll status_url at ~1 Hz via FTSTicker until status == COMPLETED or FAILED
 *   4. GET response_url, parse images[0].url
 *   5. GET that url, decode the bytes through ImageWrapper (PNG/JPEG)
 *   6. Convert to FImage (BGRA8, sRGB) and invoke the callback
 *
 * Multiple requests can be in flight at once — each maintains its own polling
 * ticker and state. IsBusy() returns true if any are active. Cancellation goes
 * through Fal's cancel_url (best-effort) plus dropping the HTTP request locally.
 *
 * The API key is stored in-memory on the subsystem; populate it at app start
 * from whatever settings layer the host project uses.
 */
UCLASS()
class FALAI_API UFalAISubsystem : public UEngineSubsystem
{
	GENERATED_BODY()
public:
	/**
	 * Result delegate. bSuccess=false on any failure path (HTTP error, parse error,
	 * decode error, cancellation, no API key configured). The FImage is unspecified
	 * in the failure case. Always invoked on the game thread.
	 */
	using FImgGenComplete = TFunction<void(bool bSuccess, const FImage& Image)>;

	/**
	 * Submit a text-to-image request. Returns a positive local handle that callers
	 * can pass to CancelRequest and use to filter OnRequestEvent. Returns 0 on
	 * synchronous failure (e.g. no API key set, model doesn't support t2i) — in
	 * which case OnComplete is also invoked next tick on the game thread with
	 * bSuccess=false so callers have a single failure path.
	 */
	int32 RequestTxt2Img(const FString& Prompt, const FFalAITxt2ImgOptions& Options,
		FImgGenComplete OnComplete);

	/**
	 * Submit an image-edit request. The reference image is encoded into a PNG data
	 * URI and inserted into the JSON body as image_urls[0]. InputImage may be any
	 * FImage with a recognized format; it's converted to BGRA8/sRGB internally for
	 * PNG encoding.
	 *
	 * Fails synchronously with handle 0 and bSuccess=false on the callback (next
	 * tick on the game thread) if the model doesn't have bSupportsImgEdit set,
	 * if InputImage is empty, or if no API key is configured.
	 */
	int32 RequestImgEdit(const FString& Prompt, const FImage& InputImage,
		const FFalAIImgEditOptions& Options, FImgGenComplete OnComplete);

	/**
	 * Submit an inpaint request. Both InputImage and MaskImage are encoded as PNG
	 * data URIs and inserted into the JSON body as `image_url` and `mask_url`
	 * (note: scalar strings, not arrays — distinct from the edit endpoints).
	 *
	 * The mask follows the standard SD/diffusion convention: white pixels mark
	 * the region to regenerate, black pixels are kept from the source. Only the
	 * red channel is consulted by most inpaint pipelines; we forward the mask
	 * as a BGRA8 PNG and let the server interpret. The mask should match the
	 * input image's dimensions; if it doesn't, the server resizes.
	 *
	 * Fails synchronously with handle 0 and bSuccess=false on the callback (next
	 * tick on the game thread) if the model doesn't have bSupportsInpaint set,
	 * if either image is empty, or if no API key is configured.
	 */
	int32 RequestInpaint(const FString& Prompt, const FImage& InputImage,
		const FImage& MaskImage, const FFalAIInpaintOptions& Options,
		FImgGenComplete OnComplete);

	/** True if at least one request is in flight (POSTing, polling, or downloading). */
	bool IsBusy() const;

	/** Number of currently in-flight requests. */
	int32 GetInFlightCount() const;

	/**
	 * Best-effort cancel: drops the local HTTP request and POSTs to Fal's cancel_url
	 * if we have one for this request. The OnComplete callback fires on the game
	 * thread with bSuccess=false and the request emits a Cancelled status event.
	 * Returns false if the handle is unknown (already completed or never existed).
	 */
	bool CancelRequest(int32 RequestHandle);

	/** Convenience: cancel every in-flight request. Returns the number cancelled. */
	int32 CancelInFlightRequests();

	/**
	 * API-key field. The subsystem itself doesn't load it from anywhere — the host
	 * project is expected to populate it at startup (e.g. from project settings or
	 * a secrets file). Stored only in memory.
	 */
	void SetAPIKey(const FString& InAPIKey);
	FString GetAPIKey() const;
	bool HasAPIKey() const;

	/**
	 * Multicast subscribers for request lifecycle events. Always fired on the game
	 * thread. Use Event.RequestHandle to match against the handle returned from
	 * RequestTxt2Img / RequestImgEdit.
	 */
	FFalAIRequestDelegate OnRequestEvent;

	/** Convenience accessor. Returns null if the subsystem hasn't been created yet. */
	static UFalAISubsystem* Get();

	/**
	 * Static capability/range info for the given model. Pure data, safe to call
	 * from any thread without a live subsystem.
	 */
	static FFalAIModelCapabilities GetModelCapabilities(EFalAIModel Model);

	//~ Begin UEngineSubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End UEngineSubsystem

	// Per-request state, defined in the .cpp. Publicly named (not publicly useful)
	// so the free static helpers in the .cpp can reference it by qualified name;
	// downstream callers should never instantiate it directly. ERequestKind and
	// FInpaintExtras are similarly public-named for the same reason — they appear
	// in the .cpp's free-function signatures (BuildInpaintRequestJson, etc.).
	class FRequestState;

	// What the request is — picks the JSON body shape and which images get encoded.
	enum class ERequestKind : uint8
	{
		Txt2Img,    // body: { prompt, [aspect_ratio], [num_images], [seed] }
		ImgEdit,    // body: { prompt, image_urls:[...], [aspect_ratio], ... }
		Inpaint,    // body: { prompt, image_url, mask_url, [strength], ... }
	};

	// Optional inpaint-only fields. -1.0f / -1 / empty → omit from JSON body and
	// use server-side default.
	struct FInpaintExtras
	{
		float Strength = -1.0f;
		float GuidanceScale = -1.0f;
		int32 NumInferenceSteps = -1;
		FString NegativePrompt;
	};

	/**
	 * Internal terminal-state hook used by the .cpp's HTTP/ticker lambda chain to
	 * remove the request from InFlight, fire the OnComplete callback, and emit the
	 * final OnRequestEvent. Exposed publicly because those helpers live at file
	 * scope in the .cpp and so can't access a private method. Not part of the
	 * caller-facing API — use CancelRequest to terminate a request from outside.
	 */
	void RetireRequest(int32 RequestHandle, bool bSuccess, const FImage& Image,
		EFalAIRequestStatus FinalStatus, const FString& FailureReason);

private:
	// Active requests, keyed by the local handle returned to callers. TSharedRef
	// so an HTTP completion lambda can keep the state alive past Deinitialize.
	TMap<int32, TSharedRef<FRequestState>> InFlight;
	int32 NextHandle = 1;

	FString APIKey;

	// Internal entry point shared by all three Request* public methods. For ImgEdit,
	// InputImage holds the single reference image; for Inpaint, InputImage is the
	// source and MaskImage is the white=inpaint mask. Both are ignored for Txt2Img.
	int32 StartRequest(EFalAIModel Model, ERequestKind Kind, const FString& Prompt,
		const FImage& InputImage, const FImage& MaskImage,
		int32 Width, int32 Height, int64 Seed, int32 BatchCount,
		const FString& AspectRatio, const FInpaintExtras& Inpaint,
		FImgGenComplete OnComplete);
};
