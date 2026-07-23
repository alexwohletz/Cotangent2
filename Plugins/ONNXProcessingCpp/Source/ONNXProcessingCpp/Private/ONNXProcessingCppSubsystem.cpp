// Copyright Gradientspace Corp. All Rights Reserved.

#include "ONNXProcessingCppSubsystem.h"
#include "ONNXProcessingCpp.h"
#include "MLWeightsDownloaderSubsystem.h"

#include "Engine/Engine.h"
#include "Async/Async.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/Event.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "ImageCore.h"
#include "UObject/StrongObjectPtr.h"

#include "NNE.h"
#include "NNEModelData.h"
#include "NNERuntime.h"
#include "NNERuntimeCPU.h"
#include "NNERuntimeGPU.h"
#include "NNETypes.h"

#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogONNXProcessingCppSubsystem, Log, All);


namespace
{
	// RMBG-1.4 input/output shape and preprocessing constants. The model card
	// specifies a 1024x1024 RGB input normalized as (pixel/255 - 0.5), and emits
	// a single-channel sigmoid mask at the same resolution.
	constexpr int32 RMBG_INPUT_SIZE = 1024;
	constexpr int32 RMBG_INPUT_CHANNELS = 3;
	constexpr float RMBG_NORM_MEAN = 0.5f;
	constexpr float RMBG_NORM_INV_STD = 1.0f;

	// Runtime identifiers registered by the NNERuntimeORT plugin.
	const TCHAR* RUNTIME_NAME_DML = TEXT("NNERuntimeORTDml");
	const TCHAR* RUNTIME_NAME_CPU = TEXT("NNERuntimeORTCpu");

	// === ONNX weights catalog ===
	// briaai/RMBG-1.4 — single ~176 MB ONNX file. Input [1,3,1024,1024]
	// float32 normalized as (x/255 - 0.5); output [1,1,1024,1024] sigmoid.
	const TCHAR* RMBG_FILENAME = TEXT("rmbg_1_4_model.onnx");
	const TCHAR* RMBG_URL      = TEXT("https://huggingface.co/briaai/RMBG-1.4/resolve/main/onnx/model.onnx");
}


/**
 * Worker that owns the cached NNE model instance and pumps the request queue.
 * Lives entirely on its own dedicated thread; the game thread only touches it
 * through the synchronized Enqueue/RequestStop entry points.
 */
class UONNXProcessingCppSubsystem::FWorker : public FRunnable
{
public:
	struct FRequest
	{
		FImage InputImage;
		FRemoveBackgroundComplete OnComplete;
	};

	explicit FWorker(UONNXProcessingCppSubsystem* InOwner)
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

		// Unblock any in-flight game-thread wait.
		FScopeLock L(&InFlightLock);
		if (InFlightCoord.IsValid() && InFlightCoord->Event) {
			InFlightCoord->Event->Trigger();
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

			FImage Result;
			const bool bOk = RunOne(Current, Result);
			PendingCount.fetch_sub(1, std::memory_order_relaxed);

			if (!bShutdown.load(std::memory_order_acquire) && Current.OnComplete) {
				FRemoveBackgroundComplete Callback = MoveTemp(Current.OnComplete);
				FImage Moved = MoveTemp(Result);
				AsyncTask(ENamedThreads::GameThread,
					[bOk, Img = MoveTemp(Moved), CB = MoveTemp(Callback)]() mutable {
						CB(bOk, Img);
					});
			}
		}

		// Release NNE instances on the worker before exiting.
		CpuInstance.Reset();
		GpuInstance.Reset();
		RunSync = nullptr;
		return 0;
	}

	virtual void Stop() override { RequestStop(); }
	//~ End FRunnable

