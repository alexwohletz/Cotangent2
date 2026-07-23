// Copyright Gradientspace Corp. All Rights Reserved.

#include "Sam3CppSubsystem.h"
#include "Sam3Cpp.h"
#include "MLWeightsDownloaderSubsystem.h"

#include "Engine/Engine.h"
#include "Async/Async.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/Event.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"

#include <atomic>

#ifndef SAM3_CPP_HAVE_LIB
#define SAM3_CPP_HAVE_LIB 0
#endif

#if SAM3_CPP_HAVE_LIB
THIRD_PARTY_INCLUDES_START
#include "sam3.h"
THIRD_PARTY_INCLUDES_END
#endif

DEFINE_LOG_CATEGORY_STATIC(LogSam3CppSubsystem, Log, All);


namespace
{
	// === Per-model weights catalog ===
	// All weights live on huggingface.co/PABannier/sam3.cpp under predictable
	// /resolve/main/<filename> URLs. Filenames are flattened into the shared
	// MLWeightsDownloader Weights/ dir.

	struct FSam3WeightsFile
	{
		const TCHAR* Filename;
		const TCHAR* URL;
	};

	const FSam3WeightsFile& GetWeightsFile(ESam3Model Model)
	{
		// Each entry is the f16 build, which is a good size/quality tradeoff.
		// Bigger quants (f32) and smaller ones (q4_0/q4_1/q8_0) exist on the
		// same HF repo if a future catalog wants per-size variants.
		switch (Model)
		{
			case ESam3Model::SAM21_HieraTiny:
			{
				static const FSam3WeightsFile F = {
					TEXT("sam2.1_hiera_tiny_f16.ggml"),
					TEXT("https://huggingface.co/PABannier/sam3.cpp/resolve/main/sam2.1_hiera_tiny_f16.ggml")
				};
				return F;
			}
			case ESam3Model::SAM3_Visual:
			{
				static const FSam3WeightsFile F = {
					TEXT("sam3-visual-f16.ggml"),
					TEXT("https://huggingface.co/PABannier/sam3.cpp/resolve/main/sam3-visual-f16.ggml")
				};
				return F;
			}
			case ESam3Model::SAM3_Full:
			{
				static const FSam3WeightsFile F = {
					TEXT("sam3-f16.ggml"),
					TEXT("https://huggingface.co/PABannier/sam3.cpp/resolve/main/sam3-f16.ggml")
				};
				return F;
			}
			case ESam3Model::EdgeTAM:
			default:
			{
				static const FSam3WeightsFile F = {
					TEXT("edgetam_f16.ggml"),
					TEXT("https://huggingface.co/PABannier/sam3.cpp/resolve/main/edgetam_f16.ggml")
				};
				return F;
			}
		}
	}
}


FImage FSam3Mask::ToImage() const
{
	FImage Out;
	if (Width <= 0 || Height <= 0 || MaskBytes.Num() != Width * Height)
		return Out;
	Out.Init(Width, Height, ERawImageFormat::G8, EGammaSpace::Linear);
	FMemory::Memcpy(Out.RawData.GetData(), MaskBytes.GetData(), MaskBytes.Num());
	return Out;
}


/**
 * Worker that owns the cached sam3 model + state and pumps the request queue.
 * Lives entirely on its own dedicated thread; the game thread only talks to
 * it via the synchronized Enqueue/RequestStop entry points.
 */
class USam3CppSubsystem::FWorker : public FRunnable
{
public:
	enum class ERequestKind : uint8
	{
		Segment,
		BeginSession,
		Propagate,
		CloseSession,
		UnloadModel,
	};

	// Tagged-union request. Per-kind fields below are only populated for the
	// matching Kind; the small-string-style waste is fine for a queue of < a
	// few hundred items. Keeping the struct flat avoids std::variant /
	// inheritance ceremony in the hot path.
	struct FRequest
	{
		ERequestKind Kind = ERequestKind::Segment;

		// Segment + Propagate + BeginSession: input frame.
		FImage InputImage;

		// Segment: prompt/model options + callback.
		FSam3SegmentOptions Options;
		FSegmentComplete OnSegmentComplete;

		// BeginSession + Propagate + CloseSession.
		FSam3SessionId SessionId = InvalidSam3SessionId;

		// BeginSession: tracker config + initial box + callback.
		FSam3SessionOptions SessionOptions;
		FBox2f InitialBox = FBox2f(ForceInit);
		FBeginSessionComplete OnBeginComplete;

		// Propagate: callback.
		FPropagateComplete OnPropagateComplete;
	};

	explicit FWorker(USam3CppSubsystem* InOwner)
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

			switch (Current.Kind)
			{
				case ERequestKind::Segment:       DispatchSegment(MoveTemp(Current)); break;
				case ERequestKind::BeginSession:  DispatchBeginSession(MoveTemp(Current)); break;
				case ERequestKind::Propagate:     DispatchPropagate(MoveTemp(Current)); break;
				case ERequestKind::CloseSession:  DispatchCloseSession(MoveTemp(Current)); break;
				case ERequestKind::UnloadModel:   DispatchUnloadModel(MoveTemp(Current)); break;
			}

			PendingCount.fetch_sub(1, std::memory_order_relaxed);
		}

		// Free cached native resources on the worker thread that created them,
		// before exiting. Order matters: tracker + state both hold a non-owning copy
		// of model.backend, so the model must outlive them.
#if SAM3_CPP_HAVE_LIB
		CachedTracker.reset();
		CachedState.reset();
		FreeCachedSam3Model();
#endif
		return 0;
	}

	virtual void Stop() override { RequestStop(); }
	//~ End FRunnable

