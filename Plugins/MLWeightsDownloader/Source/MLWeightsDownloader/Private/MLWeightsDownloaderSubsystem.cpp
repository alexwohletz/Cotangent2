// Copyright Gradientspace Corp. All Rights Reserved.

#include "MLWeightsDownloaderSubsystem.h"

#include "Engine/Engine.h"
#include "Async/Async.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogMLWeightsDownloader, Log, All);


UMLWeightsDownloaderSubsystem* UMLWeightsDownloaderSubsystem::Get()
{
	if (!GEngine) return nullptr;
	return GEngine->GetEngineSubsystem<UMLWeightsDownloaderSubsystem>();
}


FString UMLWeightsDownloaderSubsystem::GetWeightsDir()
{
	// %LOCALAPPDATA%\Cotangent2\Weights on Windows — co-located with the API keys
	// (see UCTAPIKeysManager::GetDefaultIniFilePath). UserSettingsDir() is the LOCALAPPDATA
	// root and is identical in editor and packaged builds, so dev and shipping share a single
	// on-disk weights copy. Unlike a Saved/-relative path this is never sandbox-redirected, so
	// the resolved physical path is exactly this and works directly with external libraries
	// that fopen the file (llama.cpp / sd.cpp / sam3 / onnx).
	return FPaths::Combine(
		FPlatformProcess::UserSettingsDir(),
		TEXT("Cotangent2"),
		TEXT("Weights"));
}


FString UMLWeightsDownloaderSubsystem::GetFilesystemPathForFilename(const FString& Filename)
{
	const FString Logical = FPaths::Combine(GetWeightsDir(), Filename);
	// Resolve through IPlatformFile so any active sandbox redirect (e.g. cooked / -game
	// builds remapping Saved/ writes to %LOCALAPPDATA%\<GameName>\Saved\) is applied.
	// In editor builds with no sandbox this is just ConvertRelativePathToFull. The
	// resolved path works for both UE FileManager I/O and external libraries that call
	// libc fopen — the latter does NOT go through IPlatformFile and so would otherwise
	// miss the redirect.
	return FPlatformFileManager::Get().GetPlatformFile().ConvertToAbsolutePathForExternalAppForRead(*Logical);
}


bool UMLWeightsDownloaderSubsystem::IsFilePresent(const FString& Filename)
{
	const FString LocalPath = GetFilesystemPathForFilename(Filename);
	return FPlatformFileManager::Get().GetPlatformFile().FileExists(*LocalPath);
}


void UMLWeightsDownloaderSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}


void UMLWeightsDownloaderSubsystem::Deinitialize()
{
	// HTTP requests in flight at engine shutdown will fire their completion lambdas
	// during teardown; we just drop our table so further joins can't happen. Existing
	// captured TSharedRef<FInFlight> instances in lambdas keep themselves alive.
	InFlightByURL.Empty();
	Super::Deinitialize();
}


void UMLWeightsDownloaderSubsystem::BroadcastTo(const FInFlight& State, const FMLWeightsDownloadEvent& Event)
{
	for (const FOnEvent& Listener : State.Listeners)
	{
		if (Listener) Listener(Event);
	}
}


void UMLWeightsDownloaderSubsystem::EnsureFileDownloaded(const FString& URL, const FString& Filename, FOnEvent OnEvent)
{
	check(IsInGameThread());
	StartOrJoin(URL, Filename, MoveTemp(OnEvent));
}


