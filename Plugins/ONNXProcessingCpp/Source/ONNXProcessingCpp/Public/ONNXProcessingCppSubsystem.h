// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "Templates/PimplPtr.h"
#include "Delegates/Delegate.h"
#include "ImageCore.h"
#include "MLWeightsDownloaderSubsystem.h"

#include "ONNXProcessingCppSubsystem.generated.h"

class FRunnableThread;


/**
 * EngineSubsystem that owns a single cached ONNX model + instance and serializes
 * inference requests through a dedicated worker thread.
 *
 * Inference is serial: a worker pulls FIFO from an internal queue and runs one
 * at a time, so the cached NNE model instance is only ever touched from one
 * thread. Result delegates fire on the game thread.
 *
 * The ONNX model file is auto-downloaded on the first request that needs it.
 * While a download is in flight the worker blocks on it; subscribe to
 * OnWeightsDownloadEvent to drive UI feedback.
 *
 * The DirectML execution provider (NNERuntimeORTDml) is preferred when
 * available; falls back to CPU (NNERuntimeORTCpu) otherwise.
 */
UCLASS()
class ONNXPROCESSINGCPP_API UONNXProcessingCppSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()
public:
	/**
	 * Result delegate for RemoveBackground. bSuccess=false means inference failed
	 * (model load error, runtime missing, download failed, etc.) — Image is unspecified
	 * in that case. Always invoked on the game thread.
	 *
	 * On success, Image is BGRA8 sRGB at the same dimensions as the input, with the
	 * RGB channels copied from the input and the alpha channel containing the predicted
	 * foreground mask (0=fully transparent background, 255=fully opaque foreground).
	 */
	using FRemoveBackgroundComplete = TFunction<void(bool bSuccess, const FImage& Image)>;

	/**
	 * Push a background-removal request onto the worker queue. Returns immediately.
	 * InputImage may be any FImage; it's converted to BGRA8/sRGB internally and resized
	 * to the model's expected input dimensions. The output mask is resized back to the
	 * input image's dimensions before being delivered.
	 *
	 * Currently uses briaai/RMBG-1.4. The model file is downloaded on first use.
	 */
	void RemoveBackground(const FImage& InputImage, FRemoveBackgroundComplete OnComplete);

	/** True if the worker is currently running inference or has any queued. */
	bool IsBusy() const;

	/**
	 * Multicast subscribers for weights-download progress. Events always fire on
	 * the game thread, forwarded from the underlying MLWeightsDownloader subsystem.
	 */
	FMLWeightsDownloadDelegate OnWeightsDownloadEvent;

	/** Convenience accessor. Returns null if the subsystem hasn't been created yet. */
	static UONNXProcessingCppSubsystem* Get();

	//~ Begin UEngineSubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End UEngineSubsystem

private:
	class FWorker;
	TPimplPtr<FWorker> Worker;
	FRunnableThread* WorkerThread = nullptr;

	void EnsureWorkerStarted();

	// Called from the game-thread HTTP completion lambda inside FWorker; broadcasts
	// to listeners synchronously (already on the game thread).
	void BroadcastDownloadEvent(const FMLWeightsDownloadEvent& Event);
	friend class FWorker;
};
