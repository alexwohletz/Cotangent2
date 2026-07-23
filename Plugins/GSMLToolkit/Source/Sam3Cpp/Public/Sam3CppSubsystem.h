// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "Templates/PimplPtr.h"
#include "Delegates/Delegate.h"
#include "HAL/CriticalSection.h"
#include "ImageCore.h"
#include "Math/Box2D.h"
#include "MLWeightsDownloaderSubsystem.h"

#include <atomic>

#include "Sam3CppSubsystem.generated.h"

class FRunnableThread;


/** Catalog of supported sam3.cpp models. */
enum class ESam3Model : uint8
{
	// Smallest, fastest. Click-to-segment / box-to-segment only (PVS path).
	// ~75 MB on disk; encodes a 1024² image in tens of milliseconds on a 4080.
	SAM21_HieraTiny,

	// SAM 3 visual-only weights — better masks than SAM2 but no text prompt.
	// PVS only. ~946 MB f16.
	SAM3_Visual,

	// Full SAM 3. Adds text-prompted detection (PCS path). ~1.7 GB f16.
	SAM3_Full,

	// EdgeTAM RepViT — tiny + fastest on CPU. PVS only. ~27 MB f16.
	EdgeTAM,
};


/** Identifies which segmentation path to run. */
enum class ESam3PromptMode : uint8
{
	// Visual prompts: positive/negative points and/or a single box. Works on
	// every model in the catalog.
	PVS,

	// Class/text prompt: free-form text plus optional positive/negative
	// exemplar boxes. Only available on ESam3Model::SAM3_Full.
	PCS,
};


/**
 * Per-request options. Defaults give a one-positive-point click on whatever
 * input image is passed; callers fill in PositivePoints / Box / TextPrompt
 * as appropriate for the chosen PromptMode.
 *
 * Image coordinates for points and boxes are in the input image's pixel
 * space (0..Width, 0..Height), with origin at the top-left.
 */
struct SAM3CPP_API FSam3SegmentOptions
{
	ESam3Model      Model      = ESam3Model::SAM21_HieraTiny;
	ESam3PromptMode PromptMode = ESam3PromptMode::PVS;

	// PVS: visual prompts.
	TArray<FVector2f> PositivePoints;
	TArray<FVector2f> NegativePoints;
	bool   bUseBox = false;
	FBox2f Box     = FBox2f(ForceInit);

	// PVS: when true, the model returns the top-K candidate masks for an
	// ambiguous prompt (commonly 3 for SAM 2 / SAM 3). When false, only the
	// single highest-scoring mask is returned.
	bool bMultimask = false;

	// PCS: text-prompted detection (SAM3_Full only).
	FString TextPrompt;
	TArray<FBox2f> PositiveExemplars;
	TArray<FBox2f> NegativeExemplars;
	// PCS minimum detection score. Applied as a plugin-level post-filter after the
	// native call (native always receives a permissive 0.1 floor) so the caller can
	// tune confidence interactively without re-running inference. Ignored on PVS.
	float ScoreThreshold = 0.5f;
	float NmsThreshold   = 0.1f;

	// Inference threads passed to sam3_params::n_threads. -1 → leave at the
	// sam3.cpp default (4). GPU work is unaffected by this.
	int32 NumThreads = -1;

	// Sampling seed. Same field as sam3_params::seed.
	int32 Seed = 42;

	// Optional override for sam3_params::encode_img_size. 0 → model default.
	int32 EncodeImageSize = 0;
};


/**
 * One predicted mask from a segmentation request. Width/Height match the
 * sam3_mask returned by the native call (the mask is sized to the encoded
 * image, not the original input — though for SAM2/SAM3 they line up).
 *
 * MaskBytes is row-major, one byte per pixel, 0 for background and 255 for
 * foreground. Convert to FImage with ToImage() if you need to feed it into
 * a UE texture / render target.
 */
