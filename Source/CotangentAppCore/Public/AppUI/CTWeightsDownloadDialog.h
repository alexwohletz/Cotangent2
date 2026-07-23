// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "WidgetModel/GSUICustomWidget.h"
#include "FrameworkUI/GSToolUISubsystem.h"  // GS::TopLevelWidgetConfig

#include "CTWeightsDownloadDialog.generated.h"

namespace GS { class Widget; }
namespace GS { class ControlPanel; }
class CTWeightsDownloadDialogWidget;
struct FMLWeightsDownloadEvent;
typedef std::shared_ptr<CTWeightsDownloadDialogWidget> CTWeightsDownloadDialogWidgetPtr;


/**
 * Centered floating progress dialog shown while an ML weights file is being
 * downloaded. Not specific to any one inference subsystem — the owning ToolUI
 * subscribes the dialog to the relevant download delegate (SAM3, llama.cpp,
 * stable-diffusion.cpp, ...) and wires OnCancel to that subsystem's cancel
 * entry point. Auto-shows on the first Started/Progress event and auto-hides
 * on Completed/Failed.
 *
 * Lifetime is tied to the owning ToolUI; build the dialog in InitializeUI and
 * register its top-level widget via EnumerateAdditionalTopLevelWidgets.
 */
UCLASS()
class COTANGENTAPPCORE_API UCTWeightsDownloadDialog : public UObject
{
	GENERATED_BODY()
public:
	UCTWeightsDownloadDialog();

	//! Build the ControlPanel + inner widget. Safe to call multiple times — repeats
	//! are no-ops. The owning ToolUI is responsible for subscribing this dialog's
	//! OnDownloadEvent to the appropriate inference subsystem's weights-download
	//! delegate after Initialize() returns.
	void Initialize();

	//! Forward a weights-download event from whichever subsystem the owning ToolUI
	//! subscribed us to. Drives auto-show/auto-hide and the displayed status text.
	void OnDownloadEvent(const FMLWeightsDownloadEvent& Event);

	//! Set the callback fired when the user clicks Cancel. Wire to the matching
	//! subsystem's CancelInFlightDownload (e.g. USam3CppSubsystem::CancelInFlightDownload).
	void SetOnCancel(TFunction<void()> Callback) { OnCancelCallback = MoveTemp(Callback); }

	std::shared_ptr<GS::Widget> GetWidget() const;

	//! Factory: create a fully-wired dialog for USam3CppSubsystem — NewObject<>(Parent),
	//! Initialize(), subscribe OnDownloadEvent to SAM3's OnWeightsDownloadEvent, and wire
	//! OnCancel to USam3CppSubsystem::CancelInFlightDownload. Returns nullptr only if the
	//! SAM3 subsystem isn't available.
	static UCTWeightsDownloadDialog* CreateSam3SubsystemDialog(UObject* Parent);

	//! Factory: same as CreateSam3SubsystemDialog but wired to UStableDiffusionCppSubsystem
	//! — subscribes to SD's OnWeightsDownloadEvent and routes Cancel to
	//! UStableDiffusionCppSubsystem::CancelInFlightDownload. Used by tools that drive
	//! diffusion edits (CTStampBasedEdit and similar). Returns nullptr only if the SD
	//! subsystem isn't available.
	static UCTWeightsDownloadDialog* CreateStableDiffusionSubsystemDialog(UObject* Parent);

	//! Default placement for the dialog when handed to EnumerateAdditionalTopLevelWidgets:
	//! centered on the viewport with auto-fit on both axes and a minimum-width floor so
	//! the window doesn't jitter as the status string's character count changes.
	static GS::TopLevelWidgetConfig GetDefaultDialogConfig();

	//! Manual visibility control. Show/Hide are also driven internally by the
	//! download event subscription, so callers normally don't need to call these.
	void Show();
	void Hide();
	bool IsVisible() const;

	//! True between Started and Completed/Failed for the active download.
	bool IsDownloadActive() const { return bDownloadActive; }
	//! Overall fraction across the batch (0..1). 0 when no download is active.
	float GetProgressFraction() const { return DownloadProgressFraction; }
	//! Human-readable single-line status: "<idx>/<count>  filename   <recv> / <total> MB".
	FString GetStatusText() const;
	//! Title-bar label updated as the download progresses ("Downloading Weights..." idle,
	//! "Downloading <filename>" while a fetch is active).
	FString GetTitleText() const;

	//! Fired by the inner widget's Cancel button. Calls OnCancelCallback (if set)
	//! and immediately hides the dialog so the UI feels responsive — the matching
	//! Failed event arriving shortly after just keeps the dialog hidden.
	void RequestCancel();

	//~ Begin UObject
	virtual void BeginDestroy() override;
	//~ End UObject

protected:
	std::shared_ptr<GS::ControlPanel> ControlPanel;
	CTWeightsDownloadDialogWidgetPtr InnerWidget;

	TFunction<void()> OnCancelCallback;

	// Snapshot of the most-recent weights-download event, copied flat to avoid pulling
	// FMLWeightsDownloadEvent's full definition into this header.
	bool bDownloadActive = false;
	int32 DownloadFileIndex = 0;
	int32 DownloadFileCount = 0;
	uint64 DownloadBytesReceived = 0;
	uint64 DownloadBytesTotal = 0;
	float DownloadProgressFraction = 0.0f;
	FString DownloadCurrentFilename;
	// True once Started fires for a fresh download; cleared by Completed/Failed. Used to
	// suppress the auto-show when Cancel was the trigger (Failed arrives after we hid).
	bool bAutoShowArmed = false;

	bool bInitialized = false;
};


/**
 * Inner GS::CustomWidget that paints the dialog's content (status text, progress bar,
 * Cancel button). Owns no state of its own — defers to the parent UCTWeightsDownloadDialog
 * for everything via a weak UObject pointer.
 */
class COTANGENTAPPCORE_API CTWeightsDownloadDialogWidget : public GS::CustomWidget
{
public:
	static constexpr int32_t CustomWidgetType = 0x4344;  // 'CD' for Cotangent Download

	explicit CTWeightsDownloadDialogWidget(TWeakObjectPtr<UCTWeightsDownloadDialog> Dialog);

	virtual void DrawImmediate(GS::EWidgetBackend backendType) override;

	// Absorb Escape while a download is in flight; ImGuiWidgetView's generic
	// CustomWidget driver handles the keyboard-capture plumbing and calls
	// HandleEscape() on the press.
	virtual bool WantsHandleEscape() const override;
	virtual void HandleEscape() override;

protected:
	TWeakObjectPtr<UCTWeightsDownloadDialog> DialogWeak;
};
