// Copyright Gradientspace Corp. All Rights Reserved.

#include "LlamaCppSubsystem.h"
#include "LlamaCpp.h"
#include "MLWeightsDownloaderSubsystem.h"

#include "Engine/Engine.h"
#include "Async/Async.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/Event.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMisc.h"

#include <atomic>
#include <vector>

THIRD_PARTY_INCLUDES_START
#include "llama.h"
THIRD_PARTY_INCLUDES_END

// See LlamaCpp.cpp for the full rationale. 0 (no prebuilt binaries) compiles out every
// llama_* call in this file so the module links; RunOne then fails every request with a
// "library not built" log. Cached-handle members stay declared (llama.h is present, so the
// pointer types resolve) — only the calls are gated.
#ifndef LLAMA_CPP_HAVE_LIB
#define LLAMA_CPP_HAVE_LIB 0
#endif

DEFINE_LOG_CATEGORY_STATIC(LogLlamaCppSubsystem, Log, All);


namespace
{
	// === Per-model weights catalog ===
	// Each entry maps to a single .gguf file. Local filenames are flattened (no
	// subdirectories) so they live side-by-side under MLWeightsDownloader's shared
	// Weights/ dir; URLs preserve the source repo's layout. The filename matches
	// what Z-Image's TextEncoderLLM entry uses, so the two callers dedup.

	struct FLlamaWeightsFile
	{
		const TCHAR* Filename;
		const TCHAR* URL;
	};

	const FLlamaWeightsFile* GetCatalog(ELlamaModel Model)
	{
		switch (Model)
		{
			case ELlamaModel::Qwen3_4B_Instruct_Q4KM:
			{
				static const FLlamaWeightsFile File = {
					TEXT("Qwen3-4B-Instruct-2507-Q4_K_M.gguf"),
					TEXT("https://huggingface.co/unsloth/Qwen3-4B-Instruct-2507-GGUF/resolve/main/Qwen3-4B-Instruct-2507-Q4_K_M.gguf")
				};
				return &File;
			}
		}
		return nullptr;
	}
}


/**
 * Worker that owns the cached llama_model + llama_context and pumps the request
 * queue. Lives entirely on its own dedicated thread; the game thread only
 * touches it through the synchronized Enqueue/RequestStop entry points.
 */
class ULlamaCppSubsystem::FWorker : public FRunnable
{
public:
	struct FRequest
	{
		FString UserPrompt;
		FLlamaQueryOptions Options;
		FQueryComplete OnComplete;
	};

	explicit FWorker(ULlamaCppSubsystem* InOwner)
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

			FString Response;
			const bool bOk = RunOne(Current, Response);
			PendingCount.fetch_sub(1, std::memory_order_relaxed);

			if (bFreeContextAfterEachGen.load(std::memory_order_relaxed) && CachedCtx) {
				FreeCachedContext();
			}

			if (!bShutdown.load(std::memory_order_acquire) && Current.OnComplete) {
				FQueryComplete Callback = MoveTemp(Current.OnComplete);
				FString Moved = MoveTemp(Response);
				AsyncTask(ENamedThreads::GameThread,
					[bOk, Out = MoveTemp(Moved), CB = MoveTemp(Callback)]() mutable {
						CB(bOk, Out);
					});
			}
		}

		// Free native state on the worker thread that created it, before exiting.
		FreeCachedContext();
		return 0;
	}

	virtual void Stop() override { RequestStop(); }
	//~ End FRunnable