private:
	TWeakObjectPtr<USam3CppSubsystem> OwnerWeak;

	FCriticalSection QueueLock;
	TArray<FRequest> Queue;	// guarded by QueueLock

	FEvent* WakeEvent = nullptr;	// auto-reset; pulse each Enqueue / RequestStop
	std::atomic<bool> bShutdown{ false };
	std::atomic<int32> PendingCount{ 0 };

	/**
	 * Per-download coordination: shared between the worker (which waits on Event)
	 * and the HTTP completion lambda (which triggers it). Holding this in a
	 * TSharedRef on both sides means the FEvent outlives whichever side finishes
	 * last, so the worker can safely shut down with a lambda still in flight on
	 * the game thread.
	 */
	struct FDownloadCoord
	{
		FEvent* Event = nullptr;
		std::atomic<bool> bOk{ false };
		FString URL;	// set by BlockingEnsureWeights before publishing; read by CancelInFlight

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
	// URL of the download currently in flight (empty if none). Used by the
	// subsystem's CancelInFlightDownload to look the matching ML request up.
	FString GetInFlightDownloadURL() const
	{
		FScopeLock L(&InFlightLock);
		return InFlightDownload.IsValid() ? InFlightDownload->URL : FString();
	}

private:

#if SAM3_CPP_HAVE_LIB
	std::shared_ptr<sam3_model> CachedSam3Model;
	sam3_state_ptr CachedState;
	sam3_tracker_ptr CachedTracker;	// alive only while ActiveSessionId is valid
#endif
	TOptional<ESam3Model> CachedModelKind;
	int32 CachedEncodeImageSize = 0;
	int32 CachedNumThreads = 0;
	bool bCachedLoadFailed = false;

	//! Worker-side view of which session owns the live tracker. Only the
	//! BeginSession handler writes it (after init success) and CloseSession
	//! clears it. Other worker handlers compare against this to gate access.
	FSam3SessionId ActiveSessionId = InvalidSam3SessionId;

	bool BlockingEnsureWeights(ESam3Model Model)
	{
		TSharedRef<FDownloadCoord> Coord = MakeShared<FDownloadCoord>();
		Coord->URL = GetWeightsFile(Model).URL;
		{
			FScopeLock L(&InFlightLock);
			InFlightDownload = Coord;
		}

		const FSam3WeightsFile& File = GetWeightsFile(Model);
		FMLDownloadRequest R;
		R.URL = File.URL;
		R.Filename = File.Filename;
		TArray<FMLDownloadRequest> Requests;
		Requests.Add(MoveTemp(R));

		TWeakObjectPtr<USam3CppSubsystem> OwnerCopy = OwnerWeak;
		AsyncTask(ENamedThreads::GameThread, [Coord, OwnerCopy, Requests = MoveTemp(Requests)]() mutable {
			UMLWeightsDownloaderSubsystem* MLDS = UMLWeightsDownloaderSubsystem::Get();
			if (!MLDS) {
				UE_LOG(LogSam3CppSubsystem, Error,
					TEXT("MLWeightsDownloader subsystem unavailable"));
				Coord->bOk.store(false, std::memory_order_release);
				if (Coord->Event) Coord->Event->Trigger();
				return;
			}

			MLDS->EnsureFilesDownloaded(MoveTemp(Requests),
				[Coord, OwnerCopy](const FMLWeightsDownloadEvent& E)
				{
					if (USam3CppSubsystem* SS = OwnerCopy.Get())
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

#if SAM3_CPP_HAVE_LIB
	// sam3_load_model returns std::make_shared<sam3_model>(), so the shared_ptr destructor
	// only runs the implicit ~sam3_model() — which leaves the ggml backend, GPU buffer,
	// and ggml context dangling. Call sam3_free_model() explicitly to release them; the
	// subsequent reset() then frees the wrapper struct itself.
	void FreeCachedSam3Model()
	{
		if (CachedSam3Model) {
			sam3_free_model(*CachedSam3Model);
			CachedSam3Model.reset();
		}
	}

	bool EnsureLoaded(const FSam3SegmentOptions& Opts)
	{
		const int32 RequestedThreads = (Opts.NumThreads > 0) ? Opts.NumThreads : 4;

		const bool bSameModel = CachedSam3Model
			&& CachedModelKind.IsSet()
			&& CachedModelKind.GetValue() == Opts.Model;
		const bool bSameState = bSameModel && CachedState
			&& CachedEncodeImageSize == Opts.EncodeImageSize
			&& CachedNumThreads == RequestedThreads;

		if (bSameModel && bSameState)
			return true;

		// Drop state if it's tied to params we're about to change. Drop the
		// model only when the model itself differs. State must go first since it
		// borrows model.backend.
		if (!bSameState) CachedState.reset();
		if (!bSameModel) {
			FreeCachedSam3Model();
			CachedModelKind.Reset();
			bCachedLoadFailed = false;
		}

		// Sticky failure: same params just failed, don't retry until something changes.
		if (bCachedLoadFailed && bSameModel)
			return false;

		if (!BlockingEnsureWeights(Opts.Model)) {
			UE_LOG(LogSam3CppSubsystem, Error,
				TEXT("weights download failed for sam3 model %d"), (int)Opts.Model);
			return false;
		}

		const FSam3WeightsFile& File = GetWeightsFile(Opts.Model);
		const FString Local = UMLWeightsDownloaderSubsystem::GetFilesystemPathForFilename(FString(File.Filename));
		if (!FPlatformFileManager::Get().GetPlatformFile().FileExists(*Local)) {
			UE_LOG(LogSam3CppSubsystem, Error,
				TEXT("expected weight file missing after download: %s"), *Local);
			bCachedLoadFailed = true;
			CachedModelKind = Opts.Model;
			return false;
		}

		sam3_params Params;
		Params.model_path = TCHAR_TO_UTF8(*Local);
		Params.use_gpu = true;
		Params.n_threads = RequestedThreads;
		Params.seed = Opts.Seed;
		Params.encode_img_size = Opts.EncodeImageSize;

		if (!CachedSam3Model)
		{
			CachedSam3Model = sam3_load_model(Params);
			if (!CachedSam3Model) {
				UE_LOG(LogSam3CppSubsystem, Error, TEXT("sam3_load_model failed for %s"), *Local);
				bCachedLoadFailed = true;
				CachedModelKind = Opts.Model;
				return false;
			}
			CachedModelKind = Opts.Model;
		}

		if (!CachedState)
		{
			CachedState = sam3_create_state(*CachedSam3Model, Params);
			if (!CachedState) {
				UE_LOG(LogSam3CppSubsystem, Error, TEXT("sam3_create_state failed"));
				bCachedLoadFailed = true;
				return false;
			}
			CachedEncodeImageSize = Opts.EncodeImageSize;
			CachedNumThreads = RequestedThreads;
		}

		bCachedLoadFailed = false;
		return true;
	}

	// Convert FImage (BGRA8 sRGB or G8) into a 3-channel RGB sam3_image.
	static bool ToSam3Image(const FImage& Src, sam3_image& Out)
	{
		const int32 W = (int32)Src.GetWidth();
		const int32 H = (int32)Src.GetHeight();
		if (W <= 0 || H <= 0 || Src.RawData.Num() == 0) return false;

		Out.width = W;
		Out.height = H;
		Out.channels = 3;
		Out.data.resize((size_t)W * (size_t)H * 3);

		const uint8* SrcBytes = Src.RawData.GetData();
		uint8* Dst = Out.data.data();
		const int64 PixelCount = (int64)W * (int64)H;

		switch (Src.Format)
		{
			case ERawImageFormat::BGRA8:
				for (int64 i = 0; i < PixelCount; ++i)
				{
					Dst[i * 3 + 0] = SrcBytes[i * 4 + 2]; // R ← B-slot
					Dst[i * 3 + 1] = SrcBytes[i * 4 + 1]; // G
					Dst[i * 3 + 2] = SrcBytes[i * 4 + 0]; // B ← R-slot
				}
				return true;

			case ERawImageFormat::G8:
				for (int64 i = 0; i < PixelCount; ++i)
				{
					const uint8 V = SrcBytes[i];
					Dst[i * 3 + 0] = V;
					Dst[i * 3 + 1] = V;
					Dst[i * 3 + 2] = V;
				}
				return true;

			default:
				UE_LOG(LogSam3CppSubsystem, Error,
					TEXT("ToSam3Image: unsupported FImage format %d (use BGRA8 or G8)"),
					(int)Src.Format);
				return false;
		}
	}

	static FSam3Mask MakeOutMask(const sam3_detection& Det)
	{
		FSam3Mask Out;
		Out.Width  = Det.mask.width;
		Out.Height = Det.mask.height;
		Out.IouScore = Det.mask.iou_score;
		Out.ObjScore = Det.mask.obj_score;
		Out.InstanceId = Det.mask.instance_id;
		Out.Box = FBox2f(FVector2f(Det.box.x0, Det.box.y0), FVector2f(Det.box.x1, Det.box.y1));
		Out.DetectionScore = Det.score;
		const int64 Bytes = (int64)Det.mask.data.size();
		if (Bytes > 0) {
			Out.MaskBytes.SetNumUninitialized((int32)Bytes);
			FMemory::Memcpy(Out.MaskBytes.GetData(), Det.mask.data.data(), Bytes);
		}
		return Out;
	}

	// Build a native sam3_mask from a UE byte-mask seed. Bytes are copied as-is
	// (sam3_tracker_add_instance_from_mask thresholds at >127 internally); only
	// the first W*H bytes are used. Returns false on bad dimensions / short buffer.
	static bool ToSam3Mask(const TArray<uint8>& Bytes, const FIntPoint& Size, sam3_mask& Out)
	{
		const int32 W = Size.X, H = Size.Y;
		if (W <= 0 || H <= 0) return false;
		const int64 Need = (int64)W * (int64)H;
		if ((int64)Bytes.Num() < Need) {
			UE_LOG(LogSam3CppSubsystem, Error,
				TEXT("ToSam3Mask: mask buffer (%d) smaller than %dx%d (%lld)"),
				Bytes.Num(), W, H, Need);
			return false;
		}
		Out.width  = W;
		Out.height = H;
		Out.data.resize((size_t)Need);
		FMemory::Memcpy(Out.data.data(), Bytes.GetData(), (size_t)Need);
		return true;
	}

	// Frame-0 output mask for the mask-seed path: the seed mask itself, tagged
	// with the tracker instance id (there is no decoded detection to report).
	static FSam3Mask MakeOutMaskFromMask(const sam3_mask& M, int32 InstanceId, float ObjScore)
	{
		FSam3Mask Out;
		Out.Width  = M.width;
		Out.Height = M.height;
		Out.ObjScore = ObjScore;
		Out.InstanceId = InstanceId;
		const int64 Bytes = (int64)M.data.size();
		if (Bytes > 0) {
			Out.MaskBytes.SetNumUninitialized((int32)Bytes);
			FMemory::Memcpy(Out.MaskBytes.GetData(), M.data.data(), Bytes);
		}
		return Out;
	}
#endif // SAM3_CPP_HAVE_LIB

	// Dispatch a one-shot Segment request: run RunOne and post the callback.
	void DispatchSegment(FRequest&& Req)
	{
		FSam3SegmentResult Result;
		const bool bOk = RunSegment(Req, Result);
		if (bShutdown.load(std::memory_order_acquire) || !Req.OnSegmentComplete)
			return;
		FSegmentComplete CB = MoveTemp(Req.OnSegmentComplete);
		AsyncTask(ENamedThreads::GameThread,
			[bOk, R = MoveTemp(Result), CB = MoveTemp(CB)]() mutable {
				CB(bOk, R);
			});
	}

	// Dispatch BeginSession: free any existing tracker, init a new one, return
	// the frame-0 mask. Updates the session table to Active on success or
	// removes the record on failure (under the owner's lock).
	void DispatchBeginSession(FRequest&& Req)
	{
		int32 InstanceId = -1;
		FSam3PropagateResult InitialResult;
		const bool bOk = RunBeginSession(Req, InstanceId, InitialResult);
		if (bShutdown.load(std::memory_order_acquire))
			return;

		// Reflect the outcome in the session table before firing the callback,
		// so the caller can immediately submit follow-up PropagateFrame calls.
		PublishSessionResult(Req.SessionId, bOk);

		if (!Req.OnBeginComplete) return;
		FBeginSessionComplete CB = MoveTemp(Req.OnBeginComplete);
		AsyncTask(ENamedThreads::GameThread,
			[bOk, InstanceId, R = MoveTemp(InitialResult), CB = MoveTemp(CB)]() mutable {
				CB(bOk, InstanceId, R);
			});
	}

	void DispatchPropagate(FRequest&& Req)
	{
		FSam3PropagateResult Result;
		const bool bOk = RunPropagate(Req, Result);
		if (bShutdown.load(std::memory_order_acquire) || !Req.OnPropagateComplete)
			return;
		FPropagateComplete CB = MoveTemp(Req.OnPropagateComplete);
		AsyncTask(ENamedThreads::GameThread,
			[bOk, R = MoveTemp(Result), CB = MoveTemp(CB)]() mutable {
				CB(bOk, R);
			});
	}

	void DispatchCloseSession(FRequest&& Req)
	{
#if SAM3_CPP_HAVE_LIB
		// Free the tracker only if it belongs to the session being closed —
		// a stale close (e.g. for a previous session replaced by a newer one)
		// should be a no-op.
		if (CachedTracker && ActiveSessionId == Req.SessionId) {
			CachedTracker.reset();
			ActiveSessionId = InvalidSam3SessionId;
		}
#else
		(void)Req;
#endif
	}

	void DispatchUnloadModel(FRequest&& /*Req*/)
	{
#if SAM3_CPP_HAVE_LIB
		// Drop everything: tracker, encoded state, and the model itself. Any
		// active session would have been closed by an earlier queued request
		// (FIFO ordering); if one is still attached we tear it down anyway —
		// the caller asked to free VRAM. Order matters: tracker/state borrow
		// model.backend, so they must die first.
		if (CachedTracker) {
			CachedTracker.reset();
			ActiveSessionId = InvalidSam3SessionId;
		}
		CachedState.reset();
		FreeCachedSam3Model();
#endif
		CachedModelKind.Reset();
		CachedEncodeImageSize = 0;
		CachedNumThreads = 0;
		bCachedLoadFailed = false;
		UE_LOG(LogSam3CppSubsystem, Log, TEXT("UnloadModel: cached model released"));
	}

	// Read+update session-table state from the worker. Performed under the
	// owner's lock so the game thread sees the new state atomically.
	void PublishSessionResult(FSam3SessionId Session, bool bOk)
	{
		USam3CppSubsystem* SS = OwnerWeak.Get();
		if (!SS) return;
		FScopeLock L(&SS->SessionTableLock);
		USam3CppSubsystem::FSessionRecord* Rec = SS->SessionTable.Find(Session);
		if (!Rec) return;	// the game thread already removed it (e.g. CloseSession raced in)
		if (bOk) {
			Rec->State = USam3CppSubsystem::ESessionState::Active;
		} else {
			SS->SessionTable.Remove(Session);
		}
	}

	// Snapshot the current session record. Returns false if the record is no
	// longer in the table (closed, failed, or never existed).
	bool LookupSession(FSam3SessionId Session, USam3CppSubsystem::ESessionState& OutState) const
	{
		const USam3CppSubsystem* SS = OwnerWeak.Get();
		if (!SS) return false;
		FScopeLock L(&SS->SessionTableLock);
		if (const USam3CppSubsystem::FSessionRecord* Rec = SS->SessionTable.Find(Session)) {
			OutState = Rec->State;
			return true;
		}
		return false;
	}

	bool RunSegment(const FRequest& Req, FSam3SegmentResult& OutResult)
	{
#if SAM3_CPP_HAVE_LIB
		FSam3CppModule& Mod = FSam3CppModule::Get();
		if (!Mod.IsLibraryLoaded()) {
			UE_LOG(LogSam3CppSubsystem, Error, TEXT("Sam3Cpp runtime not ready"));
			return false;
		}

		if (!EnsureLoaded(Req.Options))
			return false;

		// Validate prompt-mode against model capabilities upfront — sam3_segment_pcs
		// on a visual-only model would fail inside the native call anyway, but we
		// can give a much better error message here.
		if (Req.Options.PromptMode == ESam3PromptMode::PCS)
		{
			if (sam3_is_visual_only(*CachedSam3Model)) {
				UE_LOG(LogSam3CppSubsystem, Error,
					TEXT("PCS (text) prompt requires SAM3_Full; current model is visual-only"));
				return false;
			}
		}

		sam3_image Image;
		if (!ToSam3Image(Req.InputImage, Image))
			return false;

		if (!sam3_encode_image(*CachedState, *CachedSam3Model, Image)) {
			UE_LOG(LogSam3CppSubsystem, Error, TEXT("sam3_encode_image failed"));
			return false;
		}

		sam3_result NativeResult;
		if (Req.Options.PromptMode == ESam3PromptMode::PVS)
		{
			sam3_pvs_params P;
			P.pos_points.reserve((size_t)Req.Options.PositivePoints.Num());
			for (const FVector2f& V : Req.Options.PositivePoints)
				P.pos_points.push_back({ V.X, V.Y });
			P.neg_points.reserve((size_t)Req.Options.NegativePoints.Num());
			for (const FVector2f& V : Req.Options.NegativePoints)
				P.neg_points.push_back({ V.X, V.Y });
			if (Req.Options.bUseBox)
			{
				P.use_box = true;
				P.box.x0 = Req.Options.Box.Min.X;
				P.box.y0 = Req.Options.Box.Min.Y;
				P.box.x1 = Req.Options.Box.Max.X;
				P.box.y1 = Req.Options.Box.Max.Y;
			}
			P.multimask = Req.Options.bMultimask;

			if (P.pos_points.empty() && P.neg_points.empty() && !P.use_box) {
				UE_LOG(LogSam3CppSubsystem, Error,
					TEXT("PVS request has no points and no box"));
				return false;
			}

			NativeResult = sam3_segment_pvs(*CachedState, *CachedSam3Model, P);
		}
		else // PCS
		{
			sam3_pcs_params P;
			P.text_prompt = TCHAR_TO_UTF8(*Req.Options.TextPrompt);
			// Send a permissive floor to native so we still get the borderline candidates;
			// the actual user-chosen confidence cut-off is applied below as a plugin-level
			// post-filter (see the score_threshold loop after the native call returns).
			// This lets callers tune confidence interactively without re-running inference
			// for every threshold tweak.
			P.score_threshold = 0.1f;
			P.nms_threshold = Req.Options.NmsThreshold;
			P.pos_exemplars.reserve((size_t)Req.Options.PositiveExemplars.Num());
			for (const FBox2f& B : Req.Options.PositiveExemplars)
				P.pos_exemplars.push_back({ B.Min.X, B.Min.Y, B.Max.X, B.Max.Y });
			P.neg_exemplars.reserve((size_t)Req.Options.NegativeExemplars.Num());
			for (const FBox2f& B : Req.Options.NegativeExemplars)
				P.neg_exemplars.push_back({ B.Min.X, B.Min.Y, B.Max.X, B.Max.Y });

			NativeResult = sam3_segment_pcs(*CachedState, *CachedSam3Model, P);
		}

		// Plugin-level score filter (PCS only — PVS doesn't run a detection head whose
		// score is comparable to a user threshold). Native received a permissive 0.1 floor
		// so the candidate list here typically still includes borderline detections; we
		// drop them per the caller's ScoreThreshold so the user-facing confidence knob
		// can be adjusted interactively without re-running the model.
		const bool bApplyScoreFilter = (Req.Options.PromptMode == ESam3PromptMode::PCS);
		const float UserScoreThreshold = Req.Options.ScoreThreshold;
		int32 NumFiltered = 0;
		OutResult.Masks.Reserve((int32)NativeResult.detections.size());
		for (const sam3_detection& D : NativeResult.detections) {
			if (bApplyScoreFilter && D.score < UserScoreThreshold) {
				++NumFiltered;
				continue;
			}
			OutResult.Masks.Add(MakeOutMask(D));
		}
		OutResult.NumFilteredByScore = NumFiltered;

		// Drain NativeResult inside sam3.dll before stack unwind frees its inner
		// vectors via UE's overridden ::operator delete[]. See sam3_free_result
		// in sam3.h for the full allocator-pairing rationale.
		sam3_free_result(NativeResult);

		if (bApplyScoreFilter) {
			UE_LOG(LogSam3CppSubsystem, Log,
				TEXT("Segmented (%dx%d, model=%d, mode=PCS) → %d mask(s) [%d filtered below score %.3f]"),
				(int32)Req.InputImage.GetWidth(), (int32)Req.InputImage.GetHeight(),
				(int)Req.Options.Model,
				OutResult.Masks.Num(), NumFiltered, UserScoreThreshold);
		} else {
			UE_LOG(LogSam3CppSubsystem, Log,
				TEXT("Segmented (%dx%d, model=%d, mode=PVS) → %d mask(s)"),
				(int32)Req.InputImage.GetWidth(), (int32)Req.InputImage.GetHeight(),
				(int)Req.Options.Model,
				OutResult.Masks.Num());
		}
		return true;
#else
		(void)Req; (void)OutResult;
		UE_LOG(LogSam3CppSubsystem, Error,
			TEXT("Sam3Cpp library not built. Run Plugins/GSMLToolkit/_build_sam3cpp/build_*.bat then install_*.bat, then rebuild the project."));
		return false;
#endif
	}

	bool RunBeginSession(const FRequest& Req, int32& OutInstanceId, FSam3PropagateResult& OutResult)
	{
#if SAM3_CPP_HAVE_LIB
		FSam3CppModule& Mod = FSam3CppModule::Get();
		if (!Mod.IsLibraryLoaded()) {
			UE_LOG(LogSam3CppSubsystem, Error, TEXT("Sam3Cpp runtime not ready"));
			return false;
		}

		// Game thread may have removed the record (e.g. close-before-init).
		// If so, skip the work and report failure so the callback still fires.
		USam3CppSubsystem::ESessionState State;
		if (!LookupSession(Req.SessionId, State)) {
			UE_LOG(LogSam3CppSubsystem, Verbose,
				TEXT("BeginSession %d cancelled before init"), Req.SessionId);
			return false;
		}

		// Tear down any prior tracker (implicit-close semantics). The previous
		// session's record has already been removed by the game thread, so its
		// queued propagates will fail-fast at dequeue time.
		if (CachedTracker) {
			CachedTracker.reset();
			ActiveSessionId = InvalidSam3SessionId;
		}

		// Build a FSam3SegmentOptions just to drive EnsureLoaded; the model +
		// thread/seed/encode-size fields are the only ones it consults.
		FSam3SegmentOptions LoadOpts;
		LoadOpts.Model           = Req.SessionOptions.Model;
		LoadOpts.NumThreads      = Req.SessionOptions.NumThreads;
		LoadOpts.Seed            = Req.SessionOptions.Seed;
		LoadOpts.EncodeImageSize = Req.SessionOptions.EncodeImageSize;

		// Per-step timing — first call usually shows EnsureLoaded dominating (model
		// load + GPU upload + first-kernel JIT). Subsequent sessions should drop the
		// EnsureLoaded number to ~0 since CachedSam3Model/CachedState are reused.
		const double T0 = FPlatformTime::Seconds();
		if (!EnsureLoaded(LoadOpts))
			return false;
		const double T_Load = FPlatformTime::Seconds();

		sam3_image Image;
		if (!ToSam3Image(Req.InputImage, Image))
			return false;
		const double T_ToImage = FPlatformTime::Seconds();

		// Create a visual tracker. Every model in our catalog supports the
		// visual-tracker primitive (the text-driven sam3_create_tracker path
		// is only relevant for SAM3_Full's auto-detect mode, which this API
		// doesn't expose).
		sam3_visual_track_params VTParams;
		VTParams.assoc_iou_threshold = Req.SessionOptions.AssocIouThreshold;
		VTParams.max_keep_alive      = Req.SessionOptions.MaxKeepAlive;
		VTParams.recondition_every   = Req.SessionOptions.ReconditionEvery;
		VTParams.fill_hole_area      = Req.SessionOptions.FillHoleArea;
		CachedTracker = sam3_create_visual_tracker(*CachedSam3Model, VTParams);
		if (!CachedTracker) {
			UE_LOG(LogSam3CppSubsystem, Error, TEXT("sam3_create_visual_tracker failed"));
			return false;
		}
		const double T_CreateTracker = FPlatformTime::Seconds();

		// Encode frame 0 once. Both the one-shot segment (for the returned
		// frame-0 mask) and add_instance (to seed the tracker memory) read
		// the encoded state, so we don't pay for the encode twice.
		if (!sam3_encode_image(*CachedState, *CachedSam3Model, Image)) {
			UE_LOG(LogSam3CppSubsystem, Error, TEXT("sam3_encode_image failed (BeginSession)"));
			CachedTracker.reset();
			return false;
		}
		const double T_Encode = FPlatformTime::Seconds();

		// Two seeding paths share the timing/return code below, so declare the
		// outputs up front. Mask-seed wins when the caller supplied an InitialMask.
		const bool bUseMaskSeed = Req.SessionOptions.InitialMask.Num() > 0;
		int    InstanceId   = -1;
		double T_AddInstance = T_Encode;
		double T_Decode      = T_Encode;

		if (bUseMaskSeed)
		{
			// Mask-seed path: seed the tracker memory directly from the supplied
			// mask via sam3_tracker_add_instance_from_mask, bypassing the PVS prompt
			// encoder / mask decoder. InitialBox and the point prompts are ignored.
			sam3_mask Seed;
			if (!ToSam3Mask(Req.SessionOptions.InitialMask, Req.SessionOptions.InitialMaskSize, Seed)) {
				UE_LOG(LogSam3CppSubsystem, Error, TEXT("BeginSession: invalid InitialMask"));
				CachedTracker.reset();
				return false;
			}

			InstanceId = sam3_tracker_add_instance_from_mask(*CachedTracker, *CachedState,
				*CachedSam3Model, Seed, Req.SessionOptions.InitialMaskObjScore);
			if (InstanceId < 0) {
				UE_LOG(LogSam3CppSubsystem, Error, TEXT("sam3_tracker_add_instance_from_mask failed"));
				CachedTracker.reset();
				return false;
			}
			T_AddInstance = FPlatformTime::Seconds();

			// The frame-0 mask is the seed itself — there is no decode step to run.
			OutResult.Masks.Add(MakeOutMaskFromMask(Seed, InstanceId,
				Req.SessionOptions.InitialMaskObjScore));
			T_Decode = FPlatformTime::Seconds();
		}
		else
		{
			sam3_pvs_params PVS;
			PVS.use_box = true;
			PVS.box.x0 = Req.InitialBox.Min.X;
			PVS.box.y0 = Req.InitialBox.Min.Y;
			PVS.box.x1 = Req.InitialBox.Max.X;
			PVS.box.y1 = Req.InitialBox.Max.Y;
			PVS.multimask = false;

			// Optional point-prompts seed alongside the box. Caller has already filtered out
			// out-of-frame points (the tool projects through the captured-frame view and the
			// framing-rect crop before populating these); we just forward as-is.
			PVS.pos_points.reserve((size_t)Req.SessionOptions.InitialPositivePoints.Num());
			for (const FVector2f& V : Req.SessionOptions.InitialPositivePoints)
				PVS.pos_points.push_back({ V.X, V.Y });
			PVS.neg_points.reserve((size_t)Req.SessionOptions.InitialNegativePoints.Num());
			for (const FVector2f& V : Req.SessionOptions.InitialNegativePoints)
				PVS.neg_points.push_back({ V.X, V.Y });

			InstanceId = sam3_tracker_add_instance(*CachedTracker, *CachedState,
				*CachedSam3Model, PVS);
			if (InstanceId < 0) {
				UE_LOG(LogSam3CppSubsystem, Error, TEXT("sam3_tracker_add_instance failed"));
				CachedTracker.reset();
				return false;
			}
			T_AddInstance = FPlatformTime::Seconds();

			// Produce the frame-0 mask via a one-shot PVS decode against the
			// already-encoded state. Avoids an extra encode pass that calling
			// sam3_propagate_frame would do.
			sam3_result NativeResult = sam3_segment_pvs(*CachedState, *CachedSam3Model, PVS);
			OutResult.Masks.Reserve((int32)NativeResult.detections.size());
			for (const sam3_detection& D : NativeResult.detections) {
				FSam3Mask M = MakeOutMask(D);
				// segment_pvs doesn't know about tracker instance ids; tag the mask
				// with the id we just got from add_instance so callers can correlate.
				M.InstanceId = InstanceId;
				OutResult.Masks.Add(MoveTemp(M));
			}
			// Drain inside sam3.dll — see sam3_free_result in sam3.h.
			sam3_free_result(NativeResult);
			T_Decode = FPlatformTime::Seconds();
		}

		ActiveSessionId = Req.SessionId;
		OutInstanceId = InstanceId;

		UE_LOG(LogSam3CppSubsystem, Log,
			TEXT("BeginSession %d (%dx%d, model=%d) → instance=%d, %d mask(s)"),
			Req.SessionId,
			(int32)Req.InputImage.GetWidth(), (int32)Req.InputImage.GetHeight(),
			(int)Req.SessionOptions.Model,
			InstanceId, OutResult.Masks.Num());
		UE_LOG(LogSam3CppSubsystem, Log,
			TEXT("BeginSession %d timings: total=%.3fs  load=%.3fs  toImage=%.3fs  createTracker=%.3fs  encode=%.3fs  addInstance=%.3fs  decode=%.3fs"),
			Req.SessionId,
			T_Decode - T0,
			T_Load - T0,
			T_ToImage - T_Load,
			T_CreateTracker - T_ToImage,
			T_Encode - T_CreateTracker,
			T_AddInstance - T_Encode,
			T_Decode - T_AddInstance);
		return true;
#else
		(void)Req; (void)OutInstanceId; (void)OutResult;
		UE_LOG(LogSam3CppSubsystem, Error,
			TEXT("Sam3Cpp library not built. Run Plugins/GSMLToolkit/_build_sam3cpp/build_*.bat then install_*.bat, then rebuild the project."));
		return false;
#endif
	}

	bool RunPropagate(const FRequest& Req, FSam3PropagateResult& OutResult)
	{
#if SAM3_CPP_HAVE_LIB
		// Verify the session is still alive on both sides: the game thread
		// hasn't dropped it AND the worker's tracker is the one we expect.
		USam3CppSubsystem::ESessionState State;
		if (!LookupSession(Req.SessionId, State)) {
			UE_LOG(LogSam3CppSubsystem, Verbose,
				TEXT("PropagateFrame %d skipped — session closed"), Req.SessionId);
			return false;
		}
		if (!CachedTracker || ActiveSessionId != Req.SessionId) {
			UE_LOG(LogSam3CppSubsystem, Warning,
				TEXT("PropagateFrame %d skipped — no matching tracker"), Req.SessionId);
			return false;
		}

		sam3_image Image;
		if (!ToSam3Image(Req.InputImage, Image))
			return false;

		sam3_result NativeResult = sam3_propagate_frame(
			*CachedTracker, *CachedState, *CachedSam3Model, Image);

		OutResult.Masks.Reserve((int32)NativeResult.detections.size());
		for (const sam3_detection& D : NativeResult.detections)
			OutResult.Masks.Add(MakeOutMask(D));

		// Drain inside sam3.dll — see sam3_free_result in sam3.h.
		sam3_free_result(NativeResult);

		UE_LOG(LogSam3CppSubsystem, Verbose,
			TEXT("PropagateFrame %d (%dx%d) → %d mask(s)"),
			Req.SessionId,
			(int32)Req.InputImage.GetWidth(), (int32)Req.InputImage.GetHeight(),
			OutResult.Masks.Num());
		return true;
#else
		(void)Req; (void)OutResult;
		return false;
#endif
	}
};


USam3CppSubsystem* USam3CppSubsystem::Get()
{
	if (!GEngine) return nullptr;
	return GEngine->GetEngineSubsystem<USam3CppSubsystem>();
}

FSam3ModelCapabilities USam3CppSubsystem::GetModelCapabilities(ESam3Model Model)
{
	FSam3ModelCapabilities Caps;
	switch (Model)
	{
		case ESam3Model::SAM21_HieraTiny:
			Caps.bSupportsPVS = true;
			Caps.bSupportsPCS = false;
			Caps.ApproxFileBytes = 79ll * 1024 * 1024;
			break;
		case ESam3Model::SAM3_Visual:
			Caps.bSupportsPVS = true;
			Caps.bSupportsPCS = false;
			Caps.ApproxFileBytes = 946ll * 1024 * 1024;
			break;
		case ESam3Model::SAM3_Full:
			Caps.bSupportsPVS = true;
			Caps.bSupportsPCS = true;
			Caps.ApproxFileBytes = 1700ll * 1024 * 1024;
			break;
		case ESam3Model::EdgeTAM:
		default:
			Caps.bSupportsPVS = true;
			Caps.bSupportsPCS = false;
			Caps.ApproxFileBytes = 27ll * 1024 * 1024;
			break;
	}
	return Caps;
}

void USam3CppSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Worker is created lazily on first request — no thread cost when unused.
}

void USam3CppSubsystem::Deinitialize()
{
	if (Worker) {
		Worker->RequestStop();
	}
	if (WorkerThread) {
		// Kill(true) waits for Run() to return — the worker drains its current
		// request, frees the cached model/state, then exits.
		WorkerThread->Kill(/*bShouldWait=*/true);
		delete WorkerThread;
		WorkerThread = nullptr;
	}
	Worker.Reset();
	OnWeightsDownloadEvent.Clear();
	Super::Deinitialize();
}

void USam3CppSubsystem::EnsureWorkerStarted()
{
	if (WorkerThread != nullptr) return;
	Worker = MakePimpl<FWorker>(this);
	WorkerThread = FRunnableThread::Create(Worker.Get(), TEXT("Sam3Cpp.Worker"),
		0, TPri_BelowNormal);
}

void USam3CppSubsystem::RequestSegment(const FImage& InputImage,
	const FSam3SegmentOptions& Options, FSegmentComplete OnComplete)
{
	// Reject early on the calling thread for PCS-on-non-PCS-model so the caller
	// gets the failure callback without a worker round-trip.
	if (Options.PromptMode == ESam3PromptMode::PCS &&
		!GetModelCapabilities(Options.Model).bSupportsPCS)
	{
		AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
			CB(false, FSam3SegmentResult());
		});
		return;
	}

	// Refuse one-shot Segment requests while a session is active. The session
	// owns the worker's tracker + model cache, and a one-shot would race on
	// the same model state. Deferred failure preserves the contract that
	// OnComplete fires exactly once on the game thread.
	if (IsSessionActive())
	{
		UE_LOG(LogSam3CppSubsystem, Warning,
			TEXT("RequestSegment refused: a tracker session is active. Close it first."));
		AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
			CB(false, FSam3SegmentResult());
		});
		return;
	}

	EnsureWorkerStarted();
	FWorker::FRequest Req;
	Req.Kind = FWorker::ERequestKind::Segment;
	Req.InputImage = InputImage;
	Req.Options = Options;
	Req.OnSegmentComplete = MoveTemp(OnComplete);
	Worker->Enqueue(MoveTemp(Req));
}

