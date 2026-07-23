#include "AppUI/CTStampBrowser.h"
#include "WidgetModel/GSUIControlPanel.h"
#include "Util/StampManager.h"
#include "GSToolsSystem.h"

#include "ImGuiModule.h"
#include "imgui.h"

#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

#ifdef LoadImage
#undef LoadImage
#endif
#include "ImageUtils.h"
#include "ImageCore.h"

#include "StableDiffusionCpp.h"
#include "StableDiffusionCppSubsystem.h"

#include "ONNXProcessingCppSubsystem.h"

#include "LlamaCppSubsystem.h"


namespace
{
	// Stock ImGui's InputTextMultiline doesn't support visual word-wrap. When this
	// flag is true the prompt input runs a CallbackEdit pass that scans each line
	// and substitutes the last space before any overflow with a literal '\n'.
	// Trade-off: the inserted newlines are baked into the saved prompt — copy/paste
	// or programmatic round-trips will see them. Toggle off to revert to plain
	// horizontal scroll behavior.
	constexpr bool kVibePromptWordWrap = false;

	int VibePromptWrapCallback(ImGuiInputTextCallbackData* Data)
	{
		if (Data->EventFlag != ImGuiInputTextFlags_CallbackEdit)
			return 0;
		const float WrapWidth = *(const float*)Data->UserData;
		if (WrapWidth <= 0.0f)
			return 0;

		ImFont* Font = ImGui::GetFont();
		if (!Font || Font->FontSize <= 0.0f)
			return 0;
		const float FontSize = ImGui::GetFontSize();
		const float Scale = FontSize / Font->FontSize;

		char* Buf = Data->Buf;
		const int Len = Data->BufTextLen;
		int LineStart = 0;
		while (LineStart < Len) {
			int LineEnd = LineStart;
			while (LineEnd < Len && Buf[LineEnd] != '\n')
				++LineEnd;

			const float LineW = Font->CalcTextSizeA(FontSize, FLT_MAX, 0.0f,
				Buf + LineStart, Buf + LineEnd).x;
			if (LineW > WrapWidth) {
				const char* WrapPos = Font->CalcWordWrapPositionA(Scale,
					Buf + LineStart, Buf + LineEnd, WrapWidth);
				const int WrapIdx = (int)(WrapPos - Buf);
				if (WrapIdx > LineStart && WrapIdx < LineEnd) {
					// Walk back to the nearest space and convert it to a newline.
					// Substitution preserves buffer length, so CursorPos stays valid
					// without manual fix-up.
					int BreakAt = -1;
					for (int j = WrapIdx; j > LineStart; --j) {
						if (Buf[j - 1] == ' ') { BreakAt = j - 1; break; }
					}
					if (BreakAt > LineStart) {
						Buf[BreakAt] = '\n';
						Data->BufDirty = true;
						LineStart = BreakAt + 1;
						continue;
					}
					// No space found — let an oversized word overflow rather than
					// hard-break it (would require buffer growth + cursor fix-up).
				}
			}
			LineStart = LineEnd + 1;
		}
		return 0;
	}

	static const TCHAR* ChannelLabel(EImageStampAlphaSource Src)
	{
		switch (Src) {
			case EImageStampAlphaSource::Red:    return TEXT("R");
			case EImageStampAlphaSource::Green:  return TEXT("G");
			case EImageStampAlphaSource::Blue:   return TEXT("B");
			case EImageStampAlphaSource::Alpha:  return TEXT("A");
			case EImageStampAlphaSource::MaxRGB: return TEXT("MaxRGB");
		}
		return TEXT("?");
	}

	static void DrawCheckerboardBackground(const ImVec2& TopLeft, const ImVec2& Size, float CellSize = 16.0f)
	{
		ImDrawList* DL = ImGui::GetWindowDrawList();
		const ImU32 ColLight = IM_COL32(60, 60, 60, 255);
		const ImU32 ColDark  = IM_COL32(40, 40, 40, 255);
		const ImVec2 BottomRight(TopLeft.x + Size.x, TopLeft.y + Size.y);
		DL->AddRectFilled(TopLeft, BottomRight, ColLight);
		const int NumCols = (int)FMath::CeilToFloat(Size.x / CellSize);
		const int NumRows = (int)FMath::CeilToFloat(Size.y / CellSize);
		for (int r = 0; r < NumRows; ++r) {
			for (int c = 0; c < NumCols; ++c) {
				if (((r + c) & 1) == 0) continue;
				const float X0 = TopLeft.x + c * CellSize;
				const float Y0 = TopLeft.y + r * CellSize;
				const float X1 = FMath::Min(X0 + CellSize, BottomRight.x);
				const float Y1 = FMath::Min(Y0 + CellSize, BottomRight.y);
				DL->AddRectFilled(ImVec2(X0, Y0), ImVec2(X1, Y1), ColDark);
			}
		}
	}

	// Set each pixel's alpha to its HSV "Value" (max of the R, G, B byte channels).
	// Operates in place on the BGRA8 buffer SD hands us. Cheap brightness-keyed
	// transparency: dark backgrounds drop out, bright foreground stays opaque.
	static void ApplyValueAsAlpha(FImage& Image)
	{
		const int64 NumPixels = (int64)Image.GetWidth() * (int64)Image.GetHeight();
		uint8* Pixels = Image.RawData.GetData();
		if (!Pixels) return;
		for (int64 i = 0; i < NumPixels; ++i) {
			uint8* P = Pixels + i * 4;
			P[3] = FMath::Max3(P[0], P[1], P[2]);
		}
	}

	static FString BuildStampInfo(const FImageStamp& Stamp)
	{
		const TCHAR* ModeLabel = (Stamp.GetMode() == EImageStampMode::AlphaMask) ? TEXT("AlphaMask") : TEXT("FullRGBA");
		FString Result = FString::Printf(TEXT("%s\nType: %s\n%dx%d"),
			*Stamp.GetName(), ModeLabel, Stamp.GetWidth(), Stamp.GetHeight());
		if (Stamp.GetMode() == EImageStampMode::AlphaMask)
			Result += FString::Printf(TEXT("\nAlpha From: %s"), ChannelLabel(Stamp.GetAlphaSource()));
		return Result;
	}
}


UCTStampBrowser::UCTStampBrowser()
{
	// Default to FLUX.2-klein-4B: Apache-2.0, fits 8 GB comfortably with auto-LowVRAM,
	// and is the only catalog entry that supports image-edit. Header keeps a forward
	// decl of ESDModel, so this can't be set inline alongside the field.
	SelectedModel = ESDModel::FluxKlein4B;
}

