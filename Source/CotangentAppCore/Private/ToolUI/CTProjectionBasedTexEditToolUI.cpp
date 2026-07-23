#include "ToolUI/CTProjectionBasedTexEditToolUI.h"
#include "Tools/CTProjectionBasedTexEditTool.h"
#include "ToolUI/ToolUIBuilder.h"
#include "AppUI/CTWeightsDownloadDialog.h"
#include "Util/UIUtils.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIActionSource.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIText.h"
#include "WidgetModel/GSUITextEntry.h"
#include "WidgetModel/GSUIPromptEntry.h"
#include "WidgetModel/GSUIWidgetFactory.h"

#include "HAL/PlatformTime.h"

using namespace GS;

UClass* UCTProjectionBasedTexEditToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTProjectionBasedTexEditTool>()->GetClass();
}

void UCTProjectionBasedTexEditToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTProjectionBasedTexEditTool* Tool = Cast<UCTProjectionBasedTexEditTool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTProjectionBasedTexEditToolSettings* ToolSettings = Tool->Settings;
	TWeakObjectPtr<UCTProjectionBasedTexEditTool> ToolWeak(Tool);

	settingsPanel->BeginSection("Capture");

	{
		// Fixed resolution choices. InlineEnumSource maps these arbitrary values
		// (not sequential indices) to/from the int CaptureResolution field directly.
		std::vector<GS::EnumSource::EnumValueText> ResolutionValues = {
			{ 512,  "512" },
			{ 1024, "1024" },
			{ 2048, "2048" },
		};
		settingsPanel->AddWidget(
			WidgetFactory::EnumDropDown("Resolution",
				[ToolSettings]() { return ToolSettings->CaptureResolution; },
				[ToolSettings](int V) { ToolSettings->CaptureResolution = V; },
				ResolutionValues)
			.SetTooltip("Longest edge of the captured stamp image, in pixels. The other edge follows the drag-rect aspect ratio."));
	}

	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Capture", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->ApplyCapture();
		}, [ToolWeak]() {
			return ToolWeak.IsValid() && ToolWeak->bHaveRect;
		}).SetTooltip("Raycast through each pixel of the drag rectangle to capture the visible texture into the stamp"));

	settingsPanel->BeginSection("Prompt");

	settingsPanel->AddWidget(
		WidgetFactory::PromptEntry("Prompt",
			[ToolSettings]() {
				return std::string(TCHAR_TO_UTF8(*ToolSettings->PromptText));
			},
			[ToolSettings](std::string newString) {
				ToolSettings->PromptText = FString(UTF8_TO_TCHAR(newString.c_str()));
			})
			.SetHideLabel()
			.SetTooltip("Text prompt for the diffusion image edit"));

	// Generate button: dynamic label that animates "Generating." / ".." / "..." plus an
	// orange pulse while a diffusion request is in flight (shared with the Feature Eraser
	// tool via GS::UIAnim), and falls back to "Generate" otherwise. Disabled until a
	// Capture has been done and while a request is already running.
	{
		auto IsBusy = [ToolWeak]() { return ToolWeak.IsValid() && ToolWeak->bEditInFlight; };

		auto LabelAccessor = GS::UIAnim::MakeBusyLabel("Generate", "Generating", IsBusy);

		auto ActSrc = GS::ActionSource::MakeAction(
			[ToolWeak]() {
				if (ToolWeak.IsValid()) ToolWeak->ApplyEdit();
			},
			[ToolWeak]() {
				return ToolWeak.IsValid() && !ToolWeak->bEditInFlight && ToolWeak->bHaveCapture;
			});

		auto GenerateBtn = std::make_shared<GS::ActionButton>(LabelAccessor, ActSrc);
		GenerateBtn->SetTintColorAccessor(GS::UIAnim::MakeBusyPulseTint(IsBusy));
		settingsPanel->AddWidget(GS::WidgetBuilder<GS::ActionButton>(GenerateBtn)
			.SetTooltip("Run a diffusion image-to-image edit on the captured rect using the prompt"));
	}

	// Remove Background: RMBG-1.4 pass over the generation result. Only enabled once a
	// Generate has produced a result and while no async op is running. Same animated-
	// label + pulse polish as Generate so its in-flight state reads consistently.
	{
		auto IsBusy = [ToolWeak]() { return ToolWeak.IsValid() && ToolWeak->bRemoveBgInFlight; };

		auto LabelAccessor = GS::UIAnim::MakeBusyLabel("Remove Background", "Removing", IsBusy);

		auto ActSrc = GS::ActionSource::MakeAction(
			[ToolWeak]() {
				if (ToolWeak.IsValid()) ToolWeak->RemoveGeneratedBackground();
			},
			[ToolWeak]() {
				UCTProjectionBasedTexEditTool* T = ToolWeak.Get();
				return T && !T->bEditInFlight && !T->bRemoveBgInFlight
					&& T->GeneratedImage.SizeX > 0 && T->GeneratedImage.SizeY > 0;
			});

		auto RemoveBgBtn = std::make_shared<GS::ActionButton>(LabelAccessor, ActSrc);
		RemoveBgBtn->SetTintColorAccessor(GS::UIAnim::MakeBusyPulseTint(IsBusy));
		settingsPanel->AddWidget(GS::WidgetBuilder<GS::ActionButton>(RemoveBgBtn)
			.SetTooltip("Key out the background of the generated image with RMBG-1.4 (model downloads on first use). Background pixels become transparent and are skipped when painting."));
	}

	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Reset", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->Reset();
		}).SetTooltip("Discard the current capture / paint cache so you can draw a new rectangle. Painted strokes stay on the texture (use Undo to revert them)."));

	settingsPanel->BeginSection("Brush");

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Radius", &ToolSettings->BrushRadiusPx,
			Vector2i(1, 200), Vector2i(1, 500))
			.SetTooltip("Brush radius in viewport pixels"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Falloff", &ToolSettings->BrushFalloff,
			Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
			.SetTooltip("0 = hard disk, 1 = fully smooth falloff from center to edge"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Opacity", &ToolSettings->BrushOpacity,
			Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
			.SetTooltip("Saturating per-stroke alpha cap. Shift+drag erases."));

	settingsPanel->BeginSection("Preview");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Show Preview", &ToolSettings->bShowPreview)
			.SetTooltip("Overlay the captured/generated stamp on the captured rect ('V' hotkey)"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Opacity", &ToolSettings->PreviewOpacity,
			Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
			.SetTooltip("Opacity of the captured-stamp HUD overlay"));

	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Recall Camera", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->RecallCapturedCamera();
		}, [ToolWeak]() {
			return ToolWeak.IsValid() && ToolWeak->bHaveCapture;
		}).SetTooltip("Move the viewport camera back to where it was when Capture ran"));

	settingsPanel->BeginSection("Editing Model");

	{
		// Lambda-form EnumDropDown: ECTImgEditSource isn't UENUM, so we read/write the
		// tool's EditSource field via casts rather than binding directly to a UPROPERTY.
		// Each entry maps inside ApplyEdit() to the appropriate subsystem (local SD or
		// remote Fal). Order matches the enum declaration to keep the dropdown stable.
		std::vector<GS::EnumSource::EnumValueText> SourceValues = {
			{ (int)ECTImgEditSource::SD_FluxKlein4B,        "Local: Flux Klein 4B" },
			{ (int)ECTImgEditSource::SD_FluxKontextDev,     "Local: Flux Kontext Dev" },
			{ (int)ECTImgEditSource::Fal_NanoBananaProEdit, "Fal.AI: NanoBanana Pro" },
			{ (int)ECTImgEditSource::Fal_NanoBanana2Edit,   "Fal.AI: NanoBanana 2" },
		};
		settingsPanel->AddWidget(
			WidgetFactory::EnumDropDown("Source",
				[ToolWeak]() {
					return ToolWeak.IsValid()
						? (int)ToolWeak->EditSource
						: (int)ECTImgEditSource::SD_FluxKlein4B;
				},
				[ToolWeak](int Idx) {
					if (ToolWeak.IsValid()) ToolWeak->EditSource = (ECTImgEditSource)Idx;
				},
				SourceValues)
			.SetHideLabel()
			.SetTooltip("Backend that runs Generate. SD entries are local (weights download on demand); Fal entries are hosted on fal.ai and require an API key configured in app settings."));
	}

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);

	// Weights-download popup wired to UStableDiffusionCppSubsystem (auto-show on
	// Started/Progress, auto-hide on Completed/Failed; Cancel aborts the HTTP fetch
	// and lets the in-flight RequestImgEdit finish with bSuccess=false).
	DownloadDialog = UCTWeightsDownloadDialog::CreateStableDiffusionSubsystemDialog(this);
}


void UCTProjectionBasedTexEditToolUI::EnumerateAdditionalTopLevelWidgets(
	TFunctionRef<void(std::shared_ptr<GS::Widget>, const GS::TopLevelWidgetConfig&)> AddWidgetFunc)
{
	if (!DownloadDialog) return;
	std::shared_ptr<GS::Widget> Widget = DownloadDialog->GetWidget();
	if (!Widget) return;

	AddWidgetFunc(Widget, UCTWeightsDownloadDialog::GetDefaultDialogConfig());
}
