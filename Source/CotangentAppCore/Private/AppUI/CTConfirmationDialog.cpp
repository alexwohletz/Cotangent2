// Copyright Gradientspace Corp. All Rights Reserved.
#include "AppUI/CTConfirmationDialog.h"
#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUIText.h"

#include "ImGuiModule.h"
#include "imgui.h"


UCTConfirmationDialog::UCTConfirmationDialog() = default;


void UCTConfirmationDialog::Initialize()
{
	// Bind the panel title to our TitleUtf8 member so Show() can set the title-bar text per call.
	// The TextAccessor is owned by the ControlPanel, which is owned by this UObject, so capturing
	// `this` is safe — the accessor can never outlive us.
	GS::TextPtr TitleSource = std::make_shared<GS::TextAccessor>();
	TitleSource->Initialize([this]() -> const std::string& { return TitleUtf8; });

	ControlPanel = std::make_shared<GS::ControlPanel>(TitleSource);
	// Fixed-centered dialog, no collapse arrow, title-bar menu hidden. No native close (X) button:
	// every dismissal must route through a button or Escape so the result callback always fires.
	ControlPanel->SetAllowCollapse(false);
	ControlPanel->SetShowCloseButton(false);
	ControlPanel->SetEnableTitleBarMenu(false);
	// Behave modally: dim + block the rest of the UI while up (renderer draws the scrim). Pairs
	// with the Escape-to-cancel handling in the inner widget.
	ControlPanel->SetIsModal(true);

	InnerWidget = std::make_shared<CTConfirmationDialogWidget>(TWeakObjectPtr<UCTConfirmationDialog>(this));
	ControlPanel->AddWidget(InnerWidget);
}


std::shared_ptr<GS::Widget> UCTConfirmationDialog::GetWidget() const
{
	return ControlPanel;
}


bool UCTConfirmationDialog::Show(const FString& Title, const FString& Message,
	const FString& InConfirmLabel, const FString& InCancelLabel,
	TFunction<void(bool)> OnClosed)
{
	if (!ControlPanel)
		return false;
	// One confirmation at a time. Leave OnClosed untouched (the caller still owns it) so the
	// existing dialog's pending result isn't clobbered.
	if (ControlPanel->GetIsVisible() || bResultPending)
		return false;

	TitleUtf8 = TCHAR_TO_UTF8(*Title);
	MessageText = Message;
	ConfirmLabel = InConfirmLabel;
	CancelLabel = InCancelLabel;
	OnClosedCallback = MoveTemp(OnClosed);
	bResultPending = false;
	bPendingConfirmed = false;
	// Ignore Enter/Escape for the first couple of frames: if this dialog was opened by an Escape
	// press, that press is still "just pressed" in ImGui's input and would otherwise act instantly.
	InputGuardFrames = 2;

	ControlPanel->SetIsVisible(true);
	return true;
}


void UCTConfirmationDialog::Hide()
{
	if (ControlPanel)
		ControlPanel->SetIsVisible(false);
}


bool UCTConfirmationDialog::IsVisible() const
{
	return ControlPanel && ControlPanel->GetIsVisible();
}


void UCTConfirmationDialog::Cancel()
{
	// Withdraw: drop the pending result + callback without firing, and close.
	OnClosedCallback = nullptr;
	bResultPending = false;
	bPendingConfirmed = false;
	InputGuardFrames = 0;
	Hide();
}


void UCTConfirmationDialog::NotifyResult(bool bConfirmed)
{
	// Record the first choice only; subsequent presses in the same session are ignored. Actual
	// callback dispatch is deferred to TickDeferredDispatch() so it runs outside the ImGui draw.
	if (!bResultPending)
	{
		bPendingConfirmed = bConfirmed;
		bResultPending = true;
	}
	Hide();
}


