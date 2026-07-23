#include "ToolUI/CTSectionToolUI.h"
#include "Tools/CTSectionTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;

UClass* UCTSectionToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTSectionTool>()->GetClass();
}

void UCTSectionToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTSectionTool* Tool = Cast<UCTSectionTool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTSectionToolSettings* ToolSettings = Tool->Settings;

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Decimals", &ToolSettings->NumDecimals, Vector2i(0, 5), Vector2i(0,5)));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Show Holes", &ToolSettings->bShowHoles));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Show Gizmo", &ToolSettings->bShowGizmo));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
