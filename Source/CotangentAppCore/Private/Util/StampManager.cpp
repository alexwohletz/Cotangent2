#include "Util/StampManager.h"

#include "Engine/Texture2D.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#ifdef LoadImage
#undef LoadImage
#endif
#include "ImageUtils.h"
#include "ImageCore.h"


namespace local
{
	static bool ParseStampMode(const FString& In, EImageStampMode& Out)
	{
		if (In.Equals(TEXT("AlphaMask"), ESearchCase::IgnoreCase)) { Out = EImageStampMode::AlphaMask; return true; }
		if (In.Equals(TEXT("FullRGBA"), ESearchCase::IgnoreCase) ||
			In.Equals(TEXT("FullColor"), ESearchCase::IgnoreCase) ||
			In.Equals(TEXT("RGBA"), ESearchCase::IgnoreCase))
		{
			Out = EImageStampMode::FullRGBA;
			return true;
		}
		return false;
	}

	static bool ParseAlphaSource(const FString& In, EImageStampAlphaSource& Out)
	{
		const FString T = In.TrimStartAndEnd();
		if (T.Equals(TEXT("R"), ESearchCase::IgnoreCase) || T.Equals(TEXT("Red"), ESearchCase::IgnoreCase))   { Out = EImageStampAlphaSource::Red;   return true; }
		if (T.Equals(TEXT("G"), ESearchCase::IgnoreCase) || T.Equals(TEXT("Green"), ESearchCase::IgnoreCase)) { Out = EImageStampAlphaSource::Green; return true; }
		if (T.Equals(TEXT("B"), ESearchCase::IgnoreCase) || T.Equals(TEXT("Blue"), ESearchCase::IgnoreCase))  { Out = EImageStampAlphaSource::Blue;  return true; }
		if (T.Equals(TEXT("A"), ESearchCase::IgnoreCase) || T.Equals(TEXT("Alpha"), ESearchCase::IgnoreCase)) { Out = EImageStampAlphaSource::Alpha; return true; }
		if (T.Equals(TEXT("MaxRGB"), ESearchCase::IgnoreCase) || T.Equals(TEXT("Max"), ESearchCase::IgnoreCase)) { Out = EImageStampAlphaSource::MaxRGB; return true; }
		return false;
	}
}


