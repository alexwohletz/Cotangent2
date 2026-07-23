// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "WidgetModel/GSUICustomWidget.h"

#include <string>

#include "CTConfirmationDialog.generated.h"

namespace GS { class Widget; }
namespace GS { class ControlPanel; }
class CTConfirmationDialogWidget;
typedef std::shared_ptr<CTConfirmationDialogWidget> CTConfirmationDialogWidgetPtr;


/**
 * Generic modal yes/no confirmation dialog. A caller (typically a Tool) supplies a title,
 * a message, and the two button labels, plus a callback that is invoked once with the user's
 * choice. Behaves modally in the same way as CTAPIKeysManager: a fixed-centered floating panel
 * with a dimming scrim (SetIsModal) that blocks the rest of the UI, plus Escape-to-cancel.
 *
 * There is intended to be a single shared instance owned by UCotangentAppSubsystem; tools go
 * through UCotangentAppSubsystem::ShowConfirmationDialog() rather than constructing this directly.
 *
 * The result callback is always dispatched deferred (from TickDeferredDispatch(), pumped by the
 * owning subsystem) rather than inline from the ImGui draw, so the callback is free to tear down
 * tools / UI panels without mutating the widget tree mid-enumeration.
 */
UCLASS()
class COTANGENTAPPCORE_API UCTConfirmationDialog : public UObject
{
	GENERATED_BODY()
public:
	UCTConfirmationDialog();

	//! Build the underlying ControlPanel + inner widget. Call once before registering with the
	//! ToolUI subsystem.
	void Initialize();

	std::shared_ptr<GS::Widget> GetWidget() const;

	//! Configure and show the dialog. On success OnClosed is invoked exactly once, deferred to the
	//! next TickDeferredDispatch(), with true if the user pressed the confirm button and false if
	//! they pressed cancel or dismissed with Escape. Returns false if the dialog is already showing
	//! — in that case the request is ignored and OnClosed is dropped without ever being invoked.
	bool Show(const FString& Title, const FString& Message,
		const FString& InConfirmLabel, const FString& InCancelLabel,
		TFunction<void(bool bConfirmed)> OnClosed);

	void Hide();
	bool IsVisible() const;

	//! Drop any pending result callback WITHOUT invoking it, and hide. Used when the requester is
	//! going away (e.g. a tool shutting down for another reason) and no longer wants the result.
	void Cancel();

	//! Pump from the owner's Tick. If the user has made a choice since the last pump, fires the
	//! result callback here — outside the ImGui draw pass — so it can safely deactivate tools etc.
	void TickDeferredDispatch();

	// === accessors for the inner widget ===
	const FString& GetMessage() const { return MessageText; }
	const FString& GetConfirmLabel() const { return ConfirmLabel; }
	const FString& GetCancelLabel() const { return CancelLabel; }

	//! Called by the inner widget when the user picks an option (Enter / confirm button => true;
	//! Escape / cancel button => false). Records the result for deferred dispatch and hides the
	//! panel. Safe to call during draw.
	void NotifyResult(bool bConfirmed);

	//! True for the first frame(s) after the dialog opens, during which the inner widget ignores
	//! the Enter and Escape keys. The dialog may be opened *by* an Escape press (e.g. a tool's
	//! cancel hotkey), and that press is still "just pressed" in ImGui's input on the first
	//! frame(s) — so without this guard the opening Escape (or a stray buffered Enter) would act
	//! immediately. Genuine user key presses come well after the window has elapsed.
	bool IsInputGuarded() const { return InputGuardFrames > 0; }

	//! Decrement the post-open input-guard window. Called once per drawn frame by the inner widget.
	void TickInputGuard() { if (InputGuardFrames > 0) --InputGuardFrames; }

protected:
	std::shared_ptr<GS::ControlPanel> ControlPanel;
	CTConfirmationDialogWidgetPtr InnerWidget;

	//! UTF-8 backing store for the panel's window title. The ControlPanel's label TextAccessor is
	//! bound to read this, so updating it in Show() changes the title bar text live.
	std::string TitleUtf8;

	FString MessageText;
	FString ConfirmLabel;
	FString CancelLabel;

	TFunction<void(bool)> OnClosedCallback;
	bool bResultPending = false;
	bool bPendingConfirmed = false;

	//! Frames remaining in the post-show key-ignore window (see IsInputGuarded). Two frames covers
	//! both the same-frame and one-frame-lagged cases for the opening key press.
	int32 InputGuardFrames = 0;
};


/**
 * Inner GS::CustomWidget for UCTConfirmationDialog. Renders the wrapped message and a
 * right-aligned [ Confirm ] [ Cancel ] button row, with Cancel as the focused/safe default.
 * Mirrors CTCSharpErrorDialogWidget - a thin widget that pokes through to the owning UObject.
 */
class COTANGENTAPPCORE_API CTConfirmationDialogWidget : public GS::CustomWidget
{
public:
	static constexpr int32_t CustomWidgetType = 0x4343;  // 'CC' for Cotangent Confirm

	explicit CTConfirmationDialogWidget(TWeakObjectPtr<UCTConfirmationDialog> Owner);

	virtual void DrawImmediate(GS::EWidgetBackend backendType) override;

	// Escape dismisses as Cancel, matching the other CT* modal dialogs. Returning true while
	// visible also short-circuits the GS-side hotkey subsystem (see ImGuiWidgetView), so Escape
	// closes this dialog instead of falling through to e.g. an active tool's exit binding.
	virtual bool WantsHandleEscape() const override;
	virtual void HandleEscape() override;

protected:
	TWeakObjectPtr<UCTConfirmationDialog> OwnerWeak;
};