FSam3SessionId USam3CppSubsystem::BeginSession(const FImage& InitialFrame,
	const FBox2f& InitialBox, const FSam3SessionOptions& Options,
	FBeginSessionComplete OnComplete)
{
	// Allocate a new id and reset the table: anyone else's pending init or
	// active session is implicitly closed. The worker's BeginSession handler
	// will free any leftover tracker; queued propagates for old ids fail
	// at dequeue when LookupSession comes back empty.
	const FSam3SessionId NewId = NextSessionId.fetch_add(1, std::memory_order_relaxed);

	{
		FScopeLock L(&SessionTableLock);
		SessionTable.Reset();
		FSessionRecord Rec;
		Rec.State = ESessionState::Pending;
		Rec.Model = Options.Model;
		SessionTable.Add(NewId, Rec);
	}

	EnsureWorkerStarted();
	FWorker::FRequest Req;
	Req.Kind = FWorker::ERequestKind::BeginSession;
	Req.InputImage = InitialFrame;
	Req.SessionId = NewId;
	Req.SessionOptions = Options;
	Req.InitialBox = InitialBox;
	Req.OnBeginComplete = MoveTemp(OnComplete);
	Worker->Enqueue(MoveTemp(Req));

	return NewId;
}

void USam3CppSubsystem::PropagateFrame(FSam3SessionId Session, const FImage& Frame,
	FPropagateComplete OnComplete)
{
	// Fast-path failure when the session is already known to be invalid at
	// submission time — saves the worker a wasted dequeue and a round trip
	// through ToSam3Image. The worker re-checks anyway in case CloseSession
	// races in between submission and dequeue.
	{
		FScopeLock L(&SessionTableLock);
		if (!SessionTable.Contains(Session))
		{
			AsyncTask(ENamedThreads::GameThread, [CB = MoveTemp(OnComplete)]() mutable {
				CB(false, FSam3PropagateResult());
			});
			return;
		}
	}

	EnsureWorkerStarted();
	FWorker::FRequest Req;
	Req.Kind = FWorker::ERequestKind::Propagate;
	Req.InputImage = Frame;
	Req.SessionId = Session;
	Req.OnPropagateComplete = MoveTemp(OnComplete);
	Worker->Enqueue(MoveTemp(Req));
}