void UMLWeightsDownloaderSubsystem::StartOrJoin(const FString& URL, const FString& Filename, FOnEvent OnEvent)
{
	// Already a download in flight for this URL — join it.
	if (TSharedRef<FInFlight>* Existing = InFlightByURL.Find(URL))
	{
		TSharedRef<FInFlight> State = *Existing;
		State->Listeners.Add(OnEvent);

		// Fire a synthetic Started for the new listener so it can sync up its UI.
		// We replay the latest known byte counts so progress bars don't snap to 0.
		FMLWeightsDownloadEvent E;
		E.Status = EMLDownloadStatus::Started;
		E.URL = State->URL;
		E.Filename = State->Filename;
		E.LocalPath = State->LocalPath;
		E.BytesReceived = State->LastBytesReceived;
		E.BytesTotal = State->LastBytesTotal;
		if (OnEvent) OnEvent(E);
		return;
	}

	const FString LocalPath = GetFilesystemPathForFilename(Filename);

	// Already on disk — fire Completed and return. Done synchronously to mirror the
	// "real" path's eventual Completed (which also fires on the game thread).
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	if (PF.FileExists(*LocalPath))
	{
		FMLWeightsDownloadEvent E;
		E.Status = EMLDownloadStatus::Completed;
		E.URL = URL;
		E.Filename = Filename;
		E.LocalPath = LocalPath;
		E.ProgressFraction = 1.0f;
		if (OnEvent) OnEvent(E);
		return;
	}

	const FString Dir = GetWeightsDir();
	if (!PF.DirectoryExists(*Dir))
	{
		PF.CreateDirectoryTree(*Dir);
	}

	// Stream bytes into a sibling .part file and atomically rename it to LocalPath only
	// once the download completes successfully (see OnProcessRequestComplete below). This
	// keeps FileExists(LocalPath) meaning "complete" rather than "exists but possibly still
	// downloading" — the presence checks in EnsureFilesDownloaded's missing-scan and the
	// FileExists short-circuit above both depend on that distinction. A stale .part left by
	// a killed process is harmless: it's not at LocalPath so it never reads as present, and
	// the next writer for this URL truncates and reuses it.
	const FString TempPath = LocalPath + TEXT(".part");

	TSharedPtr<FArchive> Writer = MakeShareable(IFileManager::Get().CreateFileWriter(*TempPath));
	if (!Writer.IsValid())
	{
		FMLWeightsDownloadEvent E;
		E.Status = EMLDownloadStatus::Failed;
		E.URL = URL;
		E.Filename = Filename;
		E.LocalPath = LocalPath;
		E.FailureReason = FString::Printf(TEXT("failed to open file for writing: %s"), *TempPath);
		UE_LOG(LogMLWeightsDownloader, Error, TEXT("%s"), *E.FailureReason);
		if (OnEvent) OnEvent(E);
		return;
	}

	TSharedRef<FInFlight> State = MakeShared<FInFlight>();
	State->URL = URL;
	State->Filename = Filename;
	State->LocalPath = LocalPath;
	State->TempPath = TempPath;
	State->Listeners.Add(MoveTemp(OnEvent));
	TSharedRef<IHttpRequest> Req = FHttpModule::Get().CreateRequest();
	State->Request = Req;
	InFlightByURL.Add(URL, State);

	// Fire Started to all current listeners (just the originator at this point).
	{
		FMLWeightsDownloadEvent E;
		E.Status = EMLDownloadStatus::Started;
		E.URL = URL;
		E.Filename = Filename;
		E.LocalPath = LocalPath;
		BroadcastTo(*State, E);
	}

	UE_LOG(LogMLWeightsDownloader, Log, TEXT("downloading %s -> %s"), *URL, *LocalPath);

	Req->SetURL(URL);
	Req->SetVerb(TEXT("GET"));
	Req->SetResponseBodyReceiveStream(Writer.ToSharedRef());

	// Throttle progress events to ~5% increments to avoid log spam / event flood.
	TSharedRef<int32> LastFiredPct = MakeShared<int32>(-1);
	TWeakObjectPtr<UMLWeightsDownloaderSubsystem> SelfWeak(this);

	Req->OnRequestProgress64().BindLambda(
		[State, LastFiredPct](FHttpRequestPtr InReq, uint64 /*BytesSent*/, uint64 BytesReceived)
		{
			const FHttpResponsePtr Resp = InReq->GetResponse();
			const int64 Total = Resp.IsValid() ? Resp->GetContentLength() : 0;

			// Update latest known progress so late-joining listeners can sync.
			State->LastBytesReceived = BytesReceived;
			State->LastBytesTotal = (Total > 0) ? (uint64)Total : 0;

			if (Total <= 0) return;
			const int32 Pct = (int32)((BytesReceived * 100ull) / (uint64)Total);
			if (Pct < *LastFiredPct + 5) return;
			*LastFiredPct = Pct;

			UE_LOG(LogMLWeightsDownloader, Log, TEXT("%s  %3d%%  (%.1f / %.1f MB)"),
				*State->Filename, Pct,
				BytesReceived / (1024.0 * 1024.0), Total / (1024.0 * 1024.0));

			FMLWeightsDownloadEvent E;
			E.Status = EMLDownloadStatus::Progress;
			E.URL = State->URL;
			E.Filename = State->Filename;
			E.LocalPath = State->LocalPath;
			E.BytesReceived = BytesReceived;
			E.BytesTotal = (uint64)Total;
			E.ProgressFraction = FMath::Clamp(float(double(BytesReceived) / double(Total)), 0.0f, 1.0f);
			BroadcastTo(*State, E);
		});

	Req->OnProcessRequestComplete().BindLambda(
		[SelfWeak, State, Writer](FHttpRequestPtr InReq, FHttpResponsePtr Resp, bool bConnected)
		{
			Writer->Close();
			const int32 Code = Resp.IsValid() ? Resp->GetResponseCode() : -1;
			const bool bOk = bConnected && Resp.IsValid() && EHttpResponseCodes::IsOk(Code);

			// Drop our table entry first so a same-URL request after this completion
			// kicks off a fresh download instead of joining a corpse.
			if (UMLWeightsDownloaderSubsystem* Self = SelfWeak.Get())
			{
				Self->InFlightByURL.Remove(State->URL);
			}

			// Break the State <-> Request ref cycle (State keeps Request so we can call
			// CancelRequest; Request owns this lambda which captures State by value).
			// HTTP module typically drops its own Req ref shortly after this lambda
			// returns, but clearing State->Request here makes the unwind order explicit.
			State->Request.Reset();

			FMLWeightsDownloadEvent E;
			E.URL = State->URL;
			E.Filename = State->Filename;
			E.LocalPath = State->LocalPath;

			if (!bOk)
			{
				E.Status = EMLDownloadStatus::Failed;
				if (State->bCancelled)
					E.FailureReason = TEXT("cancelled");
				else
					E.FailureReason = FString::Printf(TEXT("HTTP %d (connected=%d)"), Code, bConnected ? 1 : 0);
				UE_LOG(LogMLWeightsDownloader, Log,
					TEXT("download failed: %s; removing partial file %s"),
					*E.FailureReason, *State->TempPath);
				IFileManager::Get().Delete(*State->TempPath);
			}
			else
			{
				// Promote the completed .part file to its final name. Until this rename
				// succeeds LocalPath does not exist, so no other caller (or a later run)
				// can observe a half-written file as "present". Move replaces any stale
				// LocalPath left behind by older builds that wrote the final path directly.
				if (IFileManager::Get().Move(*State->LocalPath, *State->TempPath, /*bReplace=*/true))
				{
					UE_LOG(LogMLWeightsDownloader, Log, TEXT("download complete: %s"), *State->LocalPath);
					E.Status = EMLDownloadStatus::Completed;
					E.ProgressFraction = 1.0f;
				}
				else
				{
					E.Status = EMLDownloadStatus::Failed;
					E.FailureReason = FString::Printf(
						TEXT("failed to finalize download (move %s -> %s)"),
						*State->TempPath, *State->LocalPath);
					UE_LOG(LogMLWeightsDownloader, Error, TEXT("%s"), *E.FailureReason);
					IFileManager::Get().Delete(*State->TempPath);
				}
			}
			BroadcastTo(*State, E);
		});

	Req->ProcessRequest();
}