void UCTStampBrowser::Initialize()
{
	StampManager = MakeShared<FStampManager>();
	StampManager->AddDefaultStampsFolder();
	StampManager->ScanFolders();

	ControlPanel = std::make_shared<GS::ControlPanel>("Stamps");
	ControlPanel->SetAllowCollapse(true);
	ControlPanel->SetShowCloseButton(true);

	TWeakObjectPtr<UCTStampBrowser> SelfWeak(this);
	ControlPanel->SetMenuBarCallback([SelfWeak]() {
		if (UCTStampBrowser* Browser = SelfWeak.Get())
			Browser->DrawMenuBarContent();
	});

	ListWidget = std::make_shared<CTStampBrowserWidget>(TWeakObjectPtr<UCTStampBrowser>(this));
	ControlPanel->AddWidget(ListWidget);

	// Subscribe to weights-download events from every subsystem the Vibe pane can
	// trigger downloads through (SD for diffusion weights, ONNX for RMBG, Llama
	// for the filename query). All three broadcast FMLWeightsDownloadEvent so the
	// shared OnDownloadEvent handler is fine. AddUObject uses a weak ref
	// internally — invocations are skipped if `this` is GC'd before the subsystem.
	if (UStableDiffusionCppSubsystem* SD = UStableDiffusionCppSubsystem::Get())
		SD->OnWeightsDownloadEvent.AddUObject(this, &UCTStampBrowser::OnDownloadEvent);
	if (UONNXProcessingCppSubsystem* ONNX = UONNXProcessingCppSubsystem::Get())
		ONNX->OnWeightsDownloadEvent.AddUObject(this, &UCTStampBrowser::OnDownloadEvent);
	if (ULlamaCppSubsystem* Llama = ULlamaCppSubsystem::Get())
		Llama->OnWeightsDownloadEvent.AddUObject(this, &UCTStampBrowser::OnDownloadEvent);

	ApplyModelDefaults();
}

void UCTStampBrowser::ApplyModelDefaults()
{
	const FSDModelCapabilities Caps = UStableDiffusionCppSubsystem::GetModelCapabilities(SelectedModel);
	VibeSize = Caps.DefaultSize;
	VibeSteps = Caps.DefaultSteps;
	VibeCfgScale = Caps.DefaultCfgScale;
	// VibeSeed deliberately preserved — users typically lock a seed they like and try
	// different models with the same seed.
}

void UCTStampBrowser::OnDownloadEvent(const FMLWeightsDownloadEvent& Event)
{
	const bool bIsActiveStatus = (Event.Status == EMLDownloadStatus::Started
		|| Event.Status == EMLDownloadStatus::Progress);

	bDownloadActive            = bIsActiveStatus;
	DownloadCurrentFilename    = Event.Filename;
	DownloadFileIndex          = Event.FileIndex;
	DownloadFileCount          = Event.FileCount;
	DownloadBytesReceived      = Event.BytesReceived;
	DownloadBytesTotal         = Event.BytesTotal;
	DownloadProgressFraction   = Event.ProgressFraction;

	if (Event.Status == EMLDownloadStatus::Failed) {
		UE_LOG(LogTemp, Error, TEXT("CTStampBrowser: weights download failed (%s): %s"),
			*Event.Filename, *Event.FailureReason);
	}
}

FString UCTStampBrowser::GetDownloadStatusText() const
{
	if (!bDownloadActive)
		return FString();

	const int32 OneBased = DownloadFileIndex + 1;
	const int32 Count = FMath::Max(1, DownloadFileCount);
	if (DownloadBytesTotal > 0) {
		const double MBRecv  = double(DownloadBytesReceived) / (1024.0 * 1024.0);
		const double MBTotal = double(DownloadBytesTotal)    / (1024.0 * 1024.0);
		return FString::Printf(TEXT("%d/%d  %s   %.1f / %.1f MB"),
			OneBased, Count, *DownloadCurrentFilename, MBRecv, MBTotal);
	}
	return FString::Printf(TEXT("%d/%d  %s..."), OneBased, Count,
		DownloadCurrentFilename.IsEmpty() ? TEXT("(starting)") : *DownloadCurrentFilename);
}

std::shared_ptr<GS::Widget> UCTStampBrowser::GetWidget() const
{
	return ControlPanel;
}

void UCTStampBrowser::Show()
{
	RescanStamps();
	if (ControlPanel)
		ControlPanel->SetIsVisible(true);
}

void UCTStampBrowser::Hide()
{
	if (ControlPanel)
		ControlPanel->SetIsVisible(false);
}

bool UCTStampBrowser::IsVisible() const
{
	return ControlPanel && ControlPanel->GetIsVisible();
}

void UCTStampBrowser::RescanStamps()
{
	if (StampManager)
		StampManager->ScanFolders();
	if (ListWidget)
		ListWidget->ReleaseAllHandles();
	const int NumStamps = StampManager ? StampManager->GetNumStamps() : 0;
	if (SelectedIndex >= NumStamps)
		SelectedIndex = (NumStamps > 0) ? NumStamps - 1 : -1;
}

void UCTStampBrowser::SetSelectedIndex(int Index)
{
	const int NumStamps = StampManager ? StampManager->GetNumStamps() : 0;
	SelectedIndex = (Index >= 0 && Index < NumStamps) ? Index : -1;
}

void UCTStampBrowser::DeleteSelectedStamp()
{
	if (!StampManager) return;
	FImageStampPtr Stamp = StampManager->GetStamp(SelectedIndex);
	if (!Stamp.IsValid()) return;

	const FString JsonPath = Stamp->GetSourcePath();
	if (JsonPath.IsEmpty()) return;

	IFileManager& FileMgr = IFileManager::Get();
	if (!FileMgr.FileExists(*JsonPath))
		return;
	FileMgr.Delete(*JsonPath, /*RequireExists=*/false, /*EvenReadOnly=*/true);

	RescanStamps();
}

void UCTStampBrowser::EnterVibeMode()
{
	BrowserMode = ECTStampBrowserMode::Vibe;
}

void UCTStampBrowser::ExitVibeMode()
{
	BrowserMode = ECTStampBrowserMode::Browse;
}

void UCTStampBrowser::RequestVibe(const FString& Prompt)
{
	if (bVibing)
		return;

	UStableDiffusionCppSubsystem* SD = UStableDiffusionCppSubsystem::Get();
	if (!SD) {
		UE_LOG(LogTemp, Error, TEXT("CTStampBrowser: StableDiffusionCpp subsystem unavailable"));
		return;
	}

	bVibing = true;
	// Kick off the LLM filename query in parallel with the SD generation so the
	// PascalCase name is usually ready by the time the user clicks "Create".
	RequestFilenameQuery(Prompt);
	TWeakObjectPtr<UCTStampBrowser> SelfWeak(this);
	FSDTxt2ImgOptions Options;
	Options.Model = SelectedModel;
	Options.Width = VibeSize;
	Options.Height = VibeSize;
	Options.Steps = VibeSteps;
	Options.CfgScale = VibeCfgScale;
	// UI's 0 means "random" → translate to the subsystem's -1 sentinel. Any other
	// value is the literal seed (we store it as int32 because nobody types 64-bit
	// seeds by hand; widen to int64 for the SD API).
	Options.Seed = (VibeSeed == 0) ? -1 : (int64)VibeSeed;
	Options.bLowVRAM = UStableDiffusionCppSubsystem::RecommendLowVRAMFor(SelectedModel);
	SD->RequestTxt2Img(Prompt, Options,
		[SelfWeak](bool bSuccess, const FImage& Image) {
			if (UCTStampBrowser* Self = SelfWeak.Get())
				Self->OnVibeComplete(bSuccess, Image);
		});
}

ESDModel UCTStampBrowser::GetSelectedModel() const
{
	return SelectedModel;
}

void UCTStampBrowser::SetSelectedModel(ESDModel Model)
{
	if (SelectedModel == Model)
		return;
	SelectedModel = Model;
	ApplyModelDefaults();
}