struct SAM3CPP_API FSam3Mask
{
	int32 Width  = 0;
	int32 Height = 0;
	float IouScore = 0.0f;       // SAM's predicted IoU (mask quality, 0..1)
	float ObjScore = 0.0f;       // SAM's objectness for this prompt (PVS path)
	int32 InstanceId = -1;       // populated for PCS detections; -1 for PVS
	FBox2f Box = FBox2f(ForceInit);  // bounding box from PCS detection (PCS only)
	float DetectionScore = 0.0f; // PCS detection confidence (PCS only)
	TArray<uint8> MaskBytes;     // W*H bytes, 0 or 255

	/** Convert to a Gray8 FImage suitable for UTexture2D::CreateTransient etc. */
	FImage ToImage() const;
};


/** Bundle of masks from one segmentation request. */
struct SAM3CPP_API FSam3SegmentResult
{
	TArray<FSam3Mask> Masks;

	// PCS only: number of native detections that the plugin-level score filter
	// dropped (i.e., D.score < FSam3SegmentOptions::ScoreThreshold). 0 on PVS.
	int32 NumFilteredByScore = 0;
};


/**
 * Per-session config for the streaming tracker API. The model is locked at
 * BeginSession time. Tracker-capable models are SAM2 / SAM3_Visual / EdgeTAM
 * (and SAM3_Full driven on its visual path). Tuning fields mirror
 * sam3_visual_track_params in sam3.h.
 */
struct SAM3CPP_API FSam3SessionOptions
{
	ESam3Model Model = ESam3Model::SAM21_HieraTiny;

	float AssocIouThreshold = 0.1f;
	int32 MaxKeepAlive      = 30;
	int32 ReconditionEvery  = 16;
	int32 FillHoleArea      = 16;

	int32 NumThreads        = -1;
	int32 Seed              = 42;
	int32 EncodeImageSize   = 0;

	// Optional positive/negative point prompts on the initial frame, in InitialFrame
	// pixel space (origin top-left). Forwarded to sam3_tracker_add_instance alongside
	// InitialBox so SAM can refine its seed mask with the same kind of point hints used
	// by one-shot PVS. Mid-stream PropagateFrame doesn't accept additional points — these
	// only affect frame 0. Ignored when InitialMask is set (the mask-seed path).
	TArray<FVector2f> InitialPositivePoints;
	TArray<FVector2f> InitialNegativePoints;

	// Optional mask seed. When non-empty, the tracker is seeded directly from this
	// mask via sam3_tracker_add_instance_from_mask instead of the InitialBox / point
	// PVS path — InitialBox and the point prompts above are then ignored. Row-major,
	// one byte per pixel at InitialMaskSize dimensions, 0 = background / >=128 =
	// foreground, in InitialFrame pixel space. Any resolution is accepted (sam3
	// resamples it to the tracker's memory grid). The layout matches
	// FSam3Mask::MaskBytes, so a mask returned by an earlier RequestSegment /
	// BeginSession can be fed straight back in as the seed.
	TArray<uint8> InitialMask;
	FIntPoint     InitialMaskSize = FIntPoint(0, 0);

	// Confidence stored for the mask-seed frame (1.0 = fully trusted), forwarded to
	// sam3_tracker_add_instance_from_mask's obj_score. Ignored unless InitialMask is set.
	float InitialMaskObjScore = 1.0f;
};


//! Output of one propagated frame from a session. One mask per active instance,
//! tagged with the InstanceId returned by BeginSession.
using FSam3PropagateResult = FSam3SegmentResult;


//! Opaque session id returned by BeginSession; -1 means "invalid / never opened".
using FSam3SessionId = int32;
inline constexpr FSam3SessionId InvalidSam3SessionId = -1;


/**
 * Static info per model (file size, supported prompt paths, recommended
 * input resolution). Returned by USam3CppSubsystem::GetModelCapabilities.
 */
struct SAM3CPP_API FSam3ModelCapabilities
{
	bool bSupportsPVS = true;   // every model in the catalog supports PVS
	bool bSupportsPCS = false;  // only SAM3_Full
	int64 ApproxFileBytes = 0;  // rough on-disk size, for UI
};


