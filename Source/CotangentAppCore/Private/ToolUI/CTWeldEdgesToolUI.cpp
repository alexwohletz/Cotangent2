#include "ToolUI/CTWeldEdgesToolUI.h"
#include "Tools/CTWeldEdgesTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;

UClass* UCTWeldEdgesToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTWeldEdgesTool>()->GetClass();
}

void UCTWeldEdgesToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTWeldEdgesTool* Tool = Cast<UCTWeldEdgesTool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTWeldEdgesToolSettings* ToolSettings = Tool->Settings;

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Fix T-Junctions", &ToolSettings->bResolveTJunctions));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Conservative", &ToolSettings->bOnlyUnique));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("TolScale", &ToolSettings->ToleranceScale, GS::Vector2i(1,25), GS::Vector2i(1,25)));

	//settingsPanel->AddWidget(
	//	WidgetFactory::SliderFloat("Parameter", &ToolSettings->Parameter, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0)));


	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