void UCTStampBrowser::OnVibeComplete(bool bSuccess, const FImage& Image)
{
	if (!bSuccess) {
		bVibing = false;
		UE_LOG(LogTemp, Error, TEXT("CTStampBrowser: SD generation failed"));
		return;
	}

	const int W = (int)Image.GetWidth();
	const int H = (int)Image.GetHeight();
	if (W <= 0 || H <= 0) {
		bVibing = false;
		return;
	}

	// Post-process the raw SD output according to the user's selected background
	// removal mode. None publishes as-is; Value computes alpha = max(R,G,B)
	// locally; RemBG hands the image to the ONNX RMBG-1.4 subsystem (async).
	switch (BackgroundRemovalMode)
	{
		case ECTBackgroundRemovalMode::None:
		{
			PublishVibeImage(Image);
			bVibing = false;
			return;
		}
		case ECTBackgroundRemovalMode::Value:
		{
			FImage Modified = Image;
			ApplyValueAsAlpha(Modified);
			PublishVibeImage(Modified);
			bVibing = false;
			return;
		}
		case ECTBackgroundRemovalMode::RemBG:
		default:
			break;
	}

	// RemBG: stays in the "vibing" state until the ONNX pass returns. If the
	// subsystem isn't available or inference fails, fall back to publishing the
	// raw SD output.
	UONNXProcessingCppSubsystem* ONNX = UONNXProcessingCppSubsystem::Get();
	if (!ONNX) {
		PublishVibeImage(Image);
		bVibing = false;
		return;
	}

	TWeakObjectPtr<UCTStampBrowser> SelfWeak(this);
	FImage SDFallback = Image;	// kept so we can publish the un-masked SD result if removebg fails
	ONNX->RemoveBackground(Image,
		[SelfWeak, SDFallback = MoveTemp(SDFallback)](bool bRemoveSuccess, const FImage& MaskedImage) {
			UCTStampBrowser* Self = SelfWeak.Get();
			if (!Self)
				return;
			if (bRemoveSuccess) {
				Self->PublishVibeImage(MaskedImage);
			}
			else {
				UE_LOG(LogTemp, Warning, TEXT("CTStampBrowser: ONNX background removal failed; using raw SD image"));
				Self->PublishVibeImage(SDFallback);
			}
			Self->bVibing = false;
		});
}

void UCTStampBrowser::PublishVibeImage(const FImage& Image)
{
	const int W = (int)Image.GetWidth();
	const int H = (int)Image.GetHeight();
	if (W <= 0 || H <= 0)
		return;

	const int64 NumPixels = (int64)W * (int64)H;
	VibedPixels.SetNumUninitialized(NumPixels);
	// Source is BGRA8 in RawData, byte-compatible with FColor.
	FMemory::Memcpy(VibedPixels.GetData(), Image.RawData.GetData(), NumPixels * sizeof(FColor));
	VibedWidth = W;
	VibedHeight = H;

	UTexture2D* NewTex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
	if (NewTex) {
		NewTex->SRGB = 1;
		NewTex->Filter = TF_Bilinear;
		NewTex->AddressX = TA_Clamp;
		NewTex->AddressY = TA_Clamp;
		NewTex->NeverStream = true;
		FTexture2DMipMap& Mip = NewTex->GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, VibedPixels.GetData(), NumPixels * sizeof(FColor));
		Mip.BulkData.Unlock();
		NewTex->UpdateResource();
	}
	VibedTexture.Reset(NewTex);
	++VibedRefreshKey;
}

void UCTStampBrowser::RequestFilenameQuery(const FString& Prompt)
{
	// Skip the LLM round-trip when the prompt hasn't changed since the last
	// successful query — VibedFilename still holds the answer. Avoids re-firing
	// Llama on every Go click when the user re-vibes with the same prompt.
	if (Prompt == LastFilenameQueryPrompt && !VibedFilename.IsEmpty())
		return;
	LastFilenameQueryPrompt = Prompt;

	// Wipe any prior filename so the fallback kicks in if the new query fails or
	// the user clicks Create before it returns.
	VibedFilename.Reset();
	const int32 GenId = ++FilenameQueryGeneration;

	ULlamaCppSubsystem* Llama = ULlamaCppSubsystem::Get();
	if (!Llama)
		return;

	const FString FullPrompt = FString::Printf(
		TEXT("Generate a filename from the following text prompt used to create an image. ")
		TEXT("The filename should be 1-3 words, in PascalCase. Only return the filename, ")
		TEXT("no other text. The prompt is: %s"), *Prompt);

	FLlamaQueryOptions Options;
	Options.Temperature = 0.0f;	// greedy: deterministic, since we want one canonical name
	Options.MaxTokens = 64;

	TWeakObjectPtr<UCTStampBrowser> SelfWeak(this);
	Llama->RequestQuery(FullPrompt, Options,
		[SelfWeak, GenId](bool bSuccess, const FString& Response) {
			if (UCTStampBrowser* Self = SelfWeak.Get())
				Self->OnFilenameQueryComplete(GenId, bSuccess, Response);
		});
}

void UCTStampBrowser::OnFilenameQueryComplete(int32 QueryGen, bool bSuccess, const FString& Response)
{
	// Drop stale results from a previous vibe whose query was still in flight when
	// the user re-vibed. Only the latest generation is allowed to populate the field.
	if (QueryGen != FilenameQueryGeneration)
		return;
	if (!bSuccess)
		return;

	const FString Sanitized = SanitizeFilename(Response);
	if (!Sanitized.IsEmpty())
		VibedFilename = Sanitized;
}

FString UCTStampBrowser::SanitizeFilename(const FString& Raw)
{
	FString S = Raw;
	S.TrimStartAndEndInline();

	// Strip any pair of wrapping quotes/backticks the model may have added.
	while (S.Len() >= 2) {
		const TCHAR First = S[0];
		const TCHAR Last = S[S.Len() - 1];
		if ((First == TEXT('"') || First == TEXT('\'') || First == TEXT('`')) && Last == First) {
			S = S.Mid(1, S.Len() - 2);
			S.TrimStartAndEndInline();
		}
		else break;
	}

	// "Filename: GreenSlime" → "GreenSlime". Drop everything up to and including
	// the last colon if one is present.
	int32 ColonIdx = INDEX_NONE;
	if (S.FindLastChar(TEXT(':'), ColonIdx))
		S = S.Mid(ColonIdx + 1);
	S.TrimStartAndEndInline();

	// Concatenate all alphanumeric runs ("Green Slime" → "GreenSlime"; also drops
	// punctuation, newlines, and any non-ASCII the model might have leaked in).
	FString Result;
	Result.Reserve(S.Len());
	for (TCHAR C : S) {
		if (FChar::IsAlnum(C))
			Result.AppendChar(C);
	}

	const int32 MaxLen = 64;
	if (Result.Len() > MaxLen)
		Result = Result.Left(MaxLen);
	return Result;
}