private:
	TWeakObjectPtr<UONNXProcessingCppSubsystem> OwnerWeak;

	FCriticalSection QueueLock;
	TArray<FRequest> Queue;

	FEvent* WakeEvent = nullptr;
	std::atomic<bool> bShutdown{ false };
	std::atomic<int32> PendingCount{ 0 };

	/**
	 * Coordination shared between the worker (waits on Event) and a one-shot
	 * game-thread lambda (triggers it). Held in TSharedRef so the FEvent outlives
	 * whichever side finishes last — matters during shutdown where the worker
	 * gives up its wait while a lambda is still scheduled.
	 */
	struct FCoord
	{
		FEvent* Event = nullptr;
		std::atomic<bool> bOk{ false };

		FCoord()
		{
			Event = FPlatformProcess::GetSynchEventFromPool(/*bIsManualReset=*/true);
		}
		~FCoord()
		{
			if (Event) {
				FPlatformProcess::ReturnSynchEventToPool(Event);
				Event = nullptr;
			}
		}
	};
	FCriticalSection InFlightLock;
	TSharedPtr<FCoord> InFlightCoord;

	// Cached NNE objects. Exactly one of CpuInstance / GpuInstance is set when
	// RunSync is non-null. Cleared together by ResetModel().
	TSharedPtr<UE::NNE::IModelInstanceCPU> CpuInstance;
	TSharedPtr<UE::NNE::IModelInstanceGPU> GpuInstance;
	UE::NNE::IModelInstanceRunSync* RunSync = nullptr;
	FString RuntimeNameUsed;
	bool bModelLoadFailed = false;

	void ResetModel()
	{
		CpuInstance.Reset();
		GpuInstance.Reset();
		RunSync = nullptr;
	}

	/** Block worker until RMBG weights are present on disk. */
	bool BlockingEnsureWeights()
	{
		TSharedRef<FCoord> Coord = MakeShared<FCoord>();
		{
			FScopeLock L(&InFlightLock);
			InFlightCoord = Coord;
		}

		TWeakObjectPtr<UONNXProcessingCppSubsystem> OwnerCopy = OwnerWeak;
		AsyncTask(ENamedThreads::GameThread, [Coord, OwnerCopy]() {
			UMLWeightsDownloaderSubsystem* MLDS = UMLWeightsDownloaderSubsystem::Get();
			if (!MLDS) {
				UE_LOG(LogONNXProcessingCppSubsystem, Error,
					TEXT("MLWeightsDownloader subsystem unavailable"));
				Coord->bOk.store(false, std::memory_order_release);
				if (Coord->Event) Coord->Event->Trigger();
				return;
			}

			MLDS->EnsureFileDownloaded(FString(RMBG_URL), FString(RMBG_FILENAME),
				[Coord, OwnerCopy](const FMLWeightsDownloadEvent& E)
				{
					if (UONNXProcessingCppSubsystem* SS = OwnerCopy.Get())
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
			InFlightCoord.Reset();
		}
		return Coord->bOk.load(std::memory_order_acquire);
	}

	/**
	 * Run the NNE setup (UNNEModelData::Init + Runtime->CreateModel*) on the game
	 * thread because UObject creation must happen there. Worker blocks until the
	 * resulting non-UObject TSharedPtr<IModelInstance*> comes back. After the
	 * lambda returns, the UNNEModelData itself can be released — the IModelCPU/GPU
	 * keeps its own reference to the optimized buffer via FSharedModelData.
	 */
	bool BlockingCreateInstance(const TArray<uint8>& ModelBytes)
	{
		struct FSetupResult
		{
			TSharedPtr<UE::NNE::IModelInstanceCPU> Cpu;
			TSharedPtr<UE::NNE::IModelInstanceGPU> Gpu;
			FString Runtime;
		};
		TSharedRef<FSetupResult> Out = MakeShared<FSetupResult>();
		TSharedRef<FCoord> Coord = MakeShared<FCoord>();
		{
			FScopeLock L(&InFlightLock);
			InFlightCoord = Coord;
		}

		// Copy the file data into a shared buffer the GT lambda can consume — the
		// worker keeps ownership of ModelBytes for the duration of the wait, so
		// passing a pointer would be safe, but a copy keeps lifetime obvious.
		TSharedRef<TArray<uint8>> BytesShared = MakeShared<TArray<uint8>>(ModelBytes);

		AsyncTask(ENamedThreads::GameThread, [Coord, Out, BytesShared]()
		{
			TConstArrayView64<uint8> Bytes(BytesShared->GetData(), BytesShared->Num());

			TStrongObjectPtr<UNNEModelData> Holder(NewObject<UNNEModelData>());
			Holder->Init(TEXT("onnx"), Bytes);

			// Try DirectML first.
			if (TWeakInterfacePtr<INNERuntimeGPU> RuntimeGpu = UE::NNE::GetRuntime<INNERuntimeGPU>(RUNTIME_NAME_DML);
				RuntimeGpu.IsValid())
			{
				if (RuntimeGpu->CanCreateModelGPU(Holder.Get()) == INNERuntimeGPU::ECanCreateModelGPUStatus::Ok)
				{
					if (TSharedPtr<UE::NNE::IModelGPU> Model = RuntimeGpu->CreateModelGPU(Holder.Get()))
					{
						if (TSharedPtr<UE::NNE::IModelInstanceGPU> Inst = Model->CreateModelInstanceGPU())
						{
							Out->Gpu = Inst;
							Out->Runtime = RUNTIME_NAME_DML;
							Coord->bOk.store(true, std::memory_order_release);
							if (Coord->Event) Coord->Event->Trigger();
							return;
						}
					}
				}
			}

			// CPU fallback.
			if (TWeakInterfacePtr<INNERuntimeCPU> RuntimeCpu = UE::NNE::GetRuntime<INNERuntimeCPU>(RUNTIME_NAME_CPU);
				RuntimeCpu.IsValid())
			{
				if (RuntimeCpu->CanCreateModelCPU(Holder.Get()) == INNERuntimeCPU::ECanCreateModelCPUStatus::Ok)
				{
					if (TSharedPtr<UE::NNE::IModelCPU> Model = RuntimeCpu->CreateModelCPU(Holder.Get()))
					{
						if (TSharedPtr<UE::NNE::IModelInstanceCPU> Inst = Model->CreateModelInstanceCPU())
						{
							Out->Cpu = Inst;
							Out->Runtime = RUNTIME_NAME_CPU;
							Coord->bOk.store(true, std::memory_order_release);
							if (Coord->Event) Coord->Event->Trigger();
							return;
						}
					}
				}
			}

			Coord->bOk.store(false, std::memory_order_release);
			if (Coord->Event) Coord->Event->Trigger();
		});

		Coord->Event->Wait();
		{
			FScopeLock L(&InFlightLock);
			InFlightCoord.Reset();
		}

		if (!Coord->bOk.load(std::memory_order_acquire))
			return false;

		CpuInstance = Out->Cpu;
		GpuInstance = Out->Gpu;
		RunSync = CpuInstance.IsValid() ? static_cast<UE::NNE::IModelInstanceRunSync*>(CpuInstance.Get())
		                                : static_cast<UE::NNE::IModelInstanceRunSync*>(GpuInstance.Get());
		RuntimeNameUsed = Out->Runtime;

		// Lock input shape once — RMBG always runs at fixed 1024x1024.
		TArray<UE::NNE::FTensorShape> InputShapes;
		InputShapes.Add(UE::NNE::FTensorShape::Make({ 1u, (uint32)RMBG_INPUT_CHANNELS, (uint32)RMBG_INPUT_SIZE, (uint32)RMBG_INPUT_SIZE }));
		if (RunSync->SetInputTensorShapes(InputShapes) != UE::NNE::EResultStatus::Ok)
		{
			UE_LOG(LogONNXProcessingCppSubsystem, Error,
				TEXT("SetInputTensorShapes failed (runtime=%s)"), *RuntimeNameUsed);
			ResetModel();
			return false;
		}

		UE_LOG(LogONNXProcessingCppSubsystem, Log,
			TEXT("RMBG-1.4 loaded on runtime '%s'"), *RuntimeNameUsed);
		return true;
	}

	bool EnsureModelLoaded()
	{
		if (RunSync != nullptr)
			return true;

		if (bModelLoadFailed)
			return false;

		if (!BlockingEnsureWeights())
		{
			UE_LOG(LogONNXProcessingCppSubsystem, Error, TEXT("RMBG weights download failed"));
			return false;	// don't sticky-cache — HTTP errors are transient
		}

		// Read the .onnx file into memory once and hand to NNE.
		const FString LocalPath = UMLWeightsDownloaderSubsystem::GetFilesystemPathForFilename(FString(RMBG_FILENAME));
		TArray<uint8> ModelBytes;
		if (!FFileHelper::LoadFileToArray(ModelBytes, *LocalPath))
		{
			UE_LOG(LogONNXProcessingCppSubsystem, Error,
				TEXT("failed to read RMBG model file: %s"), *LocalPath);
			bModelLoadFailed = true;
			return false;
		}

		if (!BlockingCreateInstance(ModelBytes))
		{
			UE_LOG(LogONNXProcessingCppSubsystem, Error, TEXT("failed to create NNE instance for RMBG"));
			bModelLoadFailed = true;
			return false;
		}
		return true;
	}

	/**
	 * Resize Source to RMBG_INPUT_SIZE^2 and pack into NCHW float buffer with the
	 * model's expected normalization. Source is converted through BGRA8/sRGB
	 * (gamma-aware resize) inside ResizeImageAllocDest.
	 */
	static void PreprocessInput(const FImage& Source, TArray<float>& OutNCHW)
	{
		FImage Resized;
		FImageCore::ResizeImageAllocDest(Source, Resized,
			RMBG_INPUT_SIZE, RMBG_INPUT_SIZE,
			ERawImageFormat::BGRA8, EGammaSpace::sRGB);

		const int64 Pixels = (int64)RMBG_INPUT_SIZE * (int64)RMBG_INPUT_SIZE;
		OutNCHW.SetNumUninitialized(Pixels * RMBG_INPUT_CHANNELS);

		const uint8* Src = Resized.RawData.GetData();
		float* Rp = OutNCHW.GetData() + 0 * Pixels;
		float* Gp = OutNCHW.GetData() + 1 * Pixels;
		float* Bp = OutNCHW.GetData() + 2 * Pixels;
		const float InvStd = RMBG_NORM_INV_STD;
		const float Mean = RMBG_NORM_MEAN;
		for (int64 i = 0; i < Pixels; ++i)
		{
			// FImage BGRA8 byte order is B,G,R,A.
			const float B = Src[i * 4 + 0] / 255.0f;
			const float G = Src[i * 4 + 1] / 255.0f;
			const float R = Src[i * 4 + 2] / 255.0f;
			Rp[i] = (R - Mean) * InvStd;
			Gp[i] = (G - Mean) * InvStd;
			Bp[i] = (B - Mean) * InvStd;
		}
	}

	/**
	 * Compose the final FImage: resize the model's mask back to the original
	 * input dimensions and write it into the alpha channel; copy RGB through
	 * from the original input (after format conversion to BGRA8/sRGB).
	 */
	static void PostprocessOutput(const FImage& Source, TConstArrayView<float> MaskNCHW,
		FImage& OutImage)
	{
		const int32 InW = (int32)Source.GetWidth();
		const int32 InH = (int32)Source.GetHeight();

		// Pack mask floats into a G8 (single-channel) FImage at model resolution,
		// using a Linear gamma space so the upcoming resize does not apply sRGB
		// curves to a probability mask.
		FImage MaskAtModelSize;
		MaskAtModelSize.Init(RMBG_INPUT_SIZE, RMBG_INPUT_SIZE, ERawImageFormat::G8, EGammaSpace::Linear);
		uint8* MaskBytes = MaskAtModelSize.RawData.GetData();
		const int64 Pixels = (int64)RMBG_INPUT_SIZE * (int64)RMBG_INPUT_SIZE;
		for (int64 i = 0; i < Pixels; ++i)
		{
			const float V = FMath::Clamp(MaskNCHW[i], 0.0f, 1.0f);
			MaskBytes[i] = (uint8)FMath::RoundToInt(V * 255.0f);
		}

		FImage MaskAtInputSize;
		FImageCore::ResizeImageAllocDest(MaskAtModelSize, MaskAtInputSize,
			InW, InH, ERawImageFormat::G8, EGammaSpace::Linear);

		// Build output BGRA8/sRGB: RGB from source, alpha from mask.
		FImage SourceBGRA;
		Source.CopyTo(SourceBGRA, ERawImageFormat::BGRA8, EGammaSpace::sRGB);

		OutImage.Init(InW, InH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		const int64 OutPixels = (int64)InW * (int64)InH;
		const uint8* SrcRGB = SourceBGRA.RawData.GetData();
		const uint8* MaskRGB = MaskAtInputSize.RawData.GetData();
		uint8* Dst = OutImage.RawData.GetData();
		for (int64 i = 0; i < OutPixels; ++i)
		{
			Dst[i * 4 + 0] = SrcRGB[i * 4 + 0]; // B
			Dst[i * 4 + 1] = SrcRGB[i * 4 + 1]; // G
			Dst[i * 4 + 2] = SrcRGB[i * 4 + 2]; // R
			Dst[i * 4 + 3] = MaskRGB[i];        // A = mask
		}
	}

	bool RunOne(const FRequest& Req, FImage& OutImage)
	{
		if (Req.InputImage.GetWidth() <= 0 || Req.InputImage.GetHeight() <= 0
			|| Req.InputImage.RawData.Num() == 0)
		{
			UE_LOG(LogONNXProcessingCppSubsystem, Error, TEXT("RemoveBackground: empty input image"));
			return false;
		}

		if (!EnsureModelLoaded())
			return false;

		TArray<float> InputBuffer;
		PreprocessInput(Req.InputImage, InputBuffer);

		const int32 OutElements = RMBG_INPUT_SIZE * RMBG_INPUT_SIZE;
		TArray<float> OutputBuffer;
		OutputBuffer.SetNumZeroed(OutElements);

		UE::NNE::FTensorBindingCPU InBinding;
		InBinding.Data = InputBuffer.GetData();
		InBinding.SizeInBytes = (uint64)InputBuffer.Num() * sizeof(float);

		UE::NNE::FTensorBindingCPU OutBinding;
		OutBinding.Data = OutputBuffer.GetData();
		OutBinding.SizeInBytes = (uint64)OutputBuffer.Num() * sizeof(float);

		const TArray<UE::NNE::FTensorBindingCPU> Inputs  = { InBinding };
		const TArray<UE::NNE::FTensorBindingCPU> Outputs = { OutBinding };

		const double T0 = FPlatformTime::Seconds();
		const UE::NNE::EResultStatus Status = RunSync->RunSync(Inputs, Outputs);
		const double T1 = FPlatformTime::Seconds();

		if (Status != UE::NNE::EResultStatus::Ok)
		{
			UE_LOG(LogONNXProcessingCppSubsystem, Error,
				TEXT("RunSync failed (runtime=%s)"), *RuntimeNameUsed);
			return false;
		}

		PostprocessOutput(Req.InputImage, OutputBuffer, OutImage);

		UE_LOG(LogONNXProcessingCppSubsystem, Log,
			TEXT("RMBG inference done in %.2f s (runtime=%s, input=%dx%d)"),
			T1 - T0, *RuntimeNameUsed,
			(int32)Req.InputImage.GetWidth(), (int32)Req.InputImage.GetHeight());
		return true;
	}
};


UONNXProcessingCppSubsystem* UONNXProcessingCppSubsystem::Get()
{
	if (!GEngine) return nullptr;
	return GEngine->GetEngineSubsystem<UONNXProcessingCppSubsystem>();
}

void UONNXProcessingCppSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Worker is created lazily on first request — no thread cost when unused.
}

void UONNXProcessingCppSubsystem::Deinitialize()
{
	if (Worker) {
		Worker->RequestStop();
	}
	if (WorkerThread) {
		WorkerThread->Kill(/*bShouldWait=*/true);
		delete WorkerThread;
		WorkerThread = nullptr;
	}
	Worker.Reset();
	OnWeightsDownloadEvent.Clear();
	Super::Deinitialize();
}

void UONNXProcessingCppSubsystem::EnsureWorkerStarted()
{
	if (WorkerThread != nullptr) return;
	Worker = MakePimpl<FWorker>(this);
	WorkerThread = FRunnableThread::Create(Worker.Get(), TEXT("ONNXProcessingCpp.Worker"),
		0, TPri_BelowNormal);
}

void UONNXProcessingCppSubsystem::RemoveBackground(const FImage& InputImage,
	FRemoveBackgroundComplete OnComplete)
{
	EnsureWorkerStarted();
	FWorker::FRequest Req;
	Req.InputImage = InputImage;
	Req.OnComplete = MoveTemp(OnComplete);
	Worker->Enqueue(MoveTemp(Req));
}

bool UONNXProcessingCppSubsystem::IsBusy() const
{
	return Worker.IsValid() && Worker->GetPendingCount() > 0;
}

void UONNXProcessingCppSubsystem::BroadcastDownloadEvent(const FMLWeightsDownloadEvent& Event)
{
	OnWeightsDownloadEvent.Broadcast(Event);
}