// === Batch ===
namespace
{
	struct FBatchState
	{
		TArray<FMLDownloadRequest> Files;
		TArray<int32> MissingIndices;       // indices into Files that were missing at batch start
		int32 BatchCursor = 0;              // position in MissingIndices
		UMLWeightsDownloaderSubsystem::FOnEvent OnEvent;
	};

	void StartNextInBatch(TSharedRef<FBatchState> State, TWeakObjectPtr<UMLWeightsDownloaderSubsystem> SelfWeak);

	void FireBatchTerminal(const FBatchState& State, EMLDownloadStatus Status,
		const FString& URL, const FString& Filename, const FString& LocalPath,
		const FString& FailureReason)
	{
		if (!State.OnEvent) return;
		FMLWeightsDownloadEvent E;
		E.Status = Status;
		E.URL = URL;
		E.Filename = Filename;
		E.LocalPath = LocalPath;
		E.FileIndex = State.BatchCursor;
		E.FileCount = State.MissingIndices.Num();
		E.ProgressFraction = (Status == EMLDownloadStatus::Completed) ? 1.0f : 0.0f;
		E.FailureReason = FailureReason;
		State.OnEvent(E);
	}

	void StartNextInBatch(TSharedRef<FBatchState> State, TWeakObjectPtr<UMLWeightsDownloaderSubsystem> SelfWeak)
	{
		if (State->BatchCursor >= State->MissingIndices.Num())
		{
			FireBatchTerminal(*State, EMLDownloadStatus::Completed, FString(), FString(), FString(), FString());
			return;
		}

		UMLWeightsDownloaderSubsystem* Self = SelfWeak.Get();
		if (!Self)
		{
			FireBatchTerminal(*State, EMLDownloadStatus::Failed, FString(), FString(), FString(),
				TEXT("MLWeightsDownloader subsystem went away"));
			return;
		}

		const int32 Idx = State->MissingIndices[State->BatchCursor];
		const FMLDownloadRequest& Req = State->Files[Idx];

		Self->EnsureFileDownloaded(Req.URL, Req.Filename,
			[State, SelfWeak](const FMLWeightsDownloadEvent& Per)
			{
				switch (Per.Status)
				{
					case EMLDownloadStatus::Started:
						// Batch already fired its own Started (or will not — if all were
						// pre-present). Nothing to forward here.
						return;

					case EMLDownloadStatus::Progress:
					{
						if (!State->OnEvent) return;
						const int32 N = State->MissingIndices.Num();
						const float CurFrac = (Per.BytesTotal > 0)
							? float(double(Per.BytesReceived) / double(Per.BytesTotal))
							: 0.0f;
						FMLWeightsDownloadEvent E = Per;
						E.FileIndex = State->BatchCursor;
						E.FileCount = N;
						E.ProgressFraction = (N > 0)
							? FMath::Clamp((float(State->BatchCursor) + CurFrac) / float(N), 0.0f, 1.0f)
							: 0.0f;
						State->OnEvent(E);
						return;
					}

					case EMLDownloadStatus::Completed:
						++State->BatchCursor;
						StartNextInBatch(State, SelfWeak);
						return;

					case EMLDownloadStatus::Failed:
					{
						if (!State->OnEvent) return;
						FMLWeightsDownloadEvent E = Per;
						E.FileIndex = State->BatchCursor;
						E.FileCount = State->MissingIndices.Num();
						State->OnEvent(E);
						return;
					}
				}
			});
	}
}