bool FImageStamp::LoadPrimaryImage(const FString& AbsoluteImagePath)
{
	FImage SourceImage;
	if (!FImageUtils::LoadImage(*AbsoluteImagePath, SourceImage))
		return false;

	Width = (int)SourceImage.GetWidth();
	Height = (int)SourceImage.GetHeight();
	if (Width <= 0 || Height <= 0)
		return false;

	FImage ConvertedImage;
	SourceImage.CopyTo(ConvertedImage, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	bIsSRGB = true;

	const int64 NumPixels = (int64)Width * (int64)Height;
	ColorBuffer.SetNumUninitialized(NumPixels);
	const FColor* SrcColors = reinterpret_cast<const FColor*>(ConvertedImage.RawData.GetData());
	FMemory::Memcpy(ColorBuffer.GetData(), SrcColors, NumPixels * sizeof(FColor));

	ImagePath = AbsoluteImagePath;
	return true;
}


bool FImageStamp::LoadFromJson(const FString& AbsoluteJsonPath)
{
	FString JsonText;
	if (!FFileHelper::LoadFileToString(JsonText, *AbsoluteJsonPath))
		return false;

	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		return false;

	FString TypeStr;
	if (Root->TryGetStringField(TEXT("type"), TypeStr) && !TypeStr.IsEmpty())
	{
		EImageStampMode ParsedMode;
		if (local::ParseStampMode(TypeStr, ParsedMode))
			Mode = ParsedMode;
	}

	AlphaSource = EImageStampAlphaSource::Alpha;
	FString AlphaChannelStr;
	if (Root->TryGetStringField(TEXT("use_as_alpha_channel"), AlphaChannelStr))
	{
		EImageStampAlphaSource ParsedSource;
		if (local::ParseAlphaSource(AlphaChannelStr, ParsedSource))
			AlphaSource = ParsedSource;
	}

	FString PrimaryImageStr;
	if (!Root->TryGetStringField(TEXT("primary_image"), PrimaryImageStr) || PrimaryImageStr.IsEmpty())
		return false;

	// Resolve primary_image relative to the json file's folder.
	FString ResolvedImagePath = PrimaryImageStr;
	if (FPaths::IsRelative(ResolvedImagePath))
	{
		const FString JsonFolder = FPaths::GetPath(AbsoluteJsonPath);
		ResolvedImagePath = FPaths::Combine(JsonFolder, ResolvedImagePath);
	}
	FPaths::NormalizeFilename(ResolvedImagePath);

	if (!LoadPrimaryImage(ResolvedImagePath))
		return false;

	SourcePath = AbsoluteJsonPath;
	Name = FPaths::GetBaseFilename(AbsoluteJsonPath);

	return BuildThumbnailTexture();
}


bool FImageStamp::BuildThumbnailTexture()
{
	UTexture2D* NewTexture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!NewTexture)
		return false;

	NewTexture->SRGB = bIsSRGB ? 1 : 0;
	NewTexture->Filter = TF_Bilinear;
	NewTexture->AddressX = TA_Clamp;
	NewTexture->AddressY = TA_Clamp;
	NewTexture->NeverStream = true;

	const int64 NumPixels = (int64)Width * (int64)Height;

	// In AlphaMask mode the thumbnail is a solid-white tint: RGB = white, alpha = the
	// selected source channel as a raw byte. We deliberately don't sRGB-linearize the
	// source byte — the gamma curve crushes mid-tones, so antialiased edges end up looking
	// near-binary. Raw byte values preserve the visual gradient.
	TArray<FColor> SynthesizedPixels;
	const FColor* UploadPixels = ColorBuffer.GetData();
	if (Mode == EImageStampMode::AlphaMask)
	{
		SynthesizedPixels.SetNumUninitialized(NumPixels);
		for (int64 i = 0; i < NumPixels; ++i)
		{
			const FColor& Src = ColorBuffer[i];
			uint8 MaskByte = 0;
			switch (AlphaSource) {
				case EImageStampAlphaSource::Red:    MaskByte = Src.R; break;
				case EImageStampAlphaSource::Green:  MaskByte = Src.G; break;
				case EImageStampAlphaSource::Blue:   MaskByte = Src.B; break;
				case EImageStampAlphaSource::Alpha:  MaskByte = Src.A; break;
				case EImageStampAlphaSource::MaxRGB: MaskByte = FMath::Max3(Src.R, Src.G, Src.B); break;
			}
			SynthesizedPixels[i] = FColor(255, 255, 255, MaskByte);
		}
		UploadPixels = SynthesizedPixels.GetData();
	}

	{
		FTexture2DMipMap& Mip = NewTexture->GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, UploadPixels, NumPixels * sizeof(FColor));
		Mip.BulkData.Unlock();
	}
	NewTexture->UpdateResource();

	ThumbnailTexture.Reset(NewTexture);
	return true;
}


bool FStampManager::AddStampFolder(const FString& AbsoluteFolderPath)
{
	if (!FPaths::DirectoryExists(AbsoluteFolderPath))
		return false;
	Folders.AddUnique(AbsoluteFolderPath);
	return true;
}


FString FStampManager::GetStampsDir()
{
	// %LOCALAPPDATA%/Cotangent2/Stamps on Windows. UserSettingsDir() is the LOCALAPPDATA root
	// and is identical in editor and packaged builds, so stamps saved in dev appear in the
	// shipping build and vice-versa — no per-config special-casing, and writes never land in a
	// possibly non-writable install dir. Co-located with apikeys.ini and the ML weights.
	return FPaths::Combine(
		FPlatformProcess::UserSettingsDir(),
		TEXT("Cotangent2"),
		TEXT("Stamps"));
}


bool FStampManager::AddDefaultStampsFolder()
{
	const FString StampsDir = GetStampsDir();
	IPlatformFile& Platform = FPlatformFileManager::Get().GetPlatformFile();
	if (!Platform.DirectoryExists(*StampsDir))
		Platform.CreateDirectoryTree(*StampsDir);
	return AddStampFolder(StampsDir);
}


void FStampManager::ScanFolders()
{
	Stamps.Reset();

	for (const FString& Folder : Folders)
	{
		TArray<FString> JsonFiles;
		IFileManager::Get().FindFiles(JsonFiles, *(Folder / TEXT("*.json")), true, false);

		JsonFiles.Sort();

		for (const FString& Filename : JsonFiles)
		{
			FString FullPath = Folder / Filename;
			FImageStampPtr NewStamp = MakeShared<FImageStamp>();
			if (!NewStamp->LoadFromJson(FullPath))
				continue;

			if (FilterMode == EImageStampFilter::FullRGBAOnly && NewStamp->GetMode() != EImageStampMode::FullRGBA)
				continue;
			if (FilterMode == EImageStampFilter::AlphaMaskOnly && NewStamp->GetMode() != EImageStampMode::AlphaMask)
				continue;

			Stamps.Add(NewStamp);
		}
	}
}
