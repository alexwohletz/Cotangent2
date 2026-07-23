#include "ToolUI/CTCombineMeshesToolUI.h"
#include "Tools/CTCombineMeshesTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;

UClass* UCTCombineMeshesToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTCombineMeshesTool>()->GetClass();
}

void UCTCombineMeshesToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTCombineMeshesTool* Tool = Cast<UCTCombineMeshesTool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTCombineMeshesToolSettings* ToolSettings = Tool->Settings;

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Delete Inputs", &ToolSettings->bDeleteExisting));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