bool UCTStampBrowser::CreateStampFromVibe(const FString& ExplicitFilename)
{
	if (!HasVibedImage())
		return false;

	const FString StampsDir = FStampManager::GetStampsDir();
	IPlatformFile& Platform = FPlatformFileManager::Get().GetPlatformFile();
	if (!Platform.DirectoryExists(*StampsDir))
		Platform.CreateDirectoryTree(*StampsDir);

	// Priority for the base name: caller-provided ExplicitFilename (sanitized) →
	// the LLM-generated PascalCase name → a static "VibeStamp" fallback so we
	// never block the save on the LLM. A numeric suffix is appended below to
	// avoid collisions on disk.
	FString BaseName;
	if (!ExplicitFilename.IsEmpty()) {
		BaseName = SanitizeFilename(ExplicitFilename);
	}
	if (BaseName.IsEmpty() && !VibedFilename.IsEmpty()) {
		BaseName = VibedFilename;
	}
	if (BaseName.IsEmpty()) {
		BaseName = TEXT("VibeStamp");
	}
	const FString OriginalBaseName = BaseName;
	FString PngPath = FPaths::Combine(StampsDir, BaseName + TEXT(".png"));
	FString JsonPath = FPaths::Combine(StampsDir, BaseName + TEXT(".json"));
	int Suffix = 1;
	while (Platform.FileExists(*PngPath) || Platform.FileExists(*JsonPath)) {
		BaseName = FString::Printf(TEXT("%s%d"), *OriginalBaseName, Suffix++);
		PngPath = FPaths::Combine(StampsDir, BaseName + TEXT(".png"));
		JsonPath = FPaths::Combine(StampsDir, BaseName + TEXT(".json"));
	}

	FImageView View(VibedPixels.GetData(), VibedWidth, VibedHeight, EGammaSpace::sRGB);
	if (!FImageUtils::SaveImageByExtension(*PngPath, View)) {
		UE_LOG(LogTemp, Error, TEXT("CTStampBrowser: failed to write PNG %s"), *PngPath);
		return false;
	}

	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	if (StampOutputType == ECTStampOutputType::Alpha) {
		Root->SetStringField(TEXT("type"), TEXT("AlphaMask"));
		Root->SetStringField(TEXT("use_as_alpha_channel"), TEXT("Alpha"));
	}
	else {
		Root->SetStringField(TEXT("type"), TEXT("FullRGBA"));
	}
	Root->SetStringField(TEXT("primary_image"), BaseName + TEXT(".png"));

	FString JsonText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonText);
	if (!FJsonSerializer::Serialize(Root, Writer)) {
		UE_LOG(LogTemp, Error, TEXT("CTStampBrowser: failed to serialize stamp JSON"));
		return false;
	}
	if (!FFileHelper::SaveStringToFile(JsonText, *JsonPath)) {
		UE_LOG(LogTemp, Error, TEXT("CTStampBrowser: failed to write JSON %s"), *JsonPath);
		return false;
	}

	RescanStamps();
	return true;
}

void UCTStampBrowser::DrawMenuBarContent()
{
	const bool bInVibeMode = (BrowserMode == ECTStampBrowserMode::Vibe);
	const bool bHasSelection = (SelectedIndex >= 0);

	if (ImGui::MenuItem("Delete Stamp", nullptr, false, bHasSelection && !bInVibeMode))
		DeleteSelectedStamp();

	ImGui::MenuItem("Show Checker", nullptr, &bShowCheckerboards);

	if (ImGui::MenuItem("Vibe Stamp", nullptr, false, !bInVibeMode))
		EnterVibeMode();

	// Right-aligned toggle for the detail pane (Browse mode only): < when expanded
	// (click to collapse), > when collapsed (click to expand).
	if (!bInVibeMode) {
		const char* ToggleLabel = bShowDetailPane ? "<" : ">";
		const float ToggleWidth = ImGui::CalcTextSize(ToggleLabel).x + ImGui::GetStyle().FramePadding.x * 2.0f;
		const float AvailX = ImGui::GetContentRegionAvail().x;
		if (AvailX > ToggleWidth)
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (AvailX - ToggleWidth));
		if (ImGui::MenuItem(ToggleLabel))
			bShowDetailPane = !bShowDetailPane;
	}
}


CTStampBrowserWidget::CTStampBrowserWidget(TWeakObjectPtr<UCTStampBrowser> Browser)
	: GS::CustomWidget(CustomWidgetType)
	, BrowserWeak(Browser)
{
}

CTStampBrowserWidget::~CTStampBrowserWidget()
{
	ReleaseAllHandles();
	ReleaseVibeHandle();
}

void CTStampBrowserWidget::ReleaseAllHandles()
{
	if (GS::IsAppShuttingDown())
		return;
	if (!FImGuiModule::IsAvailable())
		return;
	FImGuiModule& Module = FImGuiModule::Get();
	for (StampHandle& H : CachedHandles) {
		if (H.Handle.IsValid())
			Module.ReleaseTexture(H.Handle);
	}
	CachedHandles.Reset();
}

void CTStampBrowserWidget::ReleaseVibeHandle()
{
	if (GS::IsAppShuttingDown())
		return;
	if (VibePreviewHandle.IsValid() && FImGuiModule::IsAvailable())
		FImGuiModule::Get().ReleaseTexture(VibePreviewHandle);
	VibePreviewHandle = FImGuiTextureHandle();
	VibePreviewKey = -1;
}

FImGuiTextureHandle CTStampBrowserWidget::GetOrRegisterHandle(int Index, const TSharedPtr<FImageStamp>& Stamp)
{
	if (!Stamp.IsValid()) return FImGuiTextureHandle();
	UTexture2D* Texture = Stamp->GetThumbnailTexture();
	if (!Texture) return FImGuiTextureHandle();

	if (CachedHandles.IsValidIndex(Index)) {
		StampHandle& Existing = CachedHandles[Index];
		if (Existing.Stamp.HasSameObject(Stamp.Get()) && Existing.Handle.IsValid())
			return Existing.Handle;
		// Slot's stamp changed (rescan, deletion, etc.) — release the stale handle before re-registering.
		if (Existing.Handle.IsValid() && FImGuiModule::IsAvailable())
			FImGuiModule::Get().ReleaseTexture(Existing.Handle);
		Existing.Handle = FImGuiTextureHandle();
	}

	if (CachedHandles.Num() <= Index)
		CachedHandles.SetNum(Index + 1);

	const FName HandleName = *FString::Printf(TEXT("CTStampBrowser_%s_%p"), *Stamp->GetName(), Texture);
	FImGuiTextureHandle Handle = FImGuiModule::Get().RegisterTexture(HandleName, Texture, false);

	CachedHandles[Index].Stamp = Stamp;
	CachedHandles[Index].Handle = Handle;
	return Handle;
}