void USam3CppSubsystem::UnloadModel()
{
	// Worker never started → nothing was ever loaded.
	if (!Worker.IsValid()) return;

	FWorker::FRequest Req;
	Req.Kind = FWorker::ERequestKind::UnloadModel;
	Worker->Enqueue(MoveTemp(Req));
}

void USam3CppSubsystem::CloseSession(FSam3SessionId Session)
{
	bool bWasInTable = false;
	{
		FScopeLock L(&SessionTableLock);
		bWasInTable = SessionTable.Remove(Session) > 0;
	}

	// Always queue the worker-side cleanup. If the worker has no tracker for
	// this session (e.g. close-before-init-completed) the handler is a no-op.
	// Calling with an unknown id is also legal — caller may not track exact
	// session lifetime, and idempotency is documented.
	if (bWasInTable && Worker.IsValid())
	{
		FWorker::FRequest Req;
		Req.Kind = FWorker::ERequestKind::CloseSession;
		Req.SessionId = Session;
		Worker->Enqueue(MoveTemp(Req));
	}
}

bool USam3CppSubsystem::IsSessionActive() const
{
	FScopeLock L(&SessionTableLock);
	return SessionTable.Num() > 0;
}

bool USam3CppSubsystem::IsSessionValid(FSam3SessionId Session) const
{
	FScopeLock L(&SessionTableLock);
	return SessionTable.Contains(Session);
}

