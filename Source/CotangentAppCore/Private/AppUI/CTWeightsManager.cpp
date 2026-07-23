// Copyright Gradientspace Corp. All Rights Reserved.
#include "AppUI/CTWeightsManager.h"
#include "WidgetModel/GSUIControlPanel.h"

#include "ImGuiModule.h"
#include "imgui.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/Paths.h"

#include "MLWeightsDownloaderSubsystem.h"


namespace
{
	// Catalog-derived lookup tables. The authoritative catalogs live as private
	// `namespace { ... }` data inside each subsystem's .cpp — duplicating the
	// filenames here is the price of keeping the Weights Manager a pure
	// game-module-side feature (no subsystem API surface added just for the UI).
	// If a new model is added to a subsystem catalog, mirror the filename here so
	// the Weights Manager classifies it correctly; missing entries still appear
	// in the list, just under the "Unknown" type.

	// sam3.cpp models (Sam3CppSubsystem.cpp::GetWeightsFile). All .ggml.
	static const TCHAR* kSegmentationFiles[] = {
		TEXT("sam2.1_hiera_tiny_f16.ggml"),
		TEXT("sam3-visual-f16.ggml"),
		TEXT("sam3-f16.ggml"),
		TEXT("edgetam_f16.ggml"),
	};

	// Language-model .gguf files. Includes both the standalone Llama catalog
	// (LlamaCppSubsystem.cpp::GetCatalog) and the LLM-role entries inside SD
	// model bundles (Z-Image-Turbo and FLUX.2-klein-4B both ship a Qwen3-4B
	// variant as their text encoder).
	static const TCHAR* kLLMFiles[] = {
		TEXT("Qwen3-4B-Instruct-2507-Q4_K_M.gguf"),	// Llama + Z-Image text encoder
		TEXT("Qwen3-4B-Q4_K_M.gguf"),				// FLUX.2-klein-4B text encoder
	};

	// stable-diffusion.cpp model bundles (StableDiffusionCppSubsystem.cpp::GetSDCatalog),
	// excluding the LLM text encoders already accounted for above.
	static const TCHAR* kImageGenFiles[] = {
		// SDXL-Turbo / SD-Turbo
		TEXT("sd_xl_turbo_1.0_fp16.safetensors"),
		TEXT("sd_turbo.safetensors"),
		// FLUX.2-klein-4B (DiT + VAE)
		TEXT("flux-2-klein-4b-Q4_0.gguf"),
		TEXT("flux2_small_decoder.safetensors"),
		// FLUX.1-schnell (DiT + VAE + CLIP-L + T5-XXL)
		TEXT("flux1-schnell-q4_k.gguf"),
		TEXT("flux_ae.safetensors"),
		TEXT("clip_l.safetensors"),
		TEXT("t5xxl_fp16.safetensors"),
		// FLUX.1-Kontext-dev (DiT; reuses schnell's VAE + CLIP-L + T5-XXL above).
		// Quant is VRAM-dependent: Q3_K_M on <=8 GB cards, Q4_K_M above.
		TEXT("flux1-kontext-dev-Q3_K_M.gguf"),
		TEXT("flux1-kontext-dev-Q4_K_M.gguf"),
		// Z-Image-Turbo (DiT + VAE)
		TEXT("z_image_turbo-Q4_K.gguf"),
		TEXT("z_image_ae.safetensors"),
	};

	// ONNXProcessingCppSubsystem.cpp — currently just the RMBG-1.4 background-removal model.
	static const TCHAR* kImageProcessingFiles[] = {
		TEXT("rmbg_1_4_model.onnx"),
	};

	static bool ContainsIgnoreCase(const TCHAR* const* Arr, int32 Count, const FString& Filename)
	{
		for (int32 i = 0; i < Count; ++i) {
			if (Filename.Equals(Arr[i], ESearchCase::IgnoreCase))
				return true;
		}
		return false;
	}

	// Pretty-print a byte count using the largest unit that still gives a
	// non-trivial number. Bytes < 1 KB show as "N B"; everything else uses
	// 1024-based K/M/G with one decimal place.
	static FString FormatByteSize(int64 Bytes)
	{
		if (Bytes < 0) return TEXT("?");
		if (Bytes < 1024)
			return FString::Printf(TEXT("%lld B"), Bytes);
		const double KB = double(Bytes) / 1024.0;
		if (KB < 1024.0)
			return FString::Printf(TEXT("%.1f KB"), KB);
		const double MB = KB / 1024.0;
		if (MB < 1024.0)
			return FString::Printf(TEXT("%.1f MB"), MB);
		const double GB = MB / 1024.0;
		return FString::Printf(TEXT("%.2f GB"), GB);
	}
}


UCTWeightsManager::UCTWeightsManager() = default;


