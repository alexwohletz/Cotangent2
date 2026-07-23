#include "ToolUI/CTMeshSegmentToolUI.h"
#include "AppUI/CTWeightsDownloadDialog.h"
#include "Tools/CTMeshSegmentTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIActionSource.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIPromptEntry.h"
#include "WidgetModel/GSUIText.h"
#include "WidgetModel/GSUITextView.h"
#include "WidgetModel/GSUIWidgetFactory.h"

#include "Sam3CppSubsystem.h"

#include "HAL/PlatformTime.h"

using namespace GS;

UClass* UCTMeshSegmentToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTMeshSegmentTool>()->GetClass();
}

void UCTMeshSegmentToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTMeshSegmentTool* Tool = Cast<UCTMeshSegmentTool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTMeshSegmentToolSettings* ToolSettings = Tool->Settings;
	TWeakObjectPtr<UCTMeshSegmentTool> ToolWeak(Tool);

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTMeshSegmentMode>("Mode", &ToolSettings->MainMode,
			{ {(int)ECTMeshSegmentMode::Prompt,       "Prompt (SAM3)"},
			  {(int)ECTMeshSegmentMode::Bounds,       "Bounds (SAM2)"},
			  {(int)ECTMeshSegmentMode::StreamAuto,   "Stream (Auto)"},
			  {(int)ECTMeshSegmentMode::StreamManual, "Stream (Manual)"} }));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTMeshSegmentDownsample>("Downsample", &ToolSettings->Downsample,
			{ {(int)ECTMeshSegmentDownsample::None, "1x"},
			  {(int)ECTMeshSegmentDownsample::Half, "2x"},
			  {(int)ECTMeshSegmentDownsample::Quarter, "4x"} }));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTStreamModel>("Track Model", &ToolSettings->StreamModel,
			{ {(int)ECTStreamModel::SAM21_HieraTiny, "SAM2.1 HieraTiny"},
			  {(int)ECTStreamModel::SAM3,            "SAM3"},
			  {(int)ECTStreamModel::EdgeTAM,         "EdgeTAM"} },
			[ToolSettings]() {
				return IsAnyStreamMode(ToolSettings->MainMode);
			})
			.SetHideIfDisabled(true));

	settingsPanel->AddWidget(
		WidgetFactory::PromptEntry("Prompt",
			[ToolSettings]() {
				return std::string(TCHAR_TO_UTF8(*ToolSettings->Prompt));
			},
			[ToolSettings](std::string newString) {
				ToolSettings->Prompt = FString(UTF8_TO_TCHAR(newString.c_str()));
			},
			[ToolSettings]() {
				return ToolSettings->MainMode == ECTMeshSegmentMode::Prompt;
			})
			.SetHideLabel()
			.SetHideIfDisabled(true));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Confidence", &ToolSettings->MinConfidence,
			Vector2d(0.0, 1.0), Vector2d(0.0, 1.0),
			[ToolSettings]() {
				return ToolSettings->MainMode == ECTMeshSegmentMode::Prompt;
			})
			.SetHideIfDisabled(true));

	// Primary action button. Label and behavior depend on mode:
	//   Prompt / Bounds: "Segment" — captures + segments + updates selection in one click.
	//     Animates "Computing." / ".." / "..." while a request is in flight.
	//   Stream*: "Start" begins a tracker session; "Stop" ends it. Animates "Starting."
	//     while BeginSession is in flight (frame-0 submit hasn't returned yet). Both
	//     StreamAuto and StreamManual share this same start/stop control.
	{
		auto LabelStorage = std::make_shared<std::string>("Segment");
		auto LabelAccessor = std::make_shared<GS::TextAccessor>();
		LabelAccessor->Initialize([LabelStorage, ToolWeak]() -> const std::string& {
			UCTMeshSegmentTool* T = ToolWeak.Get();
			if (!T || !T->Settings) {
				LabelStorage->assign("Segment");
				return *LabelStorage;
			}
			if (IsAnyStreamMode(T->Settings->MainMode)) {
				if (T->bStreamSessionActive) {
					LabelStorage->assign("Stop");
				} else if (T->bStreamPropagating) {
					const double Now = FPlatformTime::Seconds();
					const int Dots = ((int)(Now * 2.0)) % 3 + 1;
					LabelStorage->assign("Starting");
					LabelStorage->append(Dots, '.');
				} else {
					LabelStorage->assign("Start");
				}
			} else {
				if (T->bSegmenting) {
					const double Now = FPlatformTime::Seconds();
					const int Dots = ((int)(Now * 2.0)) % 3 + 1;
					LabelStorage->assign("Computing");
					LabelStorage->append(Dots, '.');
				} else {
					LabelStorage->assign("Segment");
				}
			}
			return *LabelStorage;
		});

		auto ActSrc = GS::ActionSource::MakeAction(
			[ToolWeak]() {
				UCTMeshSegmentTool* T = ToolWeak.Get();
				if (!T || !T->Settings) return;
				if (IsAnyStreamMode(T->Settings->MainMode)) {
					if (T->bStreamSessionActive) T->OnStreamDone();
					else T->OnStreamBegin();
				} else {
					T->OnSegment();
				}
			},
			[ToolWeak]() {
				UCTMeshSegmentTool* T = ToolWeak.Get();
				if (!T || !T->Settings) return false;
				if (IsAnyStreamMode(T->Settings->MainMode)) {
					if (T->bStreamSessionActive) return true;	// Stop is always available
					// Either a drag-rect or an existing selection (mask-seed path) can
					// start a session; the tool picks the right path internally.
					const bool bHaveInput = T->bHaveRect || T->SelectedTriangles.Num() > 0;
					return bHaveInput && !T->bStreamPropagating;
				}
				if (T->bSegmenting) return false;
				if (T->Settings->MainMode == ECTMeshSegmentMode::Bounds) {
					return T->bHaveRect;
				}
				return !T->Settings->Prompt.IsEmpty();
			});

		auto SegmentBtn = std::make_shared<GS::ActionButton>(LabelAccessor, ActSrc);
		SegmentBtn->SetTintColorAccessor([ToolWeak](GS::Vector4f& OutColor) {
			UCTMeshSegmentTool* T = ToolWeak.Get();
			if (!T || !T->Settings) return false;
			const bool bBusy = IsAnyStreamMode(T->Settings->MainMode)
				? T->bStreamPropagating
				: T->bSegmenting;
			if (bBusy) {
				OutColor = GS::Vector4f(0.95f, 0.55f, 0.10f, 1.0f);	// orange
				return true;
			}
			return false;
		});
		settingsPanel->AddWidget(GS::WidgetBuilder<GS::ActionButton>(SegmentBtn));
	}

	// Add / Subtract — run another capture + SAM and union (Add) or set-minus (Subtract)
	// its result into SelectedTriangles. Visibility is mode-driven (hidden in stream modes,
	// shown in Bounds/Prompt) via a WatchProperty on MainMode, so the row keeps its spot
	// during bSegmenting — only the disabled (greyed) state is driven by CanExecute.
	{
		auto CanEditExisting = [ToolWeak]() -> bool {
			UCTMeshSegmentTool* T = ToolWeak.Get();
			if (!T || !T->Settings) return false;
			if (T->bSegmenting) return false;
			if (T->SelectedTriangles.Num() == 0) return false;
			if (T->Settings->MainMode == ECTMeshSegmentMode::Bounds) return T->bHaveRect;
			return !T->Settings->Prompt.IsEmpty();
		};
		auto AddAct = GS::ActionSource::MakeAction(
			[ToolWeak]() { if (ToolWeak.IsValid()) ToolWeak->OnSegmentAdd(); },
			CanEditExisting);
		auto SubAct = GS::ActionSource::MakeAction(
			[ToolWeak]() { if (ToolWeak.IsValid()) ToolWeak->OnSegmentSubtract(); },
			CanEditExisting);
		auto AddBtn = std::make_shared<GS::ActionButton>("Add", AddAct);
		auto SubBtn = std::make_shared<GS::ActionButton>("Subtract", SubAct);
		AddBtn->SetTooltip("Run another segment and union its result into the current selection");
		SubBtn->SetTooltip("Run another segment and remove its result from the current selection");

		const bool bInitialShow = !IsAnyStreamMode(ToolSettings->MainMode);
		AddBtn->SetIsVisible(bInitialShow);
		SubBtn->SetIsVisible(bInitialShow);

		// Toggle visibility when the user switches mode. Captures the buttons by shared_ptr
		// so they stay alive for the lifetime of this watcher (which is bound to the
		// PropertySet, i.e. the Tool's lifetime).
		ToolSettings->WatchProperty(ToolSettings->MainMode,
			[AddBtn, SubBtn](ECTMeshSegmentMode NewMode) {
				const bool bShow = !IsAnyStreamMode(NewMode);
				AddBtn->SetIsVisible(bShow);
				SubBtn->SetIsVisible(bShow);
			});

		settingsPanel->AddWidgetRow(
			GS::WidgetBuilder<GS::ActionButton>(AddBtn),
			GS::WidgetBuilder<GS::ActionButton>(SubBtn)
		);
	}

	// "Add Capture" — StreamManual only. Visible iff StreamManual + active session.
	// While a propagate is in flight the button stays visible (the framework would
	// collapse it via SetHideIfDisabled if the can-execute lambda returned false), so
	// we keep can-execute true during propagation and rely on the underlying
	// RequestStreamPropagate to no-op re-entry. The label animates "Capturing." while
	// busy; the tint switches to orange to match the Segment-busy convention.
	{
		auto LabelStorage = std::make_shared<std::string>("Add Capture");
		auto LabelAccessor = std::make_shared<GS::TextAccessor>();
		LabelAccessor->Initialize([LabelStorage, ToolWeak]() -> const std::string& {
			UCTMeshSegmentTool* T = ToolWeak.Get();
			if (T && T->bStreamPropagating) {
				const double Now = FPlatformTime::Seconds();
				const int Dots = ((int)(Now * 2.0)) % 3 + 1;	// 1..3 dots, ~2Hz
				LabelStorage->assign("Capturing");
				LabelStorage->append(Dots, '.');
			} else if (*LabelStorage != "Add Capture") {
				LabelStorage->assign("Add Capture");
			}
			return *LabelStorage;
		});

		auto ActSrc = GS::ActionSource::MakeAction(
			[ToolWeak]() {
				if (ToolWeak.IsValid()) ToolWeak->OnStreamAddCapture();
			},
			[ToolWeak]() {
				UCTMeshSegmentTool* T = ToolWeak.Get();
				if (!T || !T->Settings) return false;
				if (T->Settings->MainMode != ECTMeshSegmentMode::StreamManual) return false;
				return T->bStreamSessionActive;	// stays "enabled" during propagate so the framework keeps it visible
			});
		auto AddBtn = std::make_shared<GS::ActionButton>(LabelAccessor, ActSrc);
		AddBtn->SetTintColorAccessor([ToolWeak](GS::Vector4f& OutColor) {
			UCTMeshSegmentTool* T = ToolWeak.Get();
			if (T && T->bStreamPropagating) {
				OutColor = GS::Vector4f(0.95f, 0.55f, 0.10f, 1.0f);
				return true;
			}
			return false;
		});
		settingsPanel->AddWidget(GS::WidgetBuilder<GS::ActionButton>(AddBtn).SetHideIfDisabled(true));
	}

	// Clear: resets the triangle selection (and rect). In stream modes it also tears
	// down the live tracker session — the user shouldn't have to hit Stop separately
	// just to wipe state.
	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Clear", [ToolWeak]() {
			UCTMeshSegmentTool* T = ToolWeak.Get();
			if (!T) return;
			if (T->Settings && IsAnyStreamMode(T->Settings->MainMode)) {
				T->OnStreamDone();
			}
			T->OnClear();
		}));

	// Markers — Bounds-mode positive/negative point prompts. The markers themselves are
	// added via Shift+click / Ctrl+click in the viewport; this section just exposes the
	// clear control. Mode-change wipes markers, so in non-Bounds modes CanExecute returns
	// false and the button greys out.
	settingsPanel->BeginSection("Markers");
	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Clear Markers",
			[ToolWeak]() { if (ToolWeak.IsValid()) ToolWeak->OnClearMarkers(); },
			[ToolWeak]() {
				UCTMeshSegmentTool* T = ToolWeak.Get();
				return T && (T->PositiveMarkers.Num() > 0 || T->NegativeMarkers.Num() > 0);
			})
			.SetTooltip("Remove all positive/negative point markers (Shift+click adds positive, Ctrl+click adds negative)"));

	// Marker count summary — hidden via per-frame visibility predicate when no markers
	// exist; otherwise "N Positive, M Negative".
	settingsPanel->AddWidget(
		WidgetFactory::TextView("MarkerCount",
			[ToolWeak]() -> std::string {
				UCTMeshSegmentTool* T = ToolWeak.Get();
				if (!T) return std::string();
				char Buf[64];
				FCStringAnsi::Snprintf(Buf, sizeof(Buf), "%d Positive, %d Negative",
					T->PositiveMarkers.Num(), T->NegativeMarkers.Num());
				return std::string(Buf);
			}, false)
			.SetHideLabel(true)
			.SetIsVisibleAccessor([ToolWeak]() {
				UCTMeshSegmentTool* T = ToolWeak.Get();
				return T && (T->PositiveMarkers.Num() > 0 || T->NegativeMarkers.Num() > 0);
			}));

	settingsPanel->BeginSection("Selection Edits");
	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Filter", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->OnFilterToLargestComponent();
		}).SetTooltip("Reduce the selection to its largest connected component"),
		WidgetFactory::ActionButton("Fill Holes", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->OnFillSmallHoles();
		}).SetTooltip("Add small non-selected regions adjacent to the selection (each under 25% of selection size)")
	);

	// Info — debug + capture metadata. Show Plane gates the floating capture-debug
	// quad; Resolution reports the full viewport size and the post-crop+downsample
	// captured-image size as "(WxH) -> (WxH)".
	settingsPanel->BeginSection("Info");
	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Show Plane", &ToolSettings->bShowCapturePlane));
	settingsPanel->AddWidget(
		WidgetFactory::TextView("Resolution",
			[ToolWeak]() -> std::string {
				UCTMeshSegmentTool* T = ToolWeak.Get();
				if (!T) return std::string();
				char Buf[96];
				FCStringAnsi::Snprintf(Buf, sizeof(Buf), "(%d x %d) -> (%d x %d)",
					T->CapturedFullW, T->CapturedFullH,
					T->CapturedFinalW, T->CapturedFinalH);
				return std::string(Buf);
			}, false)
			.SetHideLabel(true)
			.SetIsVisibleAccessor([ToolWeak]() {
				UCTMeshSegmentTool* T = ToolWeak.Get();
				return T && T->CapturedFullW > 0 && T->CapturedFinalW > 0;
			}));

	// Segment-result summary — hidden until the first Segment/Add/Subtract returns,
	// then shows e.g. "3 masks (5 filtered)" so the user can tell when their
	// MinConfidence cut is dropping borderline detections.
	settingsPanel->AddWidget(
		WidgetFactory::TextView("SegmentResult",
			[ToolWeak]() -> std::string {
				UCTMeshSegmentTool* T = ToolWeak.Get();
				if (!T) return std::string();
				char Buf[64];
				if (T->LastSegmentFilteredMaskCount > 0) {
					FCStringAnsi::Snprintf(Buf, sizeof(Buf), "%d masks (%d filtered)",
						T->LastSegmentKeptMaskCount, T->LastSegmentFilteredMaskCount);
				} else {
					FCStringAnsi::Snprintf(Buf, sizeof(Buf), "%d masks",
						T->LastSegmentKeptMaskCount);
				}
				return std::string(Buf);
			}, false)
			.SetHideLabel(true)
			.SetIsVisibleAccessor([ToolWeak]() {
				UCTMeshSegmentTool* T = ToolWeak.Get();
				return T && T->LastSegmentKeptMaskCount >= 0;
			}));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);

	// Weights-download popup wired to USam3CppSubsystem (auto-show on Started/Progress,
	// auto-hide on Completed/Failed; Cancel aborts the HTTP fetch and lets the in-flight
	// Segment/BeginSession finish with bSuccess=false).
	DownloadDialog = UCTWeightsDownloadDialog::CreateSam3SubsystemDialog(this);
}


void UCTMeshSegmentToolUI::EnumerateAdditionalTopLevelWidgets(
	TFunctionRef<void(std::shared_ptr<GS::Widget>, const GS::TopLevelWidgetConfig&)> AddWidgetFunc)
{
	if (!DownloadDialog) return;
	std::shared_ptr<GS::Widget> Widget = DownloadDialog->GetWidget();
	if (!Widget) return;

	AddWidgetFunc(Widget, UCTWeightsDownloadDialog::GetDefaultDialogConfig());
}