bool USam3CppSubsystem::IsBusy() const
{
	return Worker.IsValid() && Worker->GetPendingCount() > 0;
}

void USam3CppSubsystem::BroadcastDownloadEvent(const FMLWeightsDownloadEvent& Event)
{
	OnWeightsDownloadEvent.Broadcast(Event);
}

bool USam3CppSubsystem::IsDownloadingWeights() const
{
	if (!Worker.IsValid()) return false;
	return !Worker->GetInFlightDownloadURL().IsEmpty();
}

bool USam3CppSubsystem::CancelInFlightDownload()
{
	if (!Worker.IsValid()) return false;
	const FString URL = Worker->GetInFlightDownloadURL();
	if (URL.IsEmpty()) return false;

	// Hand cancellation to the underlying downloader on the game thread (HTTP module
	// requirement). When the request actually finalises (Failed event), our existing
	// per-call lambda inside BlockingEnsureWeights sees Status==Failed and triggers
	// the coord event, unblocking the worker's Wait. The worker then returns false
	// up the stack and the in-flight Segment/BeginSession/Propagate callback fires
	// with bSuccess=false via the normal failure path.
	check(IsInGameThread());
	if (UMLWeightsDownloaderSubsystem* MLDS = UMLWeightsDownloaderSubsystem::Get())
	{
		MLDS->CancelInFlightDownload(URL);
		return true;
	}
	return false;
}
