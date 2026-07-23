#include "ToolUI/CTAutoUVToolUI.h"
#include "Tools/CTAutoUVTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIEnumButtonSet.h"
#include "WidgetModel/GSUIToggleButtonSet.h"
#include "WidgetModel/GSUIWidgetFactory.h"
#include "WidgetModel/GSUIEnumSource.h"

using namespace GS;


UClass* UCTAutoUVToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTAutoUVTool>()->GetClass();
}


void UCTAutoUVToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTAutoUVTool* Tool = Cast<UCTAutoUVTool>(BaseTool);
	if (!ensure(Tool)) return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTAutoUVToolSettings* ToolSettings = Tool->Settings;
	UCTAutoUVTool_VisualizationOptions* Viz = Tool->VisualizationOptions;

	if (Tool->bHasUnsetUVs)
	{
		settingsPanel->AddWidget(
			WidgetFactory::Checkbox("Unset Only", &ToolSettings->bRegenerateUnsetOnly)
			.SetTooltip("Only regenerate UVs on triangles that currently have no UV assignment; existing UVs are preserved"));
	}

	settingsPanel->BeginSection("Island Generation");

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Patch Count", &ToolSettings->TargetPatchCount,
			Vector2i(10, 1000), Vector2i(1, 10000))
		.SetTooltip("Approximate number of initial mesh patches used to seed UV island generation"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Normal Weight", &ToolSettings->PatchNormalWeight,
			Vector2d(0.0, 5.0), Vector2d(0.0, 10.0))
		.SetTooltip("Weight given to surface normal alignment when growing patches; larger values prefer flatter patches"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Smooth Steps", &ToolSettings->SmoothingSteps,
			Vector2i(0, 25), Vector2i(0, 1000))
		.SetTooltip("Number of smoothing steps applied during UV flattening"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Smooth Alpha", &ToolSettings->SmoothingAlpha,
			Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
		.SetTooltip("Smoothing parameter; larger values smooth faster per step"));

	settingsPanel->BeginSection("Merging");

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Distortion", &ToolSettings->MergingDistortionThreshold,
			Vector2d(1.0, 2.0), Vector2d(1.0, 3.0))
		.SetTooltip("Threshold for stretching and distortion below which island merging is allowed"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Angle", &ToolSettings->MergingAngleThreshold,
			Vector2d(0.0, 90.0), Vector2d(0.0, 180.0))
		.SetTooltip("Threshold for the average face normal deviation below which island merging is allowed"));

	std::vector<GS::EnumSource::EnumValueText> VizModeValues = {
		{ (int)ECTAutoUVVisualizationMode::Shaded, "Shaded", "Show the mesh's original materials" },
		{ (int)ECTAutoUVVisualizationMode::UVs,    "UVs",    "Show a UV checkerboard material" },
	};

	settingsPanel->BeginSection("Visualization");

	settingsPanel->AddWidget(
		WidgetFactory::EnumButtonSet<ECTAutoUVVisualizationMode>(
			"Mode", &Viz->VisualizationMode, VizModeValues));

	settingsPanel->AddWidget(
		WidgetFactory::ToggleButtonSet("Overlays", {
			{ "Borders",      "Show mesh boundary edges",        &Viz->bShowBorders },
			{ "UV Seams",     "Show UV seam edges",              &Viz->bShowUVSeams },
			{ "Normal Seams", "Show normal-discontinuity edges", &Viz->bShowNormalSeams },
		}));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Density", &Viz->CheckerDensity,
			Vector2d(5.0, 250.0), Vector2d(1.0, 500.0))
		.SetTooltip("Number of UV-checker tiles across the [0,1] UV range"));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
