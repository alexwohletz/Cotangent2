// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "Delegates/Delegate.h"

#include "MLWeightsDownloaderSubsystem.generated.h"


/** Lifecycle status for an ML weights download. */
enum class EMLDownloadStatus : uint8
{
	Started,    // first byte is about to be requested
	Progress,   // bytes-received/total update for the current file
	Completed,  // all requested file(s) are now on disk
	Failed,     // a file failed; partial output for that file is deleted
};


/**
 * Snapshot of an in-flight ML weights download. Always delivered on the game thread.
 *
 * For batch (EnsureFilesDownloaded) calls, FileIndex/FileCount describe the caller's
 * batch position and ProgressFraction is the best-effort overall fraction across all
 * files. For single-file (EnsureFileDownloaded) calls, FileIndex=0 and FileCount=1.
 *
 * BytesReceived/BytesTotal always describe the *current* file. BytesTotal is 0 when
 * the server didn't send a Content-Length header.
 */
struct MLWEIGHTSDOWNLOADER_API FMLWeightsDownloadEvent
{
	EMLDownloadStatus Status = EMLDownloadStatus::Started;
	FString URL;                    // remote URL of the current file
	FString Filename;               // local filename (caller-supplied)
	FString LocalPath;              // absolute on-disk path
	uint64 BytesReceived = 0;
	uint64 BytesTotal = 0;
	int32 FileIndex = 0;            // 0-based; for batch calls
	int32 FileCount = 1;            // 1 for single-file calls
	float ProgressFraction = 0.0f;  // 0..1 across all files in a batch; 1.0 on Completed
	FString FailureReason;          // populated on Failed
};


/** Single-file request for the batch API. */
struct MLWEIGHTSDOWNLOADER_API FMLDownloadRequest
{
	FString URL;        // remote URL — the unique ID for dedup
	FString Filename;   // local filename under the shared Weights/ dir
};


/**
 * Multicast variant for subsystems that want to forward download events to multiple
 * listeners (e.g. UI panels). Consuming subsystems wrap their own per-domain
 * delegate of this type and broadcast to it from inside their per-call lambda.
 */
DECLARE_MULTICAST_DELEGATE_OneParam(FMLWeightsDownloadDelegate, const FMLWeightsDownloadEvent& /*Event*/);


/**
 * EngineSubsystem that owns the shared Weights/ directory and serializes HTTP
 * downloads of ML model weight files for any caller.
 *
 * Files land in %LOCALAPPDATA%\Cotangent2\Weights\<Filename> on Windows (editor and
 * packaged builds share this single location, co-located with the API keys ini).
 *
 * The remote URL is the unique ID for deduplication: if two callers ask for the
 * same URL while a download is in flight, both callers' event callbacks fire
 * against the single underlying HTTP request — the file is only downloaded once.
 *
 * Existing files on disk are not re-downloaded (Completed fires immediately).
 *
 * All API entry points must be called from the game thread (HTTP module
 * requirement). All event callbacks fire on the game thread.
 */
UCLASS()
class MLWEIGHTSDOWNLOADER_API UMLWeightsDownloaderSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()
public:
	using FOnEvent = TFunction<void(const FMLWeightsDownloadEvent&)>;

	/** Convenience accessor. Returns null if the subsystem hasn't been created yet. */
	static UMLWeightsDownloaderSubsystem* Get();

	/** Directory all weights live in. Created lazily on first download. */
	static FString GetWeightsDir();

	/**
	 * Absolute filesystem path where a file with the given filename would land, regardless
	 * of whether it's present. The returned path is suitable for use with both UE APIs
	 * (IFileManager, IPlatformFile) and external libraries that call libc fopen. The weights
	 * dir lives under %LOCALAPPDATA% and is never sandbox-redirected, so this is effectively a
	 * plain absolute-path resolution — but it is still routed through IPlatformFile so the
	 * path stays correct for both UE I/O and fopen-based libs if the base dir ever changes.
	 */
	static FString GetFilesystemPathForFilename(const FString& Filename);

	/** Whether a file with the given filename is currently on disk. */
	static bool IsFilePresent(const FString& Filename);

	/**
	 * Ensure a single file at URL is on disk under Filename.
	 *
	 * Behavior:
	 *   - File already present  → Completed fires (next tick) and returns.
	 *   - URL already in flight → OnEvent is appended to the existing download's
	 *                             listener list; Started fires immediately for the
	 *                             new listener so it can sync up its UI.
	 *   - Otherwise             → Started fires, then Progress events as bytes
	 *                             arrive, then Completed (or Failed) on finish.
	 *
	 * Must be called from the game thread.
	 */
	void EnsureFileDownloaded(const FString& URL, const FString& Filename, FOnEvent OnEvent);

	/**
	 * Ensure every file in Files is on disk, downloading missing files sequentially
	 * in the order given. Events carry FileIndex/FileCount and aggregate
	 * ProgressFraction across the whole batch. Stops on first failure.
	 *
	 * Each file dedups individually against in-flight downloads from any caller.
	 *
	 * Must be called from the game thread.
	 */
	void EnsureFilesDownloaded(TArray<FMLDownloadRequest> Files, FOnEvent OnEvent);

	/**
	 * Cancel an in-flight download for the given URL. The underlying HTTP request is
	 * told to cancel, which causes OnProcessRequestComplete to fire with bConnected=false;
	 * the existing failure path then broadcasts a Failed event (with FailureReason set to
	 * "cancelled") to every listener and deletes the partial file on disk. No-op if no
	 * download with that URL is currently in flight. Must be called from the game thread.
	 */
	void CancelInFlightDownload(const FString& URL);

	//~ Begin UEngineSubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End UEngineSubsystem

private:
	/**
	 * Per-URL in-flight tracking. Listeners is the list of caller callbacks waiting
	 * on this download — multiple callers requesting the same URL share a single
	 * HTTP request and broadcast each event to every listener.
	 *
	 * LastBytesReceived/LastBytesTotal are cached so a late-joining listener can be
	 * fired a synthetic Started event at the current download position.
	 *
	 * Request is the live IHttpRequest, retained so CancelInFlightDownload can call
	 * CancelRequest() on it. The completion lambda holds its own ref via the captured
	 * State so dropping this pointer mid-cancel is fine.
	 */
	struct FInFlight
	{
		FString URL;
		FString Filename;
		FString LocalPath;	// final on-disk path; only exists once the download is complete
		FString TempPath;	// LocalPath + ".part" — the stream target until the atomic rename on success
		TArray<FOnEvent> Listeners;
		uint64 LastBytesReceived = 0;
		uint64 LastBytesTotal = 0;
		TSharedPtr<class IHttpRequest, ESPMode::ThreadSafe> Request;
		bool bCancelled = false;	// set by CancelInFlightDownload so the completion lambda reports "cancelled"
	};

	// Keyed by URL. Game-thread only.
	TMap<FString, TSharedRef<FInFlight>> InFlightByURL;

	// Internal: kick off (or join) a single-file download. The caller owns translating
	// the per-file events into batch events if needed.
	void StartOrJoin(const FString& URL, const FString& Filename, FOnEvent OnEvent);

	// Internal: broadcast an event to every listener of a given in-flight download.
	static void BroadcastTo(const FInFlight& State, const FMLWeightsDownloadEvent& Event);
};
