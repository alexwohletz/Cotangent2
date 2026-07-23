// Copyright Gradientspace Corp. All Rights Reserved.
#include "AppUI/CTWeightsDownloadDialog.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "GSToolsSystem.h"

#include "ImGuiModule.h"
#include "imgui.h"

#include "MLWeightsDownloaderSubsystem.h"  // FMLWeightsDownloadEvent / EMLDownloadStatus
#include "Sam3CppSubsystem.h"
#include "StableDiffusionCppSubsystem.h"


UCTWeightsDownloadDialog::UCTWeightsDownloadDialog() = default;


void UCTWeightsDownloadDialog::Initialize()
{
	if (bInitialized)
		return;
	bInitialized = true;

	ControlPanel = std::make_shared<GS::ControlPanel>("Downloading Weights");
	// No close / collapse / advanced toggle — the only way out is finishing the
	// download or clicking Cancel. Title bar menu is suppressed too.
	ControlPanel->SetShowCloseButton(false);
	ControlPanel->SetEnableAdvancedToggle(false);
	ControlPanel->SetEnableTitleBarMenu(false);

	InnerWidget = std::make_shared<CTWeightsDownloadDialogWidget>(TWeakObjectPtr<UCTWeightsDownloadDialog>(this));
	ControlPanel->AddWidget(InnerWidget);

	// Start hidden. The owning ToolUI subscribes OnDownloadEvent to its inference
	// subsystem's delegate; the first Started/Progress that arrives flips us on.
	ControlPanel->SetIsVisible(false);
}


void UCTWeightsDownloadDialog::BeginDestroy()
{
	Super::BeginDestroy();
}


std::shared_ptr<GS::Widget> UCTWeightsDownloadDialog::GetWidget() const
{
	return ControlPanel;
}


UCTWeightsDownloadDialog* UCTWeightsDownloadDialog::CreateSam3SubsystemDialog(UObject* Parent)
{
	USam3CppSubsystem* SAM = USam3CppSubsystem::Get();
	if (!SAM) return nullptr;

	UCTWeightsDownloadDialog* Dialog = NewObject<UCTWeightsDownloadDialog>(Parent);
	Dialog->Initialize();
	Dialog->SetOnCancel([]() {
		if (USam3CppSubsystem* S = USam3CppSubsystem::Get())
			S->CancelInFlightDownload();
	});
	SAM->OnWeightsDownloadEvent.AddUObject(Dialog, &UCTWeightsDownloadDialog::OnDownloadEvent);
	return Dialog;
}


UCTWeightsDownloadDialog* UCTWeightsDownloadDialog::CreateStableDiffusionSubsystemDialog(UObject* Parent)
{
	UStableDiffusionCppSubsystem* SD = UStableDiffusionCppSubsystem::Get();
	if (!SD) return nullptr;

	UCTWeightsDownloadDialog* Dialog = NewObject<UCTWeightsDownloadDialog>(Parent);
	Dialog->Initialize();
	Dialog->SetOnCancel([]() {
		if (UStableDiffusionCppSubsystem* S = UStableDiffusionCppSubsystem::Get())
			S->CancelInFlightDownload();
	});
	SD->OnWeightsDownloadEvent.AddUObject(Dialog, &UCTWeightsDownloadDialog::OnDownloadEvent);
	return Dialog;
}


GS::TopLevelWidgetConfig UCTWeightsDownloadDialog::GetDefaultDialogConfig()
{
	// Centered on the viewport. AnchorPosT(0.5,0.5) tells the placement code to put
	// the widget's centre at ViewportPosT(0.5,0.5) of the viewport. Auto-fit both axes
	// so the dialog wraps tightly around its content, but pin a generous *minimum*
	// width (in text-line-height units) so the window doesn't jitter as the status
	// string's character count changes — at ~14px per unit that lands around 700px,
	// wide enough for a ~100-character status line.
	GS::TopLevelWidgetConfig Config;
	Config.ViewportPlacement.bFixedPosition = true;
	Config.ViewportPlacement.AnchorPosT = GS::Vector2f(0.5f, 0.5f);
	Config.ViewportPlacement.ViewportPosT = GS::Vector2f(0.5f, 0.5f);
	Config.ViewportPlacement.FixedOffset = GS::Vector2i(0, 0);
	Config.ViewportPlacement.SizeRangeX = GS::Vector2i(40, 99999);
	Config.ViewportPlacement.bAutoFitX = true;
	Config.ViewportPlacement.bAutoFitY = true;
	return Config;
}


void UCTWeightsDownloadDialog::Show()
{
	if (ControlPanel)
		ControlPanel->SetIsVisible(true);
}


void UCTWeightsDownloadDialog::Hide()
{
	if (ControlPanel)
		ControlPanel->SetIsVisible(false);
}


bool UCTWeightsDownloadDialog::IsVisible() const
{
	return ControlPanel && ControlPanel->GetIsVisible();
}


