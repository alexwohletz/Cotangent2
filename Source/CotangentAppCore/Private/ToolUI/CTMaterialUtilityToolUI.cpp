#include "ToolUI/CTMaterialUtilityToolUI.h"
#include "Tools/CTMaterialUtilityTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIColorPicker.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUITextView.h"
#include "WidgetModel/GSUIWidgetFactory.h"
#include "WidgetModel/GSUIEnumSource.h"

#include <string>

using namespace GS;


UClass* UCTMaterialUtilityToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTMaterialUtilityTool>()->GetClass();
}


void UCTMaterialUtilityToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTMaterialUtilityTool* Tool = Cast<UCTMaterialUtilityTool>(BaseTool);
	if (!ensure(Tool)) return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTMaterialUtilityToolSettings* ToolSettings = Tool->Settings;

	auto IsCreateNew = [ToolSettings]() {
		return ToolSettings->Operation == ECTMaterialUtilityOperation::CreateNew;
	};
	// Base-color controls (color/alpha/resolution) only apply to a Create New + Base Color material.
	auto IsBaseColor = [ToolSettings]() {
		return ToolSettings->Operation == ECTMaterialUtilityOperation::CreateNew
			&& ToolSettings->NewMaterialType == ECTNewMaterialType::BaseColor;
	};

	settingsPanel->BeginSection("Material");

	// Live summary of the object's existing material so the user can see Apply will replace it.
	settingsPanel->AddWidget(
		WidgetFactory::TextView("Current", [Tool]() -> std::string {
			if (!Tool->bHasMaterialSet) return std::string("(none)");
			if (Tool->CurrentTextureWidth > 0)
				return std::to_string(Tool->CurrentTextureWidth) + " x " + std::to_string(Tool->CurrentTextureHeight);
			return std::string("(no texture)");
		}));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTMaterialUtilityOperation>("Operation", &ToolSettings->Operation,
			{ {(int)ECTMaterialUtilityOperation::CreateNew, "Create New", "Create a new material and assign it to the selected object"} })
		.SetTooltip("Choose what the tool does when Apply is pressed."));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTNewMaterialType>("Type", &ToolSettings->NewMaterialType,
			{ {(int)ECTNewMaterialType::BaseColor, "Base Color", "A base-color (albedo) material backed by a flat-filled texture"} })
		.SetIsVisibleAccessor(IsCreateNew)
		.SetTooltip("Kind of material to create."));

	// Color picker drives the new texture's RGB; the picker's own alpha is ignored (see Alpha slider).
	settingsPanel->AddWidget(
		WidgetFactory::ColorPicker("Base Color",
			[ToolSettings]() { return (Vector4f)ToolSettings->BaseColorRGB; },
			[ToolSettings](Vector4f v) { ToolSettings->BaseColorRGB = (FLinearColor)v; })
		.SetIsVisibleAccessor(IsBaseColor)
		.SetTooltip("RGB color the new BaseColor texture is filled with. Alpha is set separately by the Alpha slider."));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Alpha", &ToolSettings->BaseColorAlpha, Vector2i(0, 255), Vector2i(0, 255))
		.SetIsVisibleAccessor(IsBaseColor)
		.SetTooltip("Alpha value [0,255] written into every texel of the new BaseColor texture."));

	// Static resolution dropdown bound straight to TextureSize; the standard list never changes.
	std::vector<GS::EnumSource::EnumValueText> ResOptions;
	ResOptions.reserve(Tool->ResolutionSizes.Num());
	for (int32 S : Tool->ResolutionSizes) {
		ResOptions.push_back({ S, std::to_string(S), std::string() });
	}
	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown("Resolution",
			[ToolSettings]() { return ToolSettings->TextureSize; },
			[ToolSettings](int V) { ToolSettings->TextureSize = V; },
			ResOptions)
		.SetIsVisibleAccessor(IsBaseColor)
		.SetTooltip("Square pixel size of the new BaseColor texture."));

	// Dedicated (unlabeled) section for the action: a divider, then the Apply button that immediately
	// creates the material and records an undo entry.
	settingsPanel->BeginSection("");
	settingsPanel->AddSeparator();
	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Apply",
			[Tool]() { Tool->ApplyMaterialOperation(); },
			[Tool]() { return Tool->CanApply(); })
		.SetTooltip("Create the configured material and assign it to the selected object. Updates the model immediately and can be undone."));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