void CTStampBrowserWidget::DrawImmediate(GS::EWidgetBackend backendType)
{
	if (backendType != GS::EWidgetBackend::ImGui)
		return;

	UCTStampBrowser* Browser = BrowserWeak.Get();
	if (!Browser) return;

	FStampManagerPtr StampManager = Browser->GetStampManager();
	if (!StampManager) return;

	const TArray<FImageStampPtr>& Stamps = StampManager->GetStamps();
	const int SelectedIndex = Browser->GetSelectedIndex();
	const ECTStampBrowserMode Mode = Browser->GetBrowserMode();
	const bool bShowDetailPane = Browser->GetShowDetailPane();
	const bool bShowCheckerboard = Browser->GetShowCheckerboards();

	ImGui::PushID("CTStampBrowser");

	// Shared layout — Vibe pane reuses detail-pane sizing so the generated-image
	// preview matches the regular detail preview.
	const float ButtonFrame = ImGui::GetFrameHeight() * 3.75f;
	const float CellGap = 8.0f;
	const int TargetCols = 4;
	const ImVec2 WinPad = ImGui::GetStyle().WindowPadding;
	const float ListInnerMargin = 6.0f;
	const float ListLeftInset = ListInnerMargin + ImGui::GetStyle().ItemSpacing.y;
	const float DetailLeftPad = ImGui::GetStyle().ScrollbarSize;
	const float ListWidth = TargetCols * ButtonFrame + (TargetCols - 1) * CellGap
		+ WinPad.x * 2.0f + ListLeftInset + DetailLeftPad;
	const float PreviewMaxSize = 400.0f;
	const float DetailPaneWidth = WinPad.x * 2.0f + DetailLeftPad + PreviewMaxSize + 2.0f;
	// Vibe mode adds a settings column to the right of the preview, so it uses a
	// strictly wider pane than Browse-mode's detail view.
	const float VibeSettingsColumnWidth = 336.0f;	// 240 * 1.4 — wide enough for Model + Resolution on one row
	const float VibePaneWidth = DetailPaneWidth + ImGui::GetStyle().ItemSpacing.x + VibeSettingsColumnWidth;
	const float PaneHeight = 620.0f + ImGui::GetFrameHeight() * 2.0f;

	DrawStampGrid(Browser, Stamps, SelectedIndex, DetailLeftPad, ListWidth, PaneHeight);

	if (Mode == ECTStampBrowserMode::Vibe) {
		ImGui::SameLine();
		// Fill whatever horizontal space remains after the stamp grid + SameLine
		// gap. Any width beyond the originally-computed layout flows into the
		// settings column (and the prompt/button row below it, since BottomRowWidth
		// is derived from SettingsColumnWidth). FMath::Max preserves the minimum
		// layout if the parent window is narrower than the original budget.
		const float AvailVibeW = ImGui::GetContentRegionAvail().x;
		const float ActualVibePaneW = FMath::Max(VibePaneWidth, AvailVibeW);
		const float ActualSettingsW = VibeSettingsColumnWidth + (ActualVibePaneW - VibePaneWidth);
		DrawVibePane(Browser, DetailLeftPad, PreviewMaxSize, ActualVibePaneW, ActualSettingsW, PaneHeight, bShowCheckerboard);
	}
	else if (bShowDetailPane) {
		ImGui::SameLine();
		DrawDetailPane(Stamps, SelectedIndex, DetailLeftPad, PreviewMaxSize, DetailPaneWidth, PaneHeight, bShowCheckerboard);
	}

	ImGui::PopID();
}


bool CTStampBrowserWidget::WantsHandleEscape() const
{
	UCTStampBrowser* Browser = BrowserWeak.Get();
	if (!Browser || !Browser->IsVisible())
		return false;

	// Yield to ImGui's own Escape handling while any item is active — e.g. the
	// prompt InputTextMultiline, the filename InputText, the seed/steps drag-int
	// widgets, or a hovered-down button. ImGui will deactivate the focused input
	// on the first Escape press; the next press dismisses the browser.
	// IsAnyItemActive() reads g.ActiveId, which carries over from the previous
	// frame's draw at the moment DrawCustomWidget calls us (before our own
	// DrawImmediate has run), so this correctly reflects "user is mid-edit".
	if (ImGui::IsAnyItemActive())
		return false;

	return true;
}


void CTStampBrowserWidget::HandleEscape()
{
	UCTStampBrowser* Browser = BrowserWeak.Get();
	if (!Browser)
		return;

	// Just dismiss. There's no cancel hook on StableDiffusionCppSubsystem::RequestTxt2Img
	// (or on the inline MLWeightsDownloader path the browser subscribes to), so any
	// in-flight vibe / weights fetch runs to completion in the background and silently
	// publishes its result to the hidden widget — same behaviour as closing via the
	// Cotangent menu. If we ever want hard cancel, add a CancelInFlightGeneration on
	// the SD subsystem (mirroring USam3CppSubsystem::CancelInFlightDownload) and wire
	// it here, gated on Browser->IsVibing() / Browser->IsDownloadingWeights().
	Browser->Hide();
}


void CTStampBrowserWidget::DrawStampGrid(UCTStampBrowser* Browser,
	const TArray<TSharedPtr<FImageStamp>>& Stamps, int SelectedIndex,
	float DetailLeftPad, float ListWidth, float PaneHeight)
{
	const int NumStamps = Stamps.Num();

	const float ButtonFrame = ImGui::GetFrameHeight() * 3.75f;
	const float CellGap = 8.0f;
	const float ListInnerMargin = 6.0f;
	const float ListLeftInset = ListInnerMargin + ImGui::GetStyle().ItemSpacing.y;

	const ImVec4 ListBgCol(0.13f, 0.13f, 0.13f, 1.0f);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ListBgCol);
	ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ListBgCol);
	ImGui::BeginChild("StampList", ImVec2(ListWidth, PaneHeight), ImGuiChildFlags_None,
		ImGuiWindowFlags_AlwaysVerticalScrollbar);
	ImGui::Dummy(ImVec2(0, ListInnerMargin));   // top inset
	ImGui::Indent(ListLeftInset);               // left inset (matched by Unindent below)
	{
		const ImVec2 FramePad = ImGui::GetStyle().FramePadding;
		const ImVec2 ImageInner(ButtonFrame - FramePad.x * 2.0f, ButtonFrame - FramePad.y * 2.0f);

		if (NumStamps == 0) {
			ImGui::TextDisabled("(no stamps found)");
		}
		else {
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(CellGap, CellGap));
			const float GridWidth = ImGui::GetContentRegionAvail().x;
			const int ColsPerRow = FMath::Max(1, (int)((GridWidth + CellGap) / (ButtonFrame + CellGap)));

			const ImVec4 SelectedTint(0.3f, 0.55f, 0.95f, 1.0f);

			for (int i = 0; i < NumStamps; ++i) {
				if (i > 0 && (i % ColsPerRow) != 0)
					ImGui::SameLine();

				ImGui::PushID(i);
				TSharedPtr<FImageStamp> Stamp = Stamps[i];
				FImGuiTextureHandle Handle = GetOrRegisterHandle(i, Stamp);
				const bool bSelected = (i == SelectedIndex);

				if (bSelected) {
					ImGui::PushStyleColor(ImGuiCol_Button, SelectedTint);
					ImGui::PushStyleColor(ImGuiCol_ButtonHovered, SelectedTint);
					ImGui::PushStyleColor(ImGuiCol_ButtonActive, SelectedTint);
				}

				bool bClicked = false;
				if (Handle.IsValid()) {
					bClicked = ImGui::ImageButton("##stamp", Handle.GetTextureId(), ImageInner);
				}
				else if (Stamp.IsValid()) {
					bClicked = ImGui::Button(TCHAR_TO_UTF8(*Stamp->GetName()), ImVec2(ButtonFrame, ButtonFrame));
				}

				if (bSelected)
					ImGui::PopStyleColor(3);

				if (bClicked)
					Browser->SetSelectedIndex(i);

				if (Stamp.IsValid() && ImGui::IsItemHovered()) {
					const FString Info = BuildStampInfo(*Stamp);
					ImGui::SetTooltip("%s", TCHAR_TO_UTF8(*Info));
				}
				ImGui::PopID();
			}

			ImGui::PopStyleVar();
		}

		// Click on the empty grid background deselects. Checked after all the
		// buttons render so IsAnyItemHovered correctly reflects them.
		if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			Browser->SetSelectedIndex(-1);
	}
	ImGui::Unindent(ListLeftInset);
	ImGui::EndChild();
	ImGui::PopStyleColor(2);
}

