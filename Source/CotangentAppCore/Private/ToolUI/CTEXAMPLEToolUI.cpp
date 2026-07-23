#include "ToolUI/CTEXAMPLEToolUI.h"
#include "Tools/CTEXAMPLETool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;

UClass* UCTEXAMPLEToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTEXAMPLETool>()->GetClass();
}

void UCTEXAMPLEToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTEXAMPLETool* Tool = Cast<UCTEXAMPLETool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTEXAMPLEToolSettings* ToolSettings = Tool->Settings;
	//UBrushBaseProperties* BrushProps = Tool->BrushProperties;

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Toggle", &ToolSettings->bToggle));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Parameter", &ToolSettings->Parameter, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0)));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