/**
 * EngineSubsystem that owns the lifetime of one sam3 model + state and
 * serializes segmentation requests through a worker thread. Mirrors the
 * pattern in UStableDiffusionCppSubsystem: the cached model is created
 * lazily on the first request, rebuilt if the requested model changes,
 * and freed in Deinitialize() on the worker thread before exit.
 *
 * Missing weight files are auto-downloaded on demand via
 * MLWeightsDownloader; subscribe to OnWeightsDownloadEvent for UI feedback.
 *
 * Each request encodes the input image and runs one segmentation call.
 * The encoded image is *not* cached across requests — for interactive
 * multi-prompt workflows on the same image we'll want a session-handle
 * API, but the one-shot form here is enough for click-to-segment tools.
 */
UCLASS()
class SAM3CPP_API USam3CppSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()
public:
	/**
	 * Result delegate. bSuccess=false means the request failed (model not
	 * loaded, native call returned no detections / failed, weights download
	 * failed). Always invoked on the game thread.
	 */
	using FSegmentComplete = TFunction<void(bool bSuccess, const FSam3SegmentResult& Result)>;

	/**
	 * Push a segmentation request onto the worker queue. Returns immediately.
	 * Requests run serially in FIFO order. Options.Model selects which model
	 * to run; if its weights aren't on disk yet, the worker downloads them
	 * first (firing events through OnWeightsDownloadEvent) and then proceeds.
	 *
	 * InputImage may be any FImage; it's converted to RGB byte layout
	 * internally. sam3.cpp resizes it to the model's expected encode size.
	 *
	 * Refused while a session is active (see IsSessionActive); the refusal
	 * fires OnComplete(false, {}) deferred to the game thread so the contract
	 * "OnComplete fires exactly once on the game thread" is preserved.
	 */
	void RequestSegment(const FImage& InputImage, const FSam3SegmentOptions& Options,
		FSegmentComplete OnComplete);

	/**
	 * Begin-session callback. InstanceId is the id assigned by the tracker to
	 * the initial-box instance; InitialResult.Masks[0] holds its frame-0 mask.
	 * On failure, InstanceId is -1 and InitialResult.Masks is empty.
	 */
	using FBeginSessionComplete = TFunction<void(bool bSuccess, int32 InstanceId,
		const FSam3PropagateResult& InitialResult)>;

	/** Propagate-frame callback. Result.Masks holds one mask per active instance. */
	using FPropagateComplete = TFunction<void(bool bSuccess, const FSam3PropagateResult& Result)>;

	/**
	 * Open a streaming tracker session on the first frame.
	 *
	 * Returns the SessionId synchronously; the caller can immediately use it
	 * with PropagateFrame, which queues behind the init work. OnComplete fires
	 * on the game thread with the frame-0 mask once the worker has loaded the
	 * model, encoded the frame, and seeded the tracker with InitialBox.
	 *
	 * If a session was already open, it is implicitly closed first: its
	 * record is removed, pending callbacks for it fire false, and the worker
	 * frees the prior tracker before starting this one.
	 *
	 * Init failure (model load, weights download, encode, add-instance)
	 * removes the new record and fires OnComplete(false, -1, {}). Any
	 * PropagateFrame requests already queued for this id also fail.
	 *
	 * InitialBox is in InitialFrame's pixel space (origin top-left). If
	 * Options.InitialMask is non-empty the tracker is seeded from that mask
	 * instead and InitialBox is ignored — pass FBox2f(ForceInit) in that case.
	 * InitialResult.Masks[0] then holds the seed mask itself (tagged with the
	 * assigned InstanceId).
	 */
	FSam3SessionId BeginSession(const FImage& InitialFrame, const FBox2f& InitialBox,
		const FSam3SessionOptions& Options, FBeginSessionComplete OnComplete);

	/**
	 * Encode + propagate one frame through the session's tracker. Requests
	 * are serialized FIFO on the worker (the memory bank is order-dependent).
	 *
	 * OnComplete fires on the game thread; bSuccess=false if the session was
	 * never valid, has been closed, or its init failed. The deferred-failure
	 * fast path skips the worker entirely when the session is already known
	 * to be invalid at submission time.
	 */
	void PropagateFrame(FSam3SessionId Session, const FImage& Frame,
		FPropagateComplete OnComplete);

	/**
	 * Drop the session's tracker + memory bank. Idempotent — safe to call on
	 * an unknown id, an already-closed session, or one that never reached
	 * Active state. Any pending PropagateFrame requests for this session fire
	 * OnComplete(false, {}) when they reach the worker.
	 */
	void CloseSession(FSam3SessionId Session);

	/**
	 * Queue an unload of the cached model + state + tracker so VRAM is
	 * released. The request goes through the worker queue, so any pending
	 * Segment / Propagate / CloseSession requests run to completion first.
	 * Idempotent — a no-op when nothing is loaded or the worker was never
	 * started. The next request that needs a model will reload it lazily.
	 */
	void UnloadModel();

	/**
	 * If a worker request is currently blocked downloading a weights file, cancel
	 * the HTTP fetch. The worker unblocks with a download-failure, the in-flight
	 * dispatch (Segment / BeginSession / Propagate) then completes with bSuccess=false
	 * on the game thread via its normal failure path. Partial file on disk is
	 * deleted by MLWeightsDownloader's standard failure handling.
	 *
	 * Returns true if a download was actually cancelled; false (no-op) if nothing
	 * is currently downloading. Safe to call from the game thread at any time.
	 */
	bool CancelInFlightDownload();

	/**
	 * True if a worker request is currently blocked downloading weights. The dialog
	 * UI uses this to decide whether the Cancel button should do anything.
	 */
	bool IsDownloadingWeights() const;

	/** True if any session is in Pending or Active state. */
	bool IsSessionActive() const;

	/** True if SessionId refers to a Pending or Active session. */
	bool IsSessionValid(FSam3SessionId Session) const;

	/** True if the worker has any in-flight or queued request. */
	bool IsBusy() const;

	/** Convenience accessor. Returns null before the subsystem has been created. */
	static USam3CppSubsystem* Get();

	/** Static info about a given model — supported prompt paths and rough size. */
	static FSam3ModelCapabilities GetModelCapabilities(ESam3Model Model);

	/**
	 * Multicast subscribers for weights-download progress. AddRaw / AddUObject /
	 * AddSP / AddLambda are all supported via FMLWeightsDownloadDelegate.
	 * Events fire on the game thread, forwarded from MLWeightsDownloader.
	 */
	FMLWeightsDownloadDelegate OnWeightsDownloadEvent;

	//~ Begin UEngineSubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End UEngineSubsystem

private:
	class FWorker;
	TPimplPtr<FWorker> Worker;
	FRunnableThread* WorkerThread = nullptr;

	void EnsureWorkerStarted();

	void BroadcastDownloadEvent(const FMLWeightsDownloadEvent& Event);
	friend class FWorker;

	// Session table — non-terminal sessions only. A record exists in state
	// Pending between BeginSession (game thread) and the worker's init result,
	// and in state Active until CloseSession (game thread) or an implicit close
	// from a subsequent BeginSession. Failed inits and explicit closes remove
	// the record; "valid id" is just "lookup hit". Game thread and worker both
	// access via SessionTableLock.
	enum class ESessionState : uint8 { Pending = 0, Active = 1 };
	struct FSessionRecord
	{
		ESessionState State = ESessionState::Pending;
		ESam3Model    Model = ESam3Model::SAM21_HieraTiny;
	};
	mutable FCriticalSection SessionTableLock;
	TMap<FSam3SessionId, FSessionRecord> SessionTable;	// guarded by SessionTableLock
	std::atomic<int32> NextSessionId{ 1 };
};