void CTStampBrowserWidget::DrawDetailPane(const TArray<TSharedPtr<FImageStamp>>& Stamps,
	int SelectedIndex, float DetailLeftPad, float PreviewMaxSize, float DetailPaneWidth, float PaneHeight,
	bool bShowCheckerboard)
{
	const int NumStamps = Stamps.Num();
	ImGui::BeginChild("StampDetail", ImVec2(DetailPaneWidth, PaneHeight), ImGuiChildFlags_None);
	{
		ImGui::Indent(DetailLeftPad);

		TSharedPtr<FImageStamp> Selected = (SelectedIndex >= 0 && SelectedIndex < NumStamps)
			? Stamps[SelectedIndex] : nullptr;

		const float DetailAvailX = ImGui::GetContentRegionAvail().x;
		const float PreviewSize = FMath::Min(DetailAvailX, PreviewMaxSize);

		const ImVec4 PreviewBorderCol(0.65f, 0.65f, 0.65f, 1.0f);

		if (Selected.IsValid()) {
			FImGuiTextureHandle PreviewHandle = GetOrRegisterHandle(SelectedIndex, Selected);
			if (PreviewHandle.IsValid()) {
				if (bShowCheckerboard)
					DrawCheckerboardBackground(ImGui::GetCursorScreenPos(), ImVec2(PreviewSize, PreviewSize));
				ImGui::Image(PreviewHandle.GetTextureId(), ImVec2(PreviewSize, PreviewSize),
					ImVec2(0, 0), ImVec2(1, 1), ImVec4(1, 1, 1, 1), PreviewBorderCol);
			}
			else
				ImGui::Dummy(ImVec2(PreviewSize, PreviewSize));

			ImGui::TextWrapped("%s", TCHAR_TO_UTF8(*Selected->GetName()));
			const TCHAR* ModeLabel = (Selected->GetMode() == EImageStampMode::AlphaMask) ? TEXT("AlphaMask") : TEXT("FullRGBA");
			ImGui::Text("Type: %s", TCHAR_TO_UTF8(ModeLabel));
			ImGui::Text("%dx%d", Selected->GetWidth(), Selected->GetHeight());
			if (Selected->GetMode() == EImageStampMode::AlphaMask)
				ImGui::Text("Alpha From: %s", TCHAR_TO_UTF8(ChannelLabel(Selected->GetAlphaSource())));
		}
		else {
			ImGui::Dummy(ImVec2(PreviewSize, PreviewSize));
			ImGui::TextDisabled("(no stamp selected)");
		}

		ImGui::Unindent(DetailLeftPad);
	}
	ImGui::EndChild();
}