void UMLWeightsDownloaderSubsystem::EnsureFilesDownloaded(TArray<FMLDownloadRequest> Files, FOnEvent OnEvent)
{
	check(IsInGameThread());

	if (Files.Num() == 0)
	{
		FMLWeightsDownloadEvent E;
		E.Status = EMLDownloadStatus::Completed;
		E.FileCount = 0;
		E.ProgressFraction = 1.0f;
		if (OnEvent) OnEvent(E);
		return;
	}

	// Snapshot which files are missing right now. The actual fetch goes through
	// EnsureFileDownloaded per file, which dedups against any in-flight downloads
	// from other callers — so even a "missing" file may not actually trigger HTTP.
	TArray<int32> MissingIndices;
	for (int32 i = 0; i < Files.Num(); ++i)
	{
		if (!IsFilePresent(Files[i].Filename))
			MissingIndices.Add(i);
	}

	TSharedRef<FBatchState> State = MakeShared<FBatchState>();
	State->Files = MoveTemp(Files);
	State->MissingIndices = MoveTemp(MissingIndices);
	State->OnEvent = MoveTemp(OnEvent);

	if (State->MissingIndices.Num() == 0)
	{
		// Everything already on disk — single Completed and we're done.
		FMLWeightsDownloadEvent E;
		E.Status = EMLDownloadStatus::Completed;
		E.FileCount = 0;
		E.ProgressFraction = 1.0f;
		if (State->OnEvent) State->OnEvent(E);
		return;
	}

	// Fire batch Started, naming the first missing file so UI can show "downloading X".
	{
		const FMLDownloadRequest& First = State->Files[State->MissingIndices[0]];
		FMLWeightsDownloadEvent E;
		E.Status = EMLDownloadStatus::Started;
		E.URL = First.URL;
		E.Filename = First.Filename;
		E.LocalPath = GetFilesystemPathForFilename(First.Filename);
		E.FileIndex = 0;
		E.FileCount = State->MissingIndices.Num();
		if (State->OnEvent) State->OnEvent(E);
	}

	StartNextInBatch(State, TWeakObjectPtr<UMLWeightsDownloaderSubsystem>(this));
}


void UMLWeightsDownloaderSubsystem::CancelInFlightDownload(const FString& URL)
{
	check(IsInGameThread());
	TSharedRef<FInFlight>* Existing = InFlightByURL.Find(URL);
	if (!Existing)
		return;
	TSharedRef<FInFlight> State = *Existing;
	if (State->bCancelled)
		return;	// idempotent: cancel already requested
	State->bCancelled = true;
	UE_LOG(LogMLWeightsDownloader, Log, TEXT("cancelling in-flight download: %s"), *URL);
	if (State->Request.IsValid())
	{
		State->Request->CancelRequest();
		// CancelRequest is async — the completion lambda will run shortly and
		// fire the Failed event (with FailureReason="cancelled") and delete the
		// partial file via the standard failure path.
	}
}