void UCTWeightsManager::Initialize()
{
	ControlPanel = std::make_shared<GS::ControlPanel>("Weights Manager");
	// No collapse — dialog is fixed-centered and the title bar's collapse arrow
	// would just be a way to half-dismiss it. Close button stays so users can
	// shut the dialog without using the menu (Done button below does the same).
	ControlPanel->SetAllowCollapse(false);
	ControlPanel->SetShowCloseButton(true);
	// Suppress the title-bar menu entirely — every action (Delete Selected,
	// Refresh) is exposed as a button in the inner widget, so a menu would
	// just duplicate them.
	ControlPanel->SetEnableTitleBarMenu(false);
	// Behave modally: dim + block the rest of the UI while the dialog is up (the renderer
	// draws the scrim). Pairs with the Escape-to-cancel handling in the inner widget.
	ControlPanel->SetIsModal(true);

	InnerWidget = std::make_shared<CTWeightsManagerWidget>(TWeakObjectPtr<UCTWeightsManager>(this));
	ControlPanel->AddWidget(InnerWidget);
}


std::shared_ptr<GS::Widget> UCTWeightsManager::GetWidget() const
{
	return ControlPanel;
}


void UCTWeightsManager::Show()
{
	RescanWeights();
	if (ControlPanel)
		ControlPanel->SetIsVisible(true);
}


void UCTWeightsManager::Hide()
{
	if (ControlPanel)
		ControlPanel->SetIsVisible(false);
}


bool UCTWeightsManager::IsVisible() const
{
	return ControlPanel && ControlPanel->GetIsVisible();
}


void UCTWeightsManager::SetSelectedIndex(int Index)
{
	const int Count = Entries.Num();
	SelectedIndex = (Index >= 0 && Index < Count) ? Index : -1;
}


void UCTWeightsManager::RescanWeights()
{
	Entries.Reset();
	TotalSizeBytes = 0;

	const FString WeightsDir = UMLWeightsDownloaderSubsystem::GetWeightsDir();
	IFileManager& FileMgr = IFileManager::Get();
	if (!FileMgr.DirectoryExists(*WeightsDir)) {
		SelectedIndex = -1;
		return;
	}

	// Wildcard scan of just the top-level Weights/ dir — flat layout by design
	// (every subsystem flattens its filenames into this directory).
	TArray<FString> Found;
	FileMgr.FindFiles(Found, *FPaths::Combine(WeightsDir, TEXT("*")), /*Files=*/true, /*Dirs=*/false);

	Entries.Reserve(Found.Num());
	for (const FString& Name : Found) {
		// Skip in-progress download temp files (MLWeightsDownloader streams into
		// "<filename>.part" and renames to the final name only on completion) — these
		// aren't finished weights and shouldn't be listed, sized, or deletable here.
		if (Name.EndsWith(TEXT(".part"), ESearchCase::IgnoreCase))
			continue;
		FCTWeightsEntry Entry;
		Entry.Filename = Name;
		Entry.AbsolutePath = UMLWeightsDownloaderSubsystem::GetFilesystemPathForFilename(Name);
		Entry.SizeBytes = FileMgr.FileSize(*Entry.AbsolutePath);
		Entry.Type = ClassifyFilename(Name);
		if (Entry.SizeBytes > 0)
			TotalSizeBytes += Entry.SizeBytes;
		Entries.Add(MoveTemp(Entry));
	}

	// Sort: type group first (so Image Generation, LLM, Segmentation cluster
	// together), then filename within group. Stable so re-scans don't shuffle
	// identical entries.
	Entries.StableSort([](const FCTWeightsEntry& A, const FCTWeightsEntry& B) {
		if (A.Type != B.Type) return (uint8)A.Type < (uint8)B.Type;
		return A.Filename.Compare(B.Filename, ESearchCase::IgnoreCase) < 0;
	});

	if (SelectedIndex >= Entries.Num())
		SelectedIndex = (Entries.Num() > 0) ? Entries.Num() - 1 : -1;
}


void UCTWeightsManager::DeleteSelected()
{
	if (SelectedIndex < 0 || SelectedIndex >= Entries.Num())
		return;

	const FCTWeightsEntry& Entry = Entries[SelectedIndex];
	if (Entry.AbsolutePath.IsEmpty())
		return;

	IFileManager& FileMgr = IFileManager::Get();
	if (FileMgr.FileExists(*Entry.AbsolutePath))
		FileMgr.Delete(*Entry.AbsolutePath, /*RequireExists=*/false, /*EvenReadOnly=*/true);

	RescanWeights();
}


