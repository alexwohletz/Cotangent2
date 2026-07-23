#include "ToolUI/ToolUIClasses.h"
#include "Tools/GSMeshAutoRepairTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIRealTextEntry.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIWidgetFactory.h"


using namespace GS;


void UGSMeshAutoRepairToolUI::Initialize(
	UGSMeshAutoRepairTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);

	UGSMeshAutoRepairToolSettings* Settings = Tool->Settings;

	settingsPanel->BeginSection("AutoRepair Options");

	settingsPanel->AddWidget(
		WidgetFactory::TextEntryDouble("Tolerance", &Settings->RepairTolerance, Vector2d(0.000001,100.0) ));

	settingsPanel->AddWidget(
		WidgetFactory::TextEntryDouble("Min Edge Len", &Settings->MinEdgeLength, Vector2d(0.0, 1000.0)));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Erosion Iters", &Settings->ErosionIterations, Vector2i(0, 10), Vector2i(0, 100)));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EMeshAutoRepairRemoveMode>("Remove Interior", &Settings->RemoveMode,
		{ {(int)EMeshAutoRepairRemoveMode::None, "None"},
		  {(int)EMeshAutoRepairRemoveMode::Interior, "Interior"},
		  {(int)EMeshAutoRepairRemoveMode::Occluded, "Occluded"} }));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Self-Union", &Settings->bApplySelfUnion));


	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
};