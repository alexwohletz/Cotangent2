#include "ToolUI/CTSplitMeshesToolUI.h"
#include "Tools/CTSplitMeshesTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;

UClass* UCTSplitMeshesToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTSplitMeshesTool>()->GetClass();
}

void UCTSplitMeshesToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTSplitMeshesTool* Tool = Cast<UCTSplitMeshesTool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTSplitMeshesToolSettings* ToolSettings = Tool->Settings;

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTSplitMeshesMode>("Split By", &ToolSettings->SplitMode,
			{ {(int)ECTSplitMeshesMode::ByComponent, "Connected"},
			  {(int)ECTSplitMeshesMode::ByGroup, "Group"} 
			}));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTSplitMeshesNewPivots>("New Pivots", &ToolSettings->PivotMode,
			{ {(int)ECTSplitMeshesNewPivots::FromSource, "From Source"},
			  {(int)ECTSplitMeshesNewPivots::Center, "Part Center"},
			  {(int)ECTSplitMeshesNewPivots::Base, "Part Base"}
			}));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Delete Inputs", &ToolSettings->bDeleteExisting));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