void UCTConfirmationDialog::TickDeferredDispatch()
{
	if (!bResultPending)
		return;

	// Snapshot + clear all state before invoking, so the callback may safely re-open a dialog or
	// trigger a tool shutdown that re-enters Cancel()/Show() without double-firing.
	bResultPending = false;
	const bool bConfirmed = bPendingConfirmed;
	TFunction<void(bool)> Callback = MoveTemp(OnClosedCallback);
	OnClosedCallback = nullptr;

	if (Callback)
		Callback(bConfirmed);
}


// === Inner widget ===

CTConfirmationDialogWidget::CTConfirmationDialogWidget(TWeakObjectPtr<UCTConfirmationDialog> Owner)
	: GS::CustomWidget(CustomWidgetType)
	, OwnerWeak(Owner)
{
}


void CTConfirmationDialogWidget::DrawImmediate(GS::EWidgetBackend backendType)
{
	if (backendType != GS::EWidgetBackend::ImGui)
		return;

	UCTConfirmationDialog* Owner = OwnerWeak.Get();
	if (!Owner) return;

	// Once per drawn frame: count down the post-show key-ignore window.
	Owner->TickInputGuard();

	ImGui::PushID("CTConfirmationDialog");

	// Wrap the (potentially multi-line) message at the window's right edge.
	ImGui::PushTextWrapPos(0.0f);
	ImGui::TextUnformatted(TCHAR_TO_UTF8(*Owner->GetMessage()));
	ImGui::PopTextWrapPos();

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	// Buttons row: ............ [ Confirm ] [ Cancel ]
	// Confirm is the primary (leftmost) action and takes the default keyboard focus; Enter
	// activates it (handled below). Cancel sits in the bottom-right corner. Both buttons are sized
	// to fit their (caller-supplied) label, with a sensible minimum.
	const FTCHARToUTF8 ConfirmUtf8(*Owner->GetConfirmLabel());
	const FTCHARToUTF8 CancelUtf8(*Owner->GetCancelLabel());
	const char* ConfirmLabel = ConfirmUtf8.Get();
	const char* CancelLabel = CancelUtf8.Get();

	const ImGuiStyle& Style = ImGui::GetStyle();
	const float MinButtonW = 96.0f;
	const float Pad = Style.FramePadding.x * 2.0f;
	const float ConfirmW = FMath::Max(MinButtonW, ImGui::CalcTextSize(ConfirmLabel).x + Pad);
	const float CancelW  = FMath::Max(MinButtonW, ImGui::CalcTextSize(CancelLabel).x + Pad);
	const float Gap = Style.ItemSpacing.x;
	const float ButtonsWidth = ConfirmW + Gap + CancelW;

	const float AvailX = ImGui::GetContentRegionAvail().x;
	if (AvailX > ButtonsWidth)
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (AvailX - ButtonsWidth));

	if (ImGui::Button(ConfirmLabel, ImVec2(ConfirmW, 0.0f)))
		Owner->NotifyResult(true);
	ImGui::SetItemDefaultFocus();   // primary action gets keyboard nav default focus

	ImGui::SameLine();
	if (ImGui::Button(CancelLabel, ImVec2(CancelW, 0.0f)))
		Owner->NotifyResult(false);

	// Enter activates the primary (leftmost) action — the confirm button — including keypad Enter.
	// Guarded for the first frame(s) after open so a stray buffered Enter can't instantly confirm.
	if (!Owner->IsInputGuarded() &&
		(ImGui::IsKeyPressed(ImGuiKey_Enter, /*repeat=*/false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, /*repeat=*/false)))
	{
		Owner->NotifyResult(true);
	}

	ImGui::PopID();
}


bool CTConfirmationDialogWidget::WantsHandleEscape() const
{
	UCTConfirmationDialog* Owner = OwnerWeak.Get();
	return Owner && Owner->IsVisible();
}


void CTConfirmationDialogWidget::HandleEscape()
{
	UCTConfirmationDialog* Owner = OwnerWeak.Get();
	if (!Owner)
		return;
	// Ignore the Escape press that opened the dialog (and any within the brief post-show window).
	if (Owner->IsInputGuarded())
		return;
	Owner->NotifyResult(false);
}
