#include "ToolUI/CTCompareMeshesToolUI.h"
#include "Tools/CTCompareMeshesTool.h"
#include "ToolUI/ToolUIBuilder.h"
#include "MeshScene/DynamicMeshSO.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUITextView.h"
#include "WidgetModel/GSUIToggleButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;

UClass* UCTCompareMeshesToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTCompareMeshesTool>()->GetClass();
}

void UCTCompareMeshesToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTCompareMeshesTool* Tool = Cast<UCTCompareMeshesTool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTCompareMeshesToolSettings* ToolSettings = Tool->Settings;

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTCompareMeshToolPreset>("Preset", &ToolSettings->Preset,
			{ {(int)ECTCompareMeshToolPreset::Custom, "(None)"},
			  {(int)ECTCompareMeshToolPreset::Original, "Original"},
			  {(int)ECTCompareMeshToolPreset::Reference, "Reference"},
			  {(int)ECTCompareMeshToolPreset::Added, "Added"},
			  {(int)ECTCompareMeshToolPreset::Removed, "Removed"},
			  {(int)ECTCompareMeshToolPreset::Deltas, "Deltas"}
			})
	);


	settingsPanel->BeginSection("Source Mesh");

	settingsPanel->AddWidget(
		WidgetFactory::TextView("Mesh:", [Tool]() { return Tool->GetTarget()->GetNameStdString(); }, false)
			.SetHideLabel(false)
	);
	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTCompareMeshToolDisplayMode>("Display", &ToolSettings->ShowA,
			{ {(int)ECTCompareMeshToolDisplayMode::Visible, "Visible"},
			  {(int)ECTCompareMeshToolDisplayMode::Hidden, "Hidden"},
			  {(int)ECTCompareMeshToolDisplayMode::Transparent, "Transparent"}
			})
	);

	settingsPanel->AddWidgetRow(
		WidgetFactory::ToggleButton("Added", &ToolSettings->bShowAdded)
			.SetHideIfDisabled().SetTooltip("Show Added volume"),
		WidgetFactory::ToggleButton("Removed", &ToolSettings->bShowRemoved)
			.SetHideIfDisabled().SetTooltip("Show Removed volume")
	);


	settingsPanel->BeginSection("Reference Mesh");

	settingsPanel->AddWidget(
		WidgetFactory::TextView("Mesh:", [Tool]() { return Tool->GetReference()->GetNameStdString(); }, false)
			.SetHideLabel(false)
	);
	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTCompareMeshToolDisplayMode>("Display", &ToolSettings->ShowB,
			{ {(int)ECTCompareMeshToolDisplayMode::Visible, "Visible"},
			  {(int)ECTCompareMeshToolDisplayMode::Hidden, "Hidden"},
			  {(int)ECTCompareMeshToolDisplayMode::Transparent, "Transparent"}
			})
	);


	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