ECTWeightsType UCTWeightsManager::ClassifyFilename(const FString& Filename)
{
	// Order matters: LLM is checked before SD so the Qwen3 .gguf files (which appear
	// in the SD catalog as text-encoder entries) get classified as LLM rather than
	// Image Generation.
	if (ContainsIgnoreCase(kLLMFiles, UE_ARRAY_COUNT(kLLMFiles), Filename))
		return ECTWeightsType::LanguageModel;
	if (ContainsIgnoreCase(kImageGenFiles, UE_ARRAY_COUNT(kImageGenFiles), Filename))
		return ECTWeightsType::ImageGeneration;
	if (ContainsIgnoreCase(kSegmentationFiles, UE_ARRAY_COUNT(kSegmentationFiles), Filename))
		return ECTWeightsType::Segmentation;
	if (ContainsIgnoreCase(kImageProcessingFiles, UE_ARRAY_COUNT(kImageProcessingFiles), Filename))
		return ECTWeightsType::ImageProcessing;

	// Best-effort extension sniff for unknown filenames so future catalog additions
	// at least show up with a roughly correct type label until kImageGenFiles et al.
	// are updated to include them.
	const FString Ext = FPaths::GetExtension(Filename).ToLower();
	if (Ext == TEXT("ggml")) return ECTWeightsType::Segmentation;
	if (Ext == TEXT("onnx")) return ECTWeightsType::ImageProcessing;
	if (Ext == TEXT("safetensors")) return ECTWeightsType::ImageGeneration;
	if (Ext == TEXT("gguf")) return ECTWeightsType::ImageGeneration;	// could be LLM, but SD is the more common consumer
	return ECTWeightsType::Unknown;
}


const TCHAR* UCTWeightsManager::GetTypeLabel(ECTWeightsType Type)
{
	switch (Type) {
		case ECTWeightsType::ImageGeneration:  return TEXT("Image Generation");
		case ECTWeightsType::LanguageModel:    return TEXT("Language Model");
		case ECTWeightsType::Segmentation:     return TEXT("Segmentation");
		case ECTWeightsType::ImageProcessing:  return TEXT("Image Processing");
		case ECTWeightsType::Unknown:
		default:                               return TEXT("Unknown");
	}
}


// === Inner widget ===

CTWeightsManagerWidget::CTWeightsManagerWidget(TWeakObjectPtr<UCTWeightsManager> Manager)
	: GS::CustomWidget(CustomWidgetType)
	, ManagerWeak(Manager)
{
}