void CTStampBrowserWidget::DrawVibePane(UCTStampBrowser* Browser,
	float DetailLeftPad, float PreviewMaxSize, float VibePaneWidth, float SettingsColumnWidth,
	float PaneHeight, bool bShowCheckerboard)
{
	const ImVec4 PaneBgCol(0.13f, 0.13f, 0.13f, 1.0f);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, PaneBgCol);
	ImGui::BeginChild("StampVibe", ImVec2(VibePaneWidth, PaneHeight), ImGuiChildFlags_None);
	{
		const float PreviewSize = PreviewMaxSize;
		const float ItemGap = ImGui::GetStyle().ItemSpacing.x;
		// Compute the settings-column width from the *actual* horizontal space
		// inside the child (already excludes the child's window padding). This
		// lets the column absorb any width beyond the caller-provided minimum —
		// e.g., when the parent ControlPanel is wider than the originally-
		// budgeted VibePaneWidth.
		const float ActualSettingsColW = FMath::Max(SettingsColumnWidth,
			ImGui::GetContentRegionAvail().x - PreviewSize - ItemGap);
		const float SettingsItemWidth = ActualSettingsColW;
		// Bottom row (prompt + buttons) spans the preview + gap + settings column so
		// the dialog reads as a coherent two-column block above and a full-width block below.
		const float BottomRowWidth = PreviewSize + ItemGap + ActualSettingsColW;
		const ImVec4 PreviewBorderCol(0.65f, 0.65f, 0.65f, 1.0f);

		// Refresh the ImGui texture handle when a new generation is available.
		const int CurrentKey = Browser->GetVibedRefreshKey();
		UTexture2D* CurrentTex = Browser->GetVibedTexture();
		if (CurrentTex && CurrentKey != VibePreviewKey) {
			ReleaseVibeHandle();
			const FName HandleName = *FString::Printf(TEXT("CTStampBrowser_Vibe_%d_%p"), CurrentKey, CurrentTex);
			VibePreviewHandle = FImGuiModule::Get().RegisterTexture(HandleName, CurrentTex, false);
			VibePreviewKey = CurrentKey;
		}
		else if (!CurrentTex && VibePreviewHandle.IsValid()) {
			ReleaseVibeHandle();
		}

		// === Preview image (left) ===
		// Always paint the checkerboard + border so the preview slot is visible even
		// before the first generation completes. ImGui::Image with a border color
		// renders its own outline for the populated path; the empty path emits a
		// matching AddRect so both states look identical aside from the texture.
		ImGui::BeginGroup();
		{
			const ImVec2 PreviewTopLeft = ImGui::GetCursorScreenPos();
			const ImVec2 PreviewBottomRight(PreviewTopLeft.x + PreviewSize, PreviewTopLeft.y + PreviewSize);

			if (bShowCheckerboard)
				DrawCheckerboardBackground(PreviewTopLeft, ImVec2(PreviewSize, PreviewSize));

			if (VibePreviewHandle.IsValid() && Browser->HasVibedImage()) {
				ImGui::Image(VibePreviewHandle.GetTextureId(), ImVec2(PreviewSize, PreviewSize),
					ImVec2(0, 0), ImVec2(1, 1), ImVec4(1, 1, 1, 1), PreviewBorderCol);
			}
			else {
				ImGui::GetWindowDrawList()->AddRect(PreviewTopLeft, PreviewBottomRight,
					ImGui::ColorConvertFloat4ToU32(PreviewBorderCol));
				ImGui::Dummy(ImVec2(PreviewSize, PreviewSize));
			}
		}
		ImGui::EndGroup();
		ImGui::SameLine();

		// === Settings column (right of preview) ===
		ImGui::BeginGroup();
		{
			// Capabilities for the *current* model — drives ranges on Size/Steps/Cfg.
			// Querying every frame is fine: GetModelCapabilities is a switch over a few
			// branches with no allocations beyond a small TArray<int32>.
			const FSDModelCapabilities Caps = UStableDiffusionCppSubsystem::GetModelCapabilities(
				Browser->GetSelectedModel());

			// --- Model + Resolution (same row) ---
			// Order must match the ESDModel enum declaration so the combo index can be
			// cast directly back to ESDModel.
			static const char* kModelNames[] = {
				"SDXL-Turbo",
				"SD-Turbo",
				"Z-Image-Turbo",
				"FLUX.1-schnell",
				"FLUX.2-klein-4B",
				"FLUX.1-Kontext-dev (NC)",
			};
			// 60/40 split between Model and Resolution. SameLine() inserts ItemSpacing.x
			// between them, so subtract one gap before splitting.
			const float ModelSizeGap = ImGui::GetStyle().ItemSpacing.x;
			const float ModelComboW = (SettingsItemWidth - ModelSizeGap) * 0.6f;
			const float SizeComboW = (SettingsItemWidth - ModelSizeGap) - ModelComboW;

			ImGui::SetNextItemWidth(ModelComboW);
			int CurrentModelIdx = (int)Browser->GetSelectedModel();
			if (ImGui::Combo("##VibeModel", &CurrentModelIdx, kModelNames, IM_ARRAYSIZE(kModelNames)))
				Browser->SetSelectedModel((ESDModel)CurrentModelIdx);
			ImGui::SetItemTooltip("Diffusion model used to generate the image. "
				"Different models trade off speed, quality, and VRAM usage.");

			ImGui::SameLine();
			ImGui::SetNextItemWidth(SizeComboW);
			{
				const int32 CurrentSize = Browser->GetVibeSize();
				const FString CurrentSizeStr = FString::Printf(TEXT("%d x %d"), CurrentSize, CurrentSize);
				const FTCHARToUTF8 CurrentSizeUtf8(*CurrentSizeStr);
				// Capture hover state immediately after BeginCombo — once we render
				// Selectables inside the popup, IsItemHovered would target those instead
				// of the combo button.
				const bool bSizeOpen = ImGui::BeginCombo("##VibeSize", CurrentSizeUtf8.Get());
				ImGui::SetItemTooltip("Output image size in pixels (square). "
					"Available sizes depend on the selected model.");
				if (bSizeOpen) {
					for (int32 Size : Caps.SupportedSizes) {
						const FString SizeStr = FString::Printf(TEXT("%d x %d"), Size, Size);
						const FTCHARToUTF8 SizeUtf8(*SizeStr);
						const bool bSelected = (Size == CurrentSize);
						if (ImGui::Selectable(SizeUtf8.Get(), bSelected))
							Browser->SetVibeSize(Size);
						if (bSelected) ImGui::SetItemDefaultFocus();
					}
					ImGui::EndCombo();
				}
			}

			// --- Scale + Steps (same row) ---
			// 55/45 split of the settings column; each side holds a label + slider.
			// One ItemSpacing gap sits between the two halves (added by SameLine
			// between the Scale slider and the Steps label).
			ImGui::Spacing();
			{
				const float RowGap = ImGui::GetStyle().ItemSpacing.x;
				const float ScaleW = (SettingsItemWidth - RowGap) * 0.55f;
				const float StepsW = (SettingsItemWidth - RowGap) - ScaleW;

				const char* CfgLabel = "Scale:";
				const float CfgLabelW = ImGui::CalcTextSize(CfgLabel).x + ImGui::GetStyle().ItemSpacing.x;
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(CfgLabel);
				ImGui::SameLine();
				ImGui::SetNextItemWidth(FMath::Max(40.0f, ScaleW - CfgLabelW));
				float Cfg = Browser->GetVibeCfgScale();
				if (ImGui::SliderFloat("##VibeCfg", &Cfg, Caps.MinCfgScale, Caps.MaxCfgScale, "%.2f"))
					Browser->SetVibeCfgScale(FMath::Clamp(Cfg, Caps.MinCfgScale, Caps.MaxCfgScale));
				ImGui::SetItemTooltip("Classifier-free guidance scale: how strictly to follow the prompt.\n"
					"Lower = more creative, higher = more literal. Turbo models prefer 1.0.");

				ImGui::SameLine();

				const char* StepsLabel = "Steps:";
				const float StepsLabelW = ImGui::CalcTextSize(StepsLabel).x + ImGui::GetStyle().ItemSpacing.x;
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(StepsLabel);
				ImGui::SameLine();
				ImGui::SetNextItemWidth(FMath::Max(40.0f, StepsW - StepsLabelW));
				int Steps = Browser->GetVibeSteps();
				if (ImGui::SliderInt("##VibeSteps", &Steps, Caps.MinSteps, Caps.MaxSteps))
					Browser->SetVibeSteps(FMath::Clamp(Steps, Caps.MinSteps, Caps.MaxSteps));
				ImGui::SetItemTooltip("Sampling iterations. Fewer = faster, more = higher fidelity. "
					"Range depends on the selected model.");
			}

			// --- Seed ---
			// step=0/step_fast=0 hides the +/- buttons; the rand() button on the
			// right rolls a fresh non-zero seed (0 still means "random" at request time).
			ImGui::Spacing();
			{
				const char* Label = "Seed:";
				const float LabelW = ImGui::CalcTextSize(Label).x + ImGui::GetStyle().ItemSpacing.x;
				const float RandBtnW = ImGui::CalcTextSize("rand()").x + ImGui::GetStyle().FramePadding.x * 2.0f;
				const float SeedInputW = FMath::Max(40.0f,
					SettingsItemWidth - LabelW - RandBtnW - ImGui::GetStyle().ItemSpacing.x);

				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(Label);
				ImGui::SameLine();
				ImGui::SetNextItemWidth(SeedInputW);
				int Seed = Browser->GetVibeSeed();
				if (ImGui::InputInt("##VibeSeed", &Seed, 0, 0)) {
					if (Seed < 0) Seed = 0;
					Browser->SetVibeSeed(Seed);
				}
				ImGui::SetItemTooltip("Random seed for deterministic generation.\n"
					"0 = pick a fresh random seed each time.");
				ImGui::SameLine();
				if (ImGui::Button("rand()", ImVec2(RandBtnW, 0.0f))) {
					Browser->SetVibeSeed(FMath::RandRange(1, INT32_MAX));
				}
				ImGui::SetItemTooltip("Roll a fresh random seed.");
			}

			// --- Output Type + Background Removal (same row) ---
			// Output combo sits unlabeled on the left; Background label + combo fill
			// the rest of the row. Combo orders match their enums (ECTStampOutputType
			// and ECTBackgroundRemovalMode) so the index casts back directly.
			ImGui::Spacing();
			{
				const float OutputComboW = 120.0f;	// fits "Alpha" + dropdown arrow comfortably
				const float RowGap = ImGui::GetStyle().ItemSpacing.x;

				ImGui::SetNextItemWidth(OutputComboW);
				static const char* kOutputTypeNames[] = { "RGB", "Alpha" };
				int CurrentOutIdx = (int)Browser->GetStampOutputType();
				if (ImGui::Combo("##VibeOutputType", &CurrentOutIdx, kOutputTypeNames, IM_ARRAYSIZE(kOutputTypeNames)))
					Browser->SetStampOutputType((ECTStampOutputType)CurrentOutIdx);
				ImGui::SetItemTooltip("How Create writes the stamp's .json:\n"
					"  RGB   - stamp painted as-is (FullRGBA).\n"
					"  Alpha - alpha channel modulates the active stroke color (AlphaMask).");

				ImGui::SameLine();

				const char* Label = "Matte:";
				const float LabelW = ImGui::CalcTextSize(Label).x + ImGui::GetStyle().ItemSpacing.x;
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(Label);
				ImGui::SameLine();
				ImGui::SetNextItemWidth(FMath::Max(40.0f, SettingsItemWidth - OutputComboW - RowGap - LabelW));
				static const char* kBgRemovalNames[] = { "None", "RemBG", "Value" };
				int CurrentBgIdx = (int)Browser->GetBackgroundRemovalMode();
				if (ImGui::Combo("##VibeBgRemoval", &CurrentBgIdx, kBgRemovalNames, IM_ARRAYSIZE(kBgRemovalNames)))
					Browser->SetBackgroundRemovalMode((ECTBackgroundRemovalMode)CurrentBgIdx);
				ImGui::SetItemTooltip("Post-process applied to the generated image:\n"
					"  None  - keep raw SD output (alpha = 255 everywhere).\n"
					"  RemBG - ONNX RMBG-1.4 content-aware background removal.\n"
					"  Value - alpha = max(R,G,B); brightness keys out dark backgrounds.");
			}

			// --- Filename ---
			// Auto-populated from VibedFilename as soon as the LLM result lands —
			// the per-frame check below copies it in once the buffer is empty and
			// the user hasn't typed anything. User edits stick (bUserEditedFilename)
			// and are preserved across repeat Creates until ExitVibeMode resets the field.
			if (!bUserEditedFilename && FilenameBuffer[0] == 0) {
				const FString& AutoName = Browser->GetVibedFilename();
				if (!AutoName.IsEmpty()) {
					const FTCHARToUTF8 Utf8(*AutoName);
					FCStringAnsi::Strncpy(FilenameBuffer, Utf8.Get(), FilenameBufferSize);
				}
			}
			ImGui::Spacing();
			{
				const char* Label = "Filename:";
				const float LabelW = ImGui::CalcTextSize(Label).x + ImGui::GetStyle().ItemSpacing.x;
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(Label);
				ImGui::SameLine();
				ImGui::SetNextItemWidth(FMath::Max(40.0f, SettingsItemWidth - LabelW));
				if (ImGui::InputText("##VibeFilename", FilenameBuffer, FilenameBufferSize))
					bUserEditedFilename = true;
				ImGui::SetItemTooltip("Filename for the saved stamp (no extension). "
					"Auto-suggested by the LLM from your prompt; edits are preserved across "
					"repeat Creates until you exit Vibe mode.");
			}
		}
		ImGui::EndGroup();

		ImGui::Spacing();

		// === Bottom row: prompt, download progress, action buttons (full width) ===
		const float PromptHeight = ImGui::GetTextLineHeight() * 4.5f;
		// Wrap target sits inside the input frame: full width minus the vertical
		// scrollbar (drawn when the prompt overflows the visible area) and a small
		// fudge for frame padding. Leaving a couple pixels of slack avoids a jittery
		// "wrap right at the edge" feedback loop while typing.
		const float PromptWrapWidth = BottomRowWidth
			- ImGui::GetStyle().ScrollbarSize
			- ImGui::GetStyle().FramePadding.x * 2.0f
			- 2.0f;
		ImGuiInputTextFlags PromptFlags = ImGuiInputTextFlags_None;
		if (kVibePromptWordWrap)
			PromptFlags |= ImGuiInputTextFlags_CallbackEdit;
		ImGui::InputTextMultiline("##VibePrompt", PromptBuffer, PromptBufferSize,
			ImVec2(BottomRowWidth, PromptHeight), PromptFlags,
			kVibePromptWordWrap ? &VibePromptWrapCallback : nullptr,
			(void*)&PromptWrapWidth);

		ImGui::Spacing();

		const float ButtonGap = ImGui::GetStyle().ItemSpacing.x;
		const float ButtonW = (BottomRowWidth - 2.0f * ButtonGap) / 3.0f;
		const ImVec2 ButtonSize(ButtonW, 0.0f);

		const bool bIsVibing = Browser->IsVibing();
		if (bIsVibing) {
			// Orange "Generating..." button — visually indicates a request is in flight.
			// The trailing dots cycle every 0.5s (1, 2, 3) as a heartbeat. The button
			// itself is non-interactive (RequestVibe no-ops while a generation is
			// queued/running), but we wrap it in BeginDisabled so the hover/active
			// states render the same orange instead of the default tints.
			const ImVec4 OrangeIdle(0.95f, 0.55f, 0.05f, 1.0f);
			ImGui::PushStyleColor(ImGuiCol_Button, OrangeIdle);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, OrangeIdle);
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, OrangeIdle);
			ImGui::BeginDisabled();
			// Pad with trailing spaces so all three labels are the same character
			// count — keeps the text from shifting frame-to-frame when the button
			// auto-centers it.
			static const char* const kGeneratingLabels[3] = { "Generating.  ", "Generating.. ", "Generating..." };
			const int Phase = ((int)(ImGui::GetTime() / 0.5)) % 3;
			ImGui::Button(kGeneratingLabels[Phase], ButtonSize);
			ImGui::EndDisabled();
			ImGui::PopStyleColor(3);
		}
		else {
			if (ImGui::Button("Generate", ButtonSize)) {
				// Drop a stale auto-populated filename so the next Create can pull
				// the new LLM-generated name. User-typed names stick around until
				// the panel is closed.
				if (!bUserEditedFilename)
					FilenameBuffer[0] = 0;
				const FString Prompt = UTF8_TO_TCHAR(PromptBuffer);
				Browser->RequestVibe(Prompt);
			}
			ImGui::SetItemTooltip("Generate a new image from the prompt above.");
		}
		ImGui::SameLine();

		const bool bHasImage = Browser->HasVibedImage();
		const bool bCreateEnabled = bHasImage && !bIsVibing;
		if (!bCreateEnabled) ImGui::BeginDisabled();
		if (ImGui::Button("Create", ButtonSize)) {
			// Buffer is auto-populated above as soon as the LLM result lands, so
			// by the time Create is clickable the field already reflects the
			// intended name (user-edited or LLM-generated). CreateStampFromVibe
			// falls back internally if the buffer happens to still be empty.
			const FString TypedName = UTF8_TO_TCHAR(FilenameBuffer);
			Browser->CreateStampFromVibe(TypedName);
		}
		ImGui::SetItemTooltip("Save the current image as a new stamp in the project Stamps folder.");
		if (!bCreateEnabled) ImGui::EndDisabled();
		ImGui::SameLine();

		if (ImGui::Button("Done", ButtonSize)) {
			// Exiting the Vibe panel clears the filename field — both the buffer
			// and the user-edit flag — so the next vibe session starts fresh.
			FilenameBuffer[0] = 0;
			bUserEditedFilename = false;
			Browser->ExitVibeMode();
		}
		ImGui::SetItemTooltip("Exit Vibe mode and return to the stamp browser.");

		// Weights-download progress row: only visible while a download is active.
		// Sits below the action buttons so the bar can grow without shifting them.
		if (Browser->IsDownloadingWeights()) {
			ImGui::Spacing();
			const FString StatusText = Browser->GetDownloadStatusText();
			ImGui::TextUnformatted(TCHAR_TO_UTF8(*StatusText));
			ImGui::ProgressBar(Browser->GetDownloadProgressFraction(), ImVec2(BottomRowWidth, 0.0f));
		}
	}
	ImGui::EndChild();
	ImGui::PopStyleColor();
}