private:
	TWeakObjectPtr<ULlamaCppSubsystem> OwnerWeak;

	FCriticalSection QueueLock;
	TArray<FRequest> Queue;	// guarded by QueueLock

	FEvent* WakeEvent = nullptr;
	std::atomic<bool> bShutdown{ false };
	std::atomic<int32> PendingCount{ 0 };

	struct FDownloadCoord
	{
		FEvent* Event = nullptr;
		std::atomic<bool> bOk{ false };
		// URLs of the batch this worker is currently blocked on, set by
		// BlockingEnsureWeights before publishing the coord; read by the subsystem's
		// CancelInFlightDownload so it can cancel each ML request individually. Always
		// length 1 for the Llama catalog today (single GGUF per model), but kept as
		// an array for symmetry with the SD path.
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
	TSharedPtr<FDownloadCoord> InFlightDownload;

public:
	// URLs of the batch currently in flight (empty if no download is active). Used
	// by the subsystem's CancelInFlightDownload to drive per-URL ML cancellation.
	TArray<FString> GetInFlightDownloadURLs() const
	{
		FScopeLock L(&InFlightLock);
		return InFlightDownload.IsValid() ? InFlightDownload->URLs : TArray<FString>();
	}

private:

	llama_model* CachedModel = nullptr;
	llama_context* CachedCtx = nullptr;
	TOptional<ELlamaModel> CachedModelKind;
	int32 CachedContextSize = 0;
	bool bCachedLoadFailed = false;

	std::atomic<bool> bFreeContextAfterEachGen{ false };

	void FreeCachedContext()
	{
#if LLAMA_CPP_HAVE_LIB
		if (CachedCtx) {
			llama_free(CachedCtx);
			CachedCtx = nullptr;
		}
		if (CachedModel) {
			llama_model_free(CachedModel);
			CachedModel = nullptr;
		}
#endif
		CachedModelKind.Reset();
		CachedContextSize = 0;
		bCachedLoadFailed = false;
	}

	bool BlockingEnsureWeights(ELlamaModel Model)
	{
		const FLlamaWeightsFile* File = GetCatalog(Model);
		if (File == nullptr) return false;

		TSharedRef<FDownloadCoord> Coord = MakeShared<FDownloadCoord>();
		Coord->URLs.Add(File->URL);  // recorded before publish so CancelInFlightDownload sees the in-flight URL

		{
			FScopeLock L(&InFlightLock);
			InFlightDownload = Coord;
		}

		FMLDownloadRequest Request;
		Request.URL = File->URL;
		Request.Filename = File->Filename;
		TArray<FMLDownloadRequest> Requests;
		Requests.Add(MoveTemp(Request));

		TWeakObjectPtr<ULlamaCppSubsystem> OwnerCopy = OwnerWeak;
		AsyncTask(ENamedThreads::GameThread, [Coord, OwnerCopy, Requests = MoveTemp(Requests)]() mutable {
			UMLWeightsDownloaderSubsystem* MLDS = UMLWeightsDownloaderSubsystem::Get();
			if (!MLDS) {
				UE_LOG(LogLlamaCppSubsystem, Error, TEXT("MLWeightsDownloader subsystem unavailable"));
				Coord->bOk.store(false, std::memory_order_release);
				if (Coord->Event) Coord->Event->Trigger();
				return;
			}

			MLDS->EnsureFilesDownloaded(MoveTemp(Requests),
				[Coord, OwnerCopy](const FMLWeightsDownloadEvent& E)
				{
					if (ULlamaCppSubsystem* SS = OwnerCopy.Get())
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

	bool EnsureModelLoaded(ELlamaModel RequestedModel, int32 RequestedContextSize)
	{
#if !LLAMA_CPP_HAVE_LIB
		(void)RequestedModel; (void)RequestedContextSize;
		return false;
#else
		if (CachedCtx && CachedModel
			&& CachedModelKind.IsSet() && CachedModelKind.GetValue() == RequestedModel
			&& CachedContextSize == RequestedContextSize)
			return true;

		// Different model or context size — tear down and rebuild.
		if (CachedCtx || CachedModel) {
			FreeCachedContext();
		}

		if (bCachedLoadFailed
			&& CachedModelKind.IsSet() && CachedModelKind.GetValue() == RequestedModel
			&& CachedContextSize == RequestedContextSize)
			return false;

		if (!BlockingEnsureWeights(RequestedModel)) {
			UE_LOG(LogLlamaCppSubsystem, Error,
				TEXT("weights download failed for model %d"), (int)RequestedModel);
			return false;
		}

		const FLlamaWeightsFile* File = GetCatalog(RequestedModel);
		if (!File) return false;

		FString LocalPath = UMLWeightsDownloaderSubsystem::GetFilesystemPathForFilename(FString(File->Filename));
		if (!FPlatformFileManager::Get().GetPlatformFile().FileExists(*LocalPath)) {
			UE_LOG(LogLlamaCppSubsystem, Error,
				TEXT("expected weight file missing after download: %s"), *LocalPath);
			bCachedLoadFailed = true;
			CachedModelKind = RequestedModel;
			CachedContextSize = RequestedContextSize;
			return false;
		}

		const FTCHARToUTF8 PathUtf8(*LocalPath);

		llama_model_params MParams = llama_model_default_params();
		MParams.n_gpu_layers = 0;	// CPU-only build — no offload
		MParams.use_mmap = true;
		MParams.use_mlock = false;

		llama_model* Model = llama_model_load_from_file(PathUtf8.Get(), MParams);
		if (Model == nullptr) {
			UE_LOG(LogLlamaCppSubsystem, Error, TEXT("llama_model_load_from_file failed for %s"), *LocalPath);
			bCachedLoadFailed = true;
			CachedModelKind = RequestedModel;
			CachedContextSize = RequestedContextSize;
			return false;
		}

		llama_context_params CParams = llama_context_default_params();
		const int32 NCtx = (RequestedContextSize > 0)
			? RequestedContextSize
			: FMath::Min<int32>(4096, llama_model_n_ctx_train(Model));
		CParams.n_ctx = NCtx;
		CParams.n_batch = FMath::Min<int32>(512, NCtx);
		CParams.n_ubatch = CParams.n_batch;
		CParams.no_perf = true;

		llama_context* Ctx = llama_init_from_model(Model, CParams);
		if (Ctx == nullptr) {
			UE_LOG(LogLlamaCppSubsystem, Error, TEXT("llama_init_from_model failed"));
			llama_model_free(Model);
			bCachedLoadFailed = true;
			CachedModelKind = RequestedModel;
			CachedContextSize = RequestedContextSize;
			return false;
		}

		CachedModel = Model;
		CachedCtx = Ctx;
		CachedModelKind = RequestedModel;
		CachedContextSize = NCtx;
		bCachedLoadFailed = false;
		return true;
#endif // LLAMA_CPP_HAVE_LIB
	}

	/**
	 * Format the conversation through the model's embedded chat template (Qwen3
	 * uses ChatML). Returns the formatted prompt string ready for tokenization.
	 */
	bool ApplyChatTemplate(const FString& SystemPrompt, const FString& UserPrompt, FString& OutFormatted)
	{
#if !LLAMA_CPP_HAVE_LIB
		(void)SystemPrompt; (void)UserPrompt; (void)OutFormatted;
		return false;
#else
		const FTCHARToUTF8 SysUtf8(*SystemPrompt);
		const FTCHARToUTF8 UserUtf8(*UserPrompt);

		std::vector<llama_chat_message> Messages;
		Messages.reserve(2);
		if (!SystemPrompt.IsEmpty()) {
			llama_chat_message M;
			M.role = "system";
			M.content = SysUtf8.Get();
			Messages.push_back(M);
		}
		{
			llama_chat_message M;
			M.role = "user";
			M.content = UserUtf8.Get();
			Messages.push_back(M);
		}

		const char* Tmpl = llama_model_chat_template(CachedModel, /*name=*/nullptr);
		if (Tmpl == nullptr) {
			UE_LOG(LogLlamaCppSubsystem, Warning,
				TEXT("Model has no chat template; falling back to raw user prompt"));
			OutFormatted = UserPrompt;
			return true;
		}

		// First call: probe for required buffer size by passing 0 capacity.
		std::vector<char> Buf;
		Buf.resize(1024);
		int32 Needed = llama_chat_apply_template(Tmpl, Messages.data(), Messages.size(),
			/*add_ass=*/true, Buf.data(), (int32)Buf.size());
		if (Needed < 0) {
			UE_LOG(LogLlamaCppSubsystem, Error, TEXT("llama_chat_apply_template failed"));
			return false;
		}
		if (Needed > (int32)Buf.size()) {
			Buf.resize(Needed);
			Needed = llama_chat_apply_template(Tmpl, Messages.data(), Messages.size(),
				/*add_ass=*/true, Buf.data(), (int32)Buf.size());
			if (Needed < 0) {
				UE_LOG(LogLlamaCppSubsystem, Error, TEXT("llama_chat_apply_template failed (resized)"));
				return false;
			}
		}

		const FUTF8ToTCHAR FormattedConv(Buf.data(), Needed);
		OutFormatted.Reset();
		OutFormatted.AppendChars(FormattedConv.Get(), FormattedConv.Length());
		return true;
#endif // LLAMA_CPP_HAVE_LIB
	}

	bool RunOne(const FRequest& Req, FString& OutResponse)
	{
#if !LLAMA_CPP_HAVE_LIB
		(void)Req; (void)OutResponse;
		UE_LOG(LogLlamaCppSubsystem, Error,
			TEXT("LlamaCpp library not built. Run Plugins/GSMLToolkit/_build_ggml + "
			     "_build_llamacpp build.bat + install.bat, then rebuild the project."));
		return false;
#else
		FLlamaCppModule& LL = FLlamaCppModule::Get();
		if (!LL.IsLibraryLoaded()) {
			UE_LOG(LogLlamaCppSubsystem, Error, TEXT("Native library not loaded"));
			return false;
		}

		const int32 RequestedCtx = (Req.Options.ContextSize > 0) ? Req.Options.ContextSize : 4096;
		if (!EnsureModelLoaded(Req.Options.Model, RequestedCtx))
			return false;

		// Reset the KV cache so this query starts clean — we don't carry conversation
		// state across RequestQuery calls. (Older llama.cpp exposed this as
		// llama_kv_self_clear / llama_kv_cache_clear; current builds route through the
		// memory_t handle.)
		llama_memory_clear(llama_get_memory(CachedCtx), /*data=*/true);

		const llama_vocab* Vocab = llama_model_get_vocab(CachedModel);
		if (Vocab == nullptr) {
			UE_LOG(LogLlamaCppSubsystem, Error, TEXT("llama_model_get_vocab returned null"));
			return false;
		}

		FString Formatted;
		if (!ApplyChatTemplate(Req.Options.SystemPrompt, Req.UserPrompt, Formatted))
			return false;

		const FTCHARToUTF8 PromptUtf8(*Formatted);
		const int32 PromptByteLen = PromptUtf8.Length();

		// Probe token count, then tokenize. parse_special=true so chat-template
		// control tokens like <|im_start|> tokenize correctly.
		int32 NTokens = -llama_tokenize(Vocab, PromptUtf8.Get(), PromptByteLen,
			nullptr, 0, /*add_special=*/true, /*parse_special=*/true);
		if (NTokens <= 0) {
			UE_LOG(LogLlamaCppSubsystem, Error, TEXT("llama_tokenize probe failed"));
			return false;
		}
		std::vector<llama_token> PromptTokens(NTokens);
		const int32 Got = llama_tokenize(Vocab, PromptUtf8.Get(), PromptByteLen,
			PromptTokens.data(), (int32)PromptTokens.size(),
			/*add_special=*/true, /*parse_special=*/true);
		if (Got <= 0) {
			UE_LOG(LogLlamaCppSubsystem, Error, TEXT("llama_tokenize failed"));
			return false;
		}
		PromptTokens.resize(Got);

		// Build sampler chain. Order matters: filters first, then dist (which actually
		// draws). When Temperature == 0 we collapse to greedy.
		llama_sampler_chain_params SChainParams = llama_sampler_chain_default_params();
		SChainParams.no_perf = true;
		llama_sampler* Sampler = llama_sampler_chain_init(SChainParams);
		if (Req.Options.Temperature <= 0.0f)
		{
			llama_sampler_chain_add(Sampler, llama_sampler_init_greedy());
		}
		else
		{
			if (Req.Options.TopK > 0)
				llama_sampler_chain_add(Sampler, llama_sampler_init_top_k(Req.Options.TopK));
			if (Req.Options.MinP > 0.0f && Req.Options.MinP < 1.0f)
				llama_sampler_chain_add(Sampler, llama_sampler_init_min_p(Req.Options.MinP, /*min_keep=*/1));
			if (Req.Options.TopP > 0.0f && Req.Options.TopP < 1.0f)
				llama_sampler_chain_add(Sampler, llama_sampler_init_top_p(Req.Options.TopP, /*min_keep=*/1));
			llama_sampler_chain_add(Sampler, llama_sampler_init_temp(Req.Options.Temperature));
			const uint32 SeedU32 = (Req.Options.Seed < 0) ? LLAMA_DEFAULT_SEED : (uint32)Req.Options.Seed;
			llama_sampler_chain_add(Sampler, llama_sampler_init_dist(SeedU32));
		}

		// Decode the prompt as a single batch. llama_batch_get_one returns a non-owning
		// view, so PromptTokens must outlive the decode call.
		llama_batch PromptBatch = llama_batch_get_one(PromptTokens.data(), (int32)PromptTokens.size());
		if (llama_decode(CachedCtx, PromptBatch) != 0) {
			UE_LOG(LogLlamaCppSubsystem, Error, TEXT("llama_decode (prompt) failed"));
			llama_sampler_free(Sampler);
			return false;
		}

		// Generation loop. Reuse a single-element batch for each generated token.
		FString Response;
		Response.Reserve(Req.Options.MaxTokens * 4);
		std::vector<char> PieceBuf;
		PieceBuf.resize(64);

		const int32 MaxNew = FMath::Max(1, Req.Options.MaxTokens);
		const int32 NCtx = llama_n_ctx(CachedCtx);
		// PromptTokens.size() prompt tokens already consumed; cap generation so total
		// stays under n_ctx with a small safety margin.
		const int32 GenCap = FMath::Min(MaxNew, FMath::Max(1, NCtx - (int32)PromptTokens.size() - 4));

		for (int32 i = 0; i < GenCap; ++i)
		{
			if (bShutdown.load(std::memory_order_acquire))
				break;

			const llama_token NewToken = llama_sampler_sample(Sampler, CachedCtx, /*idx=*/-1);

			if (llama_vocab_is_eog(Vocab, NewToken))
				break;

			// Stream the piece into Response. parse_special=false so we strip any
			// leftover chat-template control tokens from user-visible output.
			int32 NeededLen = llama_token_to_piece(Vocab, NewToken,
				PieceBuf.data(), (int32)PieceBuf.size(), /*lstrip=*/0, /*special=*/false);
			if (NeededLen < 0) {
				PieceBuf.resize(-NeededLen);
				NeededLen = llama_token_to_piece(Vocab, NewToken,
					PieceBuf.data(), (int32)PieceBuf.size(), /*lstrip=*/0, /*special=*/false);
			}
			if (NeededLen > 0)
			{
				const FUTF8ToTCHAR PieceConv(PieceBuf.data(), NeededLen);
				Response.AppendChars(PieceConv.Get(), PieceConv.Length());
			}

			llama_sampler_accept(Sampler, NewToken);

			llama_batch StepBatch = llama_batch_get_one(const_cast<llama_token*>(&NewToken), 1);
			if (llama_decode(CachedCtx, StepBatch) != 0) {
				UE_LOG(LogLlamaCppSubsystem, Error, TEXT("llama_decode (step) failed at token %d"), i);
				break;
			}
		}

		llama_sampler_free(Sampler);

		OutResponse = MoveTemp(Response);
		UE_LOG(LogLlamaCppSubsystem, Log,
			TEXT("Generated response (%d chars, model=%d)"),
			OutResponse.Len(), (int)Req.Options.Model);
		return true;
#endif // LLAMA_CPP_HAVE_LIB
	}
};


ULlamaCppSubsystem* ULlamaCppSubsystem::Get()
{
	if (!GEngine) return nullptr;
	return GEngine->GetEngineSubsystem<ULlamaCppSubsystem>();
}

FLlamaModelCapabilities ULlamaCppSubsystem::GetModelCapabilities(ELlamaModel Model)
{
	FLlamaModelCapabilities Caps;
	switch (Model)
	{
		case ELlamaModel::Qwen3_4B_Instruct_Q4KM:
		default:
			// Qwen3-4B-Instruct-2507 is trained at very long context; we just expose
			// a sane default. Caller can request larger via FLlamaQueryOptions::ContextSize.
			Caps.NativeContextLength = 32768;
			Caps.DefaultMaxTokens = 512;
			Caps.DisplayName = TEXT("Qwen3-4B-Instruct-2507 (Q4_K_M)");
			break;
	}
	return Caps;
}

void ULlamaCppSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Worker is created lazily on first request — no thread cost when unused.
}

void ULlamaCppSubsystem::Deinitialize()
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

void ULlamaCppSubsystem::EnsureWorkerStarted()
{
	if (WorkerThread != nullptr) return;
	Worker = MakePimpl<FWorker>(this);
	Worker->SetFreeContextAfterEachGeneration(bFreeContextAfterEachGen);
	WorkerThread = FRunnableThread::Create(Worker.Get(), TEXT("LlamaCpp.Worker"),
		0, TPri_BelowNormal);
}

void ULlamaCppSubsystem::RequestQuery(const FString& UserPrompt,
	const FLlamaQueryOptions& Options, FQueryComplete OnComplete)
{
	EnsureWorkerStarted();
	FWorker::FRequest Req;
	Req.UserPrompt = UserPrompt;
	Req.Options = Options;
	Req.OnComplete = MoveTemp(OnComplete);
	Worker->Enqueue(MoveTemp(Req));
}

bool ULlamaCppSubsystem::IsBusy() const
{
	return Worker.IsValid() && Worker->GetPendingCount() > 0;
}

void ULlamaCppSubsystem::SetFreeContextAfterEachGeneration(bool bFree)
{
	bFreeContextAfterEachGen = bFree;
	if (Worker)
		Worker->SetFreeContextAfterEachGeneration(bFree);
}

bool ULlamaCppSubsystem::GetFreeContextAfterEachGeneration() const
{
	return bFreeContextAfterEachGen;
}

void ULlamaCppSubsystem::BroadcastDownloadEvent(const FMLWeightsDownloadEvent& Event)
{
	OnWeightsDownloadEvent.Broadcast(Event);
}

bool ULlamaCppSubsystem::IsDownloadingWeights() const
{
	if (!Worker.IsValid()) return false;
	return Worker->GetInFlightDownloadURLs().Num() > 0;
}

bool ULlamaCppSubsystem::CancelInFlightDownload()
{
	if (!Worker.IsValid()) return false;
	const TArray<FString> URLs = Worker->GetInFlightDownloadURLs();
	if (URLs.Num() == 0) return false;

	// MLWeightsDownloader::CancelInFlightDownload requires the game thread (it touches
	// the live IHttpRequest map). The matching ML request fires its Failed event, the
	// worker unblocks up the stack, and the in-flight RequestQuery callback fires with
	// bSuccess=false via the normal failure path.
	check(IsInGameThread());
	UMLWeightsDownloaderSubsystem* MLDS = UMLWeightsDownloaderSubsystem::Get();
	if (!MLDS) return false;
	for (const FString& URL : URLs) {
		MLDS->CancelInFlightDownload(URL);
	}
	return true;
}
