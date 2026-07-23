#include "ToolUI/CTRuntimePixelPaintToolUI.h"
#include "Tools/CTRuntimePixelPaintTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIColorPicker.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;


UClass* UCTRuntimePixelPaintToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTRuntimePixelPaintTool>()->GetClass();
}


void UCTRuntimePixelPaintToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTRuntimePixelPaintTool* Tool = Cast<UCTRuntimePixelPaintTool>(BaseTool);
	if (!ensure(Tool)) return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTRuntimePixelPaintToolSettings* ToolSettings = Tool->Settings;

	settingsPanel->BeginSection("Color");

	settingsPanel->AddWidget(
		WidgetFactory::ColorPicker("Paint",
			[ToolSettings]() { return (Vector4f)ToolSettings->PaintColor; },
			[ToolSettings](Vector4f v) { ToolSettings->PaintColor = (FLinearColor)v; }));

	settingsPanel->AddWidget(
		WidgetFactory::ColorPicker("Erase",
			[ToolSettings]() { return (Vector4f)ToolSettings->EraseColor; },
			[ToolSettings](Vector4f v) { ToolSettings->EraseColor = (FLinearColor)v; }));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Stroke Alpha", &ToolSettings->Alpha, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0)));

	settingsPanel->BeginSection("Filters");

	settingsPanel->AddWidget(
		WidgetFactory::ToggleButtonSet("Mask", {
			{ "R", "Paint into the Red channel",   &ToolSettings->ChannelFilter.bRed },
			{ "G", "Paint into the Green channel", &ToolSettings->ChannelFilter.bGreen },
			{ "B", "Paint into the Blue channel",  &ToolSettings->ChannelFilter.bBlue },
			{ "A", "Paint into the Alpha channel", &ToolSettings->ChannelFilter.bAlpha },
		}));

	settingsPanel->BeginSection("Config");

	settingsPanel->AddWidget(WidgetFactory::Checkbox("Nearest Filter", &ToolSettings->bNearestFilter));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
