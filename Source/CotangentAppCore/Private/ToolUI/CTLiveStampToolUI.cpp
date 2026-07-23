#include "ToolUI/CTLiveStampToolUI.h"
#include "Tools/CTLiveStampTool.h"
#include "ToolUI/ToolUIBuilder.h"
#include "ToolUI/CTStampPickerWidget.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;

UClass* UCTLiveStampToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTLiveStampTool>()->GetClass();
}

void UCTLiveStampToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTLiveStampTool* Tool = Cast<UCTLiveStampTool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTLiveStampToolSettings* ToolSettings = Tool->Settings;

	settingsPanel->BeginSection("Stamp");

	TWeakObjectPtr<UCTLiveStampTool> ToolWeak(Tool);
	auto StampPicker = std::make_shared<CTStampPickerWidget>(
		[ToolWeak]() { return ToolWeak.IsValid() ? ToolWeak->GetStampManager() : nullptr; },
		[ToolWeak]() { return (ToolWeak.IsValid() && ToolWeak->Settings) ? ToolWeak->Settings->ActiveStampIndex : -1; },
		[ToolWeak](int Index) { if (ToolWeak.IsValid()) ToolWeak->SetActiveStampByIndex(Index); });
	settingsPanel->AddWidget(StampPicker);

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Radius", &ToolSettings->StampRadius, Vector2d(1.0, 1000.0), Vector2d(1.0, 1000.0))
		.SetTooltip("Radius of the stamp patch on the mesh, in world units"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Rotation", &ToolSettings->StampRotation, Vector2d(-180.0, 180.0), Vector2d(-180.0, 180.0))
		.SetTooltip("Rotation of the stamp around the surface normal, in degrees"));

	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Apply Stamp", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->ApplyActiveStamp();
		}).SetTooltip("Composite the active stamp into the texture at the current ROI"));

	settingsPanel->BeginSection("Debug");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Show Center", &ToolSettings->bShowCenter));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