void UCTWeightsDownloadDialog::OnDownloadEvent(const FMLWeightsDownloadEvent& Event)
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

	switch (Event.Status)
	{
		case EMLDownloadStatus::Started:
			bAutoShowArmed = true;
			Show();
			break;
		case EMLDownloadStatus::Progress:
			// If we somehow missed Started (late subscribe), re-arm and show.
			if (!bAutoShowArmed) {
				bAutoShowArmed = true;
				Show();
			}
			break;
		case EMLDownloadStatus::Completed:
		case EMLDownloadStatus::Failed:
			bAutoShowArmed = false;
			Hide();
			break;
	}

	if (Event.Status == EMLDownloadStatus::Failed && !Event.FailureReason.IsEmpty()) {
		UE_LOG(LogTemp, Log, TEXT("CTMeshSegmentDownloadDialog: download failed (%s): %s"),
			*Event.Filename, *Event.FailureReason);
	}
}


FString UCTWeightsDownloadDialog::GetStatusText() const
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


FString UCTWeightsDownloadDialog::GetTitleText() const
{
	if (bDownloadActive && !DownloadCurrentFilename.IsEmpty())
		return FString::Printf(TEXT("Downloading %s"), *DownloadCurrentFilename);
	return TEXT("Downloading Weights");
}


void UCTWeightsDownloadDialog::RequestCancel()
{
	// Hide first so the UI flips immediately. The Failed event arrives a frame or
	// two later (after MLWeightsDownloader's CancelRequest finalises HTTP) and
	// just keeps us hidden via OnDownloadEvent.
	Hide();
	bAutoShowArmed = false;
	if (OnCancelCallback)
		OnCancelCallback();
}


// === Inner widget ===

CTWeightsDownloadDialogWidget::CTWeightsDownloadDialogWidget(
	TWeakObjectPtr<UCTWeightsDownloadDialog> Dialog)
	: GS::CustomWidget(CustomWidgetType)
	, DialogWeak(Dialog)
{
}


void CTWeightsDownloadDialogWidget::DrawImmediate(GS::EWidgetBackend backendType)
{
	if (backendType != GS::EWidgetBackend::ImGui)
		return;

	UCTWeightsDownloadDialog* Dialog = DialogWeak.Get();
	if (!Dialog) return;

	// Keyboard-capture / Escape plumbing lives in ImGuiWidgetView's DrawCustomWidget
	// driver and routes through WantsHandleEscape() + HandleEscape() below.

	ImGui::PushID("CTMeshSegmentDownloadDialog");

	// Width budget for the progress bar. The window itself has a min-width floor set
	// by the ToolUI's placement config (SizeRangeX) so the dialog doesn't jitter as
	// the status string grows/shrinks; this just sizes the bar within that window.
	// Filled to the available content region so the bar stretches to whatever width
	// the window settles on instead of sitting as a fixed stub on the left.
	const float ContentWidth = ImGui::GetContentRegionAvail().x;

	// Status text (filename + bytes). When the download is idle but the dialog is
	// briefly still visible (e.g. between Hide() and the actual widget tick), fall
	// back to a placeholder so the layout doesn't collapse.
	const FString StatusText = Dialog->GetStatusText();
	if (StatusText.IsEmpty()) {
		ImGui::TextDisabled("(connecting...)");
	}
	else {
		ImGui::TextUnformatted(TCHAR_TO_UTF8(*StatusText));
	}

	ImGui::Spacing();
	ImGui::ProgressBar(Dialog->GetProgressFraction(), ImVec2(ContentWidth, 0.0f));
	ImGui::Spacing();

	// Cancel button — right-aligned, fixed width so its visual weight matches a
	// typical dialog "primary" button. Disabled when no download is actually active
	// (e.g. the dialog is still visible during a hide-pending frame).
	const float CancelW = 96.0f;
	const float AvailX = ImGui::GetContentRegionAvail().x;
	if (AvailX > CancelW)
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (AvailX - CancelW));

	const bool bEnabled = Dialog->IsDownloadActive();
	if (!bEnabled) ImGui::BeginDisabled();
	if (ImGui::Button("Cancel", ImVec2(CancelW, 0.0f))) {
		Dialog->RequestCancel();
	}
	if (!bEnabled) ImGui::EndDisabled();

	ImGui::PopID();
}


bool CTWeightsDownloadDialogWidget::WantsHandleEscape() const
{
	// Only claim Escape while a download is actually in flight — when the dialog
	// is between downloads (briefly visible during hide-pending frames, etc.) we
	// don't want to swallow Escape that the user meant for some other handler.
	UCTWeightsDownloadDialog* Dialog = DialogWeak.Get();
	return Dialog && Dialog->IsDownloadActive();
}


void CTWeightsDownloadDialogWidget::HandleEscape()
{
	if (UCTWeightsDownloadDialog* Dialog = DialogWeak.Get())
		Dialog->RequestCancel();
}