void CTWeightsManagerWidget::DrawImmediate(GS::EWidgetBackend backendType)
{
	if (backendType != GS::EWidgetBackend::ImGui)
		return;

	UCTWeightsManager* Manager = ManagerWeak.Get();
	if (!Manager) return;

	ImGui::PushID("CTWeightsManager");

	const TArray<FCTWeightsEntry>& Entries = Manager->GetEntries();
	const int SelectedIndex = Manager->GetSelectedIndex();

	// Table fills the dialog's content region horizontally. The dialog's width is
	// pinned by SizeRangeX in the top-level placement config (see CotangentAppSubsystem),
	// so GetContentRegionAvail returns a stable value here — no auto-resize feedback.
	const float ContentWidth = ImGui::GetContentRegionAvail().x;
	// Height for the scrollable list region: enough rows to be useful without
	// the dialog dominating the viewport. Buttons + summary sit below.
	const float TableHeight = 380.0f;

	if (Entries.Num() == 0) {
		ImGui::Dummy(ImVec2(ContentWidth, 8.0f));
		ImGui::TextDisabled("(no weights files on disk)");
		ImGui::TextDisabled("ML weights are downloaded on demand the first time you use a tool that needs them.");
	}
	else {
		// === Weights table ===
		const ImGuiTableFlags TableFlags =
			ImGuiTableFlags_RowBg |
			ImGuiTableFlags_BordersInnerH |
			ImGuiTableFlags_ScrollY |
			ImGuiTableFlags_SizingStretchProp;

		// ImVec2(0, h) → stretch to available content width. Combined with the pinned
		// dialog width above, the table reliably fills horizontally on every frame.
		if (ImGui::BeginTable("##WeightsTable", 3, TableFlags, ImVec2(0.0f, TableHeight))) {
			ImGui::TableSetupScrollFreeze(0, 1);
			// Column proportions: File takes half, Type gets bumped to 30% (was 25%)
			// so labels like "Image Generation" don't get truncated; Size keeps 20%.
			ImGui::TableSetupColumn("File",  ImGuiTableColumnFlags_WidthStretch, 0.50f);
			ImGui::TableSetupColumn("Type",  ImGuiTableColumnFlags_WidthStretch, 0.30f);
			ImGui::TableSetupColumn("Size",  ImGuiTableColumnFlags_WidthStretch, 0.20f);
			ImGui::TableHeadersRow();

			for (int i = 0; i < Entries.Num(); ++i) {
				const FCTWeightsEntry& Entry = Entries[i];
				ImGui::TableNextRow();

				ImGui::TableSetColumnIndex(0);
				ImGui::PushID(i);
				const bool bSelected = (i == SelectedIndex);
				// Selectable spans the row so clicking anywhere in any column selects.
				if (ImGui::Selectable(TCHAR_TO_UTF8(*Entry.Filename), bSelected,
					ImGuiSelectableFlags_SpanAllColumns))
				{
					Manager->SetSelectedIndex(i);
				}
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("%s", TCHAR_TO_UTF8(*Entry.AbsolutePath));
				ImGui::PopID();

				ImGui::TableSetColumnIndex(1);
				ImGui::TextUnformatted(TCHAR_TO_UTF8(UCTWeightsManager::GetTypeLabel(Entry.Type)));

				ImGui::TableSetColumnIndex(2);
				const FString SizeStr = FormatByteSize(Entry.SizeBytes);
				ImGui::TextUnformatted(TCHAR_TO_UTF8(*SizeStr));
			}
			ImGui::EndTable();
		}
	}

	// === Summary row ===
	ImGui::Spacing();
	{
		const FString Summary = FString::Printf(TEXT("%d file%s    %s total"),
			Entries.Num(),
			Entries.Num() == 1 ? TEXT("") : TEXT("s"),
			*FormatByteSize(Manager->GetTotalSizeBytes()));
		ImGui::TextUnformatted(TCHAR_TO_UTF8(*Summary));
	}

	ImGui::Spacing();

	// === Action buttons ===
	// Layout: [ Delete Selected ] [ Refresh ]  ............ [ Done ]
	// Delete is colored red and disabled when nothing is selected, mirroring the
	// stamp browser's destructive-action treatment. Widths are intentionally
	// fixed-pixel rather than derived from GetContentRegionAvail — the latter
	// would create a feedback loop with the window's auto-fit on first frame.
	const float ButtonH = 0.0f;	// 0 = ImGui's default frame height
	const float DeleteW = 170.0f;	// bumped from 140 so "Delete Selected" isn't clipped
	const float RefreshW = 96.0f;
	const float DoneW = 96.0f;

	const bool bHasSelection = (SelectedIndex >= 0 && SelectedIndex < Entries.Num());

	const ImVec4 RedIdle    (0.70f, 0.20f, 0.20f, 1.0f);
	const ImVec4 RedHovered (0.85f, 0.30f, 0.30f, 1.0f);
	const ImVec4 RedActive  (0.55f, 0.15f, 0.15f, 1.0f);
	ImGui::PushStyleColor(ImGuiCol_Button,        RedIdle);
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, RedHovered);
	ImGui::PushStyleColor(ImGuiCol_ButtonActive,  RedActive);
	if (!bHasSelection) ImGui::BeginDisabled();
	if (ImGui::Button("Delete Selected", ImVec2(DeleteW, ButtonH))) {
		Manager->DeleteSelected();
	}
	ImGui::SetItemTooltip("Permanently delete the selected weights file from disk. "
		"It will be re-downloaded on demand the next time a tool needs it.");
	if (!bHasSelection) ImGui::EndDisabled();
	ImGui::PopStyleColor(3);

	ImGui::SameLine();
	if (ImGui::Button("Refresh", ImVec2(RefreshW, ButtonH)))
		Manager->RescanWeights();
	ImGui::SetItemTooltip("Re-scan the weights directory.");

	// Right-align Done. SameLine() first returns the cursor to the Refresh row;
	// then we shift it to the right edge of the available content region. This is
	// stable now that the dialog width is pinned by SizeRangeX above — the
	// auto-resize feedback loop the earlier draft had goes away.
	ImGui::SameLine();
	{
		const float AvailX = ImGui::GetContentRegionAvail().x;
		if (AvailX > DoneW)
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (AvailX - DoneW));
	}
	if (ImGui::Button("Done", ImVec2(DoneW, ButtonH)))
		Manager->Hide();
	ImGui::SetItemTooltip("Close the Weights Manager.");

	ImGui::PopID();
}


bool CTWeightsManagerWidget::WantsHandleEscape() const
{
	UCTWeightsManager* Manager = ManagerWeak.Get();
	if (!Manager || !Manager->IsVisible())
		return false;
	// Yield to ImGui's own Escape handling if any widget is active (e.g. a
	// hovered-down button) — same pattern as CTStampBrowser.
	if (ImGui::IsAnyItemActive())
		return false;
	return true;
}


void CTWeightsManagerWidget::HandleEscape()
{
	if (UCTWeightsManager* Manager = ManagerWeak.Get())
		Manager->Hide();
}
