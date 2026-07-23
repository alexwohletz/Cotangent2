// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "Templates/PimplPtr.h"
#include "Delegates/Delegate.h"
#include "MLWeightsDownloaderSubsystem.h"

#include "LlamaCppSubsystem.generated.h"

class FRunnableThread;


/** Catalog of supported LLM models. */
enum class ELlamaModel : uint8
{
	Qwen3_4B_Instruct_Q4KM,   // Qwen3-4B-Instruct-2507 (Apache 2.0), Q4_K_M GGUF (~2.5 GB)
};


/**
 * Per-request generation options. Fields left at their sentinel values resolve
 * to model-appropriate defaults inside the worker.
 */
struct LLAMACPP_API FLlamaQueryOptions
{
	ELlamaModel Model = ELlamaModel::Qwen3_4B_Instruct_Q4KM;

	// Optional system prompt prepended via the model's chat template. Empty → none.
	FString SystemPrompt;

	// Hard ceiling on generated tokens for this query. The worker also stops on EOS.
	int32 MaxTokens = 512;

	// Sampling parameters. Temperature == 0 → greedy (argmax); positive → temperature
	// sampling with the given top-k / top-p / min-p filters chained ahead of it.
	float Temperature = 0.7f;
	int32 TopK = 40;
	float TopP = 0.95f;
	float MinP = 0.05f;

	// -1 → random.
	int64 Seed = -1;

	// Context window the llama_context is sized to. 0 → use the model's training
	// context length (n_ctx_train). Bumping past the model's trained ctx is allowed
	// by llama.cpp but may degrade quality.
	int32 ContextSize = 4096;

	// CPU thread count for prompt evaluation and token generation. -1 → auto
	// (FPlatformMisc::NumberOfCoresIncludingHyperthreads).
	int32 NumThreads = -1;
};


/**
 * Static, model-specific capability info for driving UI. Returned by
 * ULlamaCppSubsystem::GetModelCapabilities. Pure data, safe from any thread.
 */
struct LLAMACPP_API FLlamaModelCapabilities
{
	int32 NativeContextLength = 32768;   // n_ctx_train of the underlying model
	int32 DefaultMaxTokens = 512;
	const TCHAR* DisplayName = TEXT("");
};


/**
 * EngineSubsystem that owns the lifetime of a single llama_model + llama_context
 * pair and serializes generation requests through a dedicated worker thread.
 *
 * Generations are serial: a worker thread pulls FIFO from an internal queue and
 * runs them one at a time, so the cached llama_context is only ever touched
 * from one thread. The result delegate fires on the game thread, on a frame
 * after the request was enqueued.
 *
 * The native model is loaded lazily on the first request and freed in
 * Deinitialize() (on the worker thread, before it exits). Switching to a
 * different model tears the cached model+context down and rebuilds.
 *
 * Missing weight files are auto-downloaded on demand. While a download is in
 * flight, the worker blocks on it (the request just waits — generation is async
 * already, so callers see the download time as part of their normal latency).
 * Subscribe to OnWeightsDownloadEvent to drive UI feedback.
 */
UCLASS()
class LLAMACPP_API ULlamaCppSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()
public:
	/**
	 * Result delegate. bSuccess=false means generation failed (model not loaded,
	 * native call failed, download failed, etc.) — Response is empty in that case.
	 * Always invoked on the game thread.
	 */
	using FQueryComplete = TFunction<void(bool bSuccess, const FString& Response)>;

	/**
	 * Push a single-shot text-to-text query onto the worker queue. Returns
	 * immediately. Requests are processed serially in FIFO order. Options.Model
	 * selects which model to run; if its weights aren't on disk yet, the worker
	 * downloads them first (firing events through OnWeightsDownloadEvent) and
	 * then proceeds with generation.
	 *
	 * UserPrompt is wrapped via the model's embedded chat template (Qwen3 uses
	 * ChatML). If Options.SystemPrompt is non-empty it's included as a system
	 * message ahead of the user turn.
	 */
	void RequestQuery(const FString& UserPrompt, const FLlamaQueryOptions& Options,
		FQueryComplete OnComplete);

	/** True if the worker is currently running a generation or has any queued. */
	bool IsBusy() const;

	/**
	 * If a worker request is currently blocked downloading weights, cancel the
	 * HTTP fetch. The MLWeightsDownloader fires its Failed event, the worker
	 * unblocks up the stack, and the in-flight RequestQuery callback completes
	 * with bSuccess=false via the normal failure path. Partial file on disk is
	 * deleted by MLWeightsDownloader's standard failure handling.
	 *
	 * Returns true if a download was actually cancelled; false (no-op) if nothing
	 * is currently downloading. Safe to call from the game thread at any time.
	 */
	bool CancelInFlightDownload();

	/**
	 * True if a worker request is currently blocked downloading weights. UI uses
	 * this to decide whether a Cancel button should do anything.
	 */
	bool IsDownloadingWeights() const;

	/**
	 * If true, the worker frees the llama_model + llama_context after each
	 * completed generation, forcing a reload on the next request (slower, but
	 * reclaims ~2.5 GB of RAM). Defaults to false.
	 */
	void SetFreeContextAfterEachGeneration(bool bFree);
	bool GetFreeContextAfterEachGeneration() const;

	/**
	 * Multicast subscribers for weights-download progress. AddRaw / AddUObject /
	 * AddSP / AddLambda are all supported via FMLWeightsDownloadDelegate. Events
	 * always fire on the game thread, and are forwarded from the underlying
	 * MLWeightsDownloader subsystem.
	 */
	FMLWeightsDownloadDelegate OnWeightsDownloadEvent;

	/** Convenience accessor. Returns null if the subsystem hasn't been created yet. */
	static ULlamaCppSubsystem* Get();

	/** Static capability info for the given model. Pure data, safe from any thread. */
	static FLlamaModelCapabilities GetModelCapabilities(ELlamaModel Model);

	//~ Begin UEngineSubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End UEngineSubsystem

private:
	class FWorker;
	TPimplPtr<FWorker> Worker;
	FRunnableThread* WorkerThread = nullptr;

	bool bFreeContextAfterEachGen = false;

	void EnsureWorkerStarted();

	void BroadcastDownloadEvent(const FMLWeightsDownloadEvent& Event);
	friend class FWorker;
};
