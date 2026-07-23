#include "ToolUI/ToolUIClasses.h"
#include "Tools/GSMeshBooleanTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;




void UGSMeshBooleanToolUI::Initialize(
	UGSMeshBooleanTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);
	
	UGSMeshBooleanToolProperties* RuntimeSettings = Tool->RuntimeProperties;
	UCSGMeshesToolProperties* CSGSettings = Tool->GetCSGProperties();

	settingsPanel->BeginSection("Boolean");

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EGSMeshBooleanOpType>("Operation", &RuntimeSettings->OperationType,
			{ {(int)EGSMeshBooleanOpType::DifferenceAB, "A-B"},
			  {(int)EGSMeshBooleanOpType::DifferenceBA, "B-A"},
			  {(int)EGSMeshBooleanOpType::Intersect, "Intersect"},
			  {(int)EGSMeshBooleanOpType::Union, "Union"} }) );

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Fix Holes", &CSGSettings->bTryFixHoles));
	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Collapse Edges", &CSGSettings->bTryCollapseEdges));

	settingsPanel->BeginSection("Display");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Show Boundaries", &CSGSettings->bShowNewBoundaries));
	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Show Subtracted", &CSGSettings->bShowSubtractedMesh));

	//settingsPanel->BeginSection("Materials");

	//settingsPanel->AddWidget(
	//	WidgetFactory::Checkbox("Ignore Tool Materials", &CSGSettings->bUseFirstMeshMaterials));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}