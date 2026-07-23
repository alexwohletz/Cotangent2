#include "ToolUI/CTStampBasedEditToolUI.h"
#include "Tools/CTStampBasedEditTool.h"
#include "ToolUI/ToolUIBuilder.h"
#include "AppUI/CTWeightsDownloadDialog.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIActionSource.h"
#include "WidgetModel/GSUIText.h"
#include "WidgetModel/GSUITextEntry.h"
#include "WidgetModel/GSUIPromptEntry.h"
#include "WidgetModel/GSUIWidgetFactory.h"

#include "HAL/PlatformTime.h"

using namespace GS;

UClass* UCTStampBasedEditToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTStampBasedEditTool>()->GetClass();
}

void UCTStampBasedEditToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTStampBasedEditTool* Tool = Cast<UCTStampBasedEditTool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTStampBasedEditToolSettings* ToolSettings = Tool->Settings;

	settingsPanel->BeginSection("Stamp");

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Radius", &ToolSettings->StampRadius, Vector2d(0.01, 0.4), Vector2d(0.01, 0.4))
		.SetTooltip("Radius of the stamp patch, as a fraction of the mesh's largest bbox axis"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Rotation", &ToolSettings->StampRotation, Vector2d(-180.0, 180.0), Vector2d(-180.0, 180.0))
		.SetTooltip("Rotation of the stamp around the surface normal, in degrees"));

	TWeakObjectPtr<UCTStampBasedEditTool> ToolWeak(Tool);

	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Capture", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->ApplyCapture();
		}).SetTooltip("Capture the texture under the stamp rectangle into the stamp preview"));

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

	// Generate button: dynamic label that animates "Generating." / ".." / "..." while a
	// diffusion request is in flight, and falls back to "Generate" otherwise. Disabled
	// until a Capture has been done and while a request is already running.
	{
		auto LabelStorage = std::make_shared<std::string>("Generate");
		auto LabelAccessor = std::make_shared<GS::TextAccessor>();
		LabelAccessor->Initialize([LabelStorage, ToolWeak]() -> const std::string& {
			UCTStampBasedEditTool* T = ToolWeak.Get();
			if (T && T->bSDEditInFlight) {
				const double Now = FPlatformTime::Seconds();
				const int Dots = ((int)(Now * 2.0)) % 3 + 1;	// 1..3 dots, ~2Hz
				LabelStorage->assign("Generating");
				LabelStorage->append(Dots, '.');
			} else if (*LabelStorage != "Generate") {
				LabelStorage->assign("Generate");
			}
			return *LabelStorage;
		});

		auto ActSrc = GS::ActionSource::MakeAction(
			[ToolWeak]() {
				if (ToolWeak.IsValid()) ToolWeak->ApplyEdit();
			},
			[ToolWeak]() {
				return ToolWeak.IsValid() && !ToolWeak->bSDEditInFlight && ToolWeak->bHaveCapture;
			});

		auto GenerateBtn = std::make_shared<GS::ActionButton>(LabelAccessor, ActSrc);
		settingsPanel->AddWidget(GS::WidgetBuilder<GS::ActionButton>(GenerateBtn)
			.SetTooltip("Run a diffusion image-to-image edit on the captured stamp using the prompt"));
	}

	settingsPanel->BeginSection("Apply");

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Blend Inner", &ToolSettings->BlendInnerRadius, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
		.SetTooltip("Inside this radius (fraction of stamp half-size) the blend is 100% generated image"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Falloff Width", &ToolSettings->BlendFalloffWidth, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
		.SetTooltip("Width of the smoothstep falloff past the inner radius; the blend reaches 100% captured image at InnerRadius + FalloffWidth"));

	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Apply Stamp", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->ApplyStamp();
		}, [ToolWeak]() {
			return ToolWeak.IsValid() && ToolWeak->bHaveCapture;
		}).SetTooltip("Composite the stamp preview onto the underlying mesh texture"));

	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Reset", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->Reset();
		}).SetTooltip("Discard the current capture and generated result; revert to the initial preview"));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);

	// Weights-download popup wired to UStableDiffusionCppSubsystem (auto-show on
	// Started/Progress, auto-hide on Completed/Failed; Cancel aborts the HTTP fetch
	// and lets the in-flight RequestImgEdit finish with bSuccess=false).
	DownloadDialog = UCTWeightsDownloadDialog::CreateStableDiffusionSubsystemDialog(this);
}


void UCTStampBasedEditToolUI::EnumerateAdditionalTopLevelWidgets(
	TFunctionRef<void(std::shared_ptr<GS::Widget>, const GS::TopLevelWidgetConfig&)> AddWidgetFunc)
{
	if (!DownloadDialog) return;
	std::shared_ptr<GS::Widget> Widget = DownloadDialog->GetWidget();
	if (!Widget) return;

	AddWidgetFunc(Widget, UCTWeightsDownloadDialog::GetDefaultDialogConfig());
}
