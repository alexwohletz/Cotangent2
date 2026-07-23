#pragma once

#include "CoreMinimal.h"
#include "Math/Color.h"
#include "UObject/StrongObjectPtr.h"

class UTexture2D;


/**
 * How a stamp's pixels are interpreted by the brush evaluator.
 * - AlphaMask: stamp's selected channel modulates the active stroke color.
 * - FullRGBA:  stamp's RGBA is used directly; stroke color is ignored.
 */
enum class EImageStampMode : uint8
{
	AlphaMask,
	FullRGBA
};


/**
 * Channel of the stamp image to read as the alpha mask in AlphaMask mode.
 * Default Alpha; one of R/G/B can be selected for stamps stored as grayscale-in-RGB.
 * MaxRGB takes the per-pixel maximum of R/G/B (useful for color-anywhere masks).
 * R/G/B/A indices match Vector4f component order so the evaluator can index directly.
 */
enum class EImageStampAlphaSource : uint8
{
	Red = 0,
	Green = 1,
	Blue = 2,
	Alpha = 3,
	MaxRGB = 4
};


/**
 * Single image stamp defined by a .json file on disk. The JSON references a primary
 * image (PNG) and configures how the brush evaluator interprets it. Owns a CPU-side
 * BGRA8 buffer (used by the brush evaluator) and a UTexture2D thumbnail (used by UI
 * previews).
 */
class COTANGENTAPPCORE_API FImageStamp
{
public:
	FImageStamp() = default;

	//! Load stamp from a .json definition file. The JSON's primary_image path is resolved
	//! relative to the .json file's containing folder.
	bool LoadFromJson(const FString& AbsoluteJsonPath);

	const FString& GetName() const { return Name; }
	const FString& GetSourcePath() const { return SourcePath; }
	const FString& GetImagePath() const { return ImagePath; }

	int GetWidth() const { return Width; }
	int GetHeight() const { return Height; }
	const TArray<FColor>& GetColorBuffer() const { return ColorBuffer; }
	bool IsSRGB() const { return bIsSRGB; }

	EImageStampMode GetMode() const { return Mode; }
	void SetMode(EImageStampMode NewMode) { Mode = NewMode; }

	EImageStampAlphaSource GetAlphaSource() const { return AlphaSource; }
	void SetAlphaSource(EImageStampAlphaSource NewSource) { AlphaSource = NewSource; }

	UTexture2D* GetThumbnailTexture() const { return ThumbnailTexture.Get(); }

protected:
	FString Name;
	FString SourcePath;	// .json path
	FString ImagePath;	// resolved primary_image path
	TArray<FColor> ColorBuffer;
	int Width = 0;
	int Height = 0;
	bool bIsSRGB = true;
	EImageStampMode Mode = EImageStampMode::FullRGBA;
	EImageStampAlphaSource AlphaSource = EImageStampAlphaSource::Alpha;

	TStrongObjectPtr<UTexture2D> ThumbnailTexture;

	bool LoadPrimaryImage(const FString& AbsoluteImagePath);
	bool BuildThumbnailTexture();
};
typedef TSharedPtr<FImageStamp> FImageStampPtr;


/**
 * Restricts which stamps a manager keeps after ScanFolders(). Tools whose pipeline
 * only handles one stamp interpretation should set the matching filter so the
 * picker UI doesn't surface stamps the tool would silently ignore.
 */
enum class EImageStampFilter : uint8
{
	None,
	FullRGBAOnly,
	AlphaMaskOnly
};


/**
 * Owns the set of available image stamps loaded from disk. Stamp folders are
 * configured via AddStampFolder(); ScanFolders() walks those folders for .json
 * files and replaces the active stamp list.
 */
class COTANGENTAPPCORE_API FStampManager
{
public:
	FStampManager() = default;

	//! Absolute path to the shared user stamps folder (%LOCALAPPDATA%/Cotangent2/Stamps on
	//! Windows). UserSettingsDir-rooted, so it is identical in editor and packaged builds and
	//! is always writable — the single source of truth for both reading and saving stamps.
	static FString GetStampsDir();

	//! Add an absolute folder path to scan for .json stamps. Returns false if path doesn't exist.
	bool AddStampFolder(const FString& AbsoluteFolderPath);

	//! Add the default user stamps folder (see GetStampsDir()). Creates it if missing.
	bool AddDefaultStampsFolder();

	//! Set how ScanFolders() filters the loaded stamp list by mode. Call before ScanFolders().
	void SetFilterMode(EImageStampFilter NewFilter) { FilterMode = NewFilter; }
	EImageStampFilter GetFilterMode() const { return FilterMode; }

	//! Walk all configured folders for .json files and rebuild the stamp list.
	void ScanFolders();

	int GetNumStamps() const { return Stamps.Num(); }
	FImageStampPtr GetStamp(int Index) const { return Stamps.IsValidIndex(Index) ? Stamps[Index] : nullptr; }
	const TArray<FImageStampPtr>& GetStamps() const { return Stamps; }

protected:
	TArray<FString> Folders;
	TArray<FImageStampPtr> Stamps;
	EImageStampFilter FilterMode = EImageStampFilter::None;
};
typedef TSharedPtr<FStampManager> FStampManagerPtr;
