#include "ToolUI/CTRuntimeTexturePaintToolUI.h"
#include "Tools/CTRuntimeTexturePaintTool.h"
#include "ToolUI/ToolUIBuilder.h"
#include "ToolUI/CTStampPickerWidget.h"

#include "MeshScene/GSMaterial.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIColorPicker.h"
#include "WidgetModel/GSUIWidgetFactory.h"
#include "WidgetModel/GSUIEnumSource.h"

using namespace GS;


UClass* UCTRuntimeTexturePaintToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTRuntimeTexturePaintTool>()->GetClass();
}


void UCTRuntimeTexturePaintToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTRuntimeTexturePaintTool* Tool = Cast<UCTRuntimeTexturePaintTool>(BaseTool);
	if (!ensure(Tool)) return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTRuntimeTexturePaintToolSettings* ToolSettings = Tool->Settings;

	const int NumGSMaterials = Tool->GetNumSourceGSMaterials();
	if (NumGSMaterials > 1)
	{
		settingsPanel->BeginSection("Material");

		std::vector<GS::EnumSource::EnumValueText> MaterialValues;
		MaterialValues.reserve(NumGSMaterials);
		for (int i = 0; i < NumGSMaterials; ++i) {
			UGSMaterial* GSMat = Tool->SourceGSMaterials[i];
			FString DisplayName = (GSMat != nullptr)
				? GSMat->GetName()
				: FString::Printf(TEXT("Material %d"), i);
			MaterialValues.push_back({ i, std::string(TCHAR_TO_UTF8(*DisplayName)) });
		}

		TWeakObjectPtr<UCTRuntimeTexturePaintTool> WeakTool(Tool);
		settingsPanel->AddWidget(
			WidgetFactory::EnumDropDown("Active",
				[WeakTool]() {
					return WeakTool.IsValid() ? WeakTool->GetActiveSourceMaterialIndex() : 0;
				},
				[WeakTool](int Idx) {
					if (WeakTool.IsValid())
						WeakTool->SetActiveSourceMaterialIndex(Idx);
				},
				MaterialValues)
			.SetTooltip("Select which material slot's texture is painted by the brush"));
	}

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

	
	settingsPanel->BeginSection("Brush");

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Brush Size", &ToolSettings->BrushSize, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0)));
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Falloff", &ToolSettings->Falloff, Vector2i(0, 100), Vector2i(0, 100)));
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Flow", &ToolSettings->Flow, Vector2i(0, 100), Vector2i(0, 100)));
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Spacing", &ToolSettings->Spacing, Vector2i(0, 100), Vector2i(0, 100)));
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Lazyness", &ToolSettings->Lazyness, Vector2i(0, 100), Vector2i(0, 100)));

	std::vector<GS::EnumSource::EnumValueText> AreaTypeValues = {
		{ (int)ECTTexturePaintBrushAreaType::Connected, "Connected", "Paint on triangles connected to the cursor" },
		{ (int)ECTTexturePaintBrushAreaType::Volumetric, "Volumetric", "Paint on triangles inside a sphere around the cursor" }
	};
	settingsPanel->AddWidget(
		WidgetFactory::EnumButtonSet<ECTTexturePaintBrushAreaType>(
			"Area Type", &ToolSettings->AreaType, AreaTypeValues)
		.SetTooltip("Area Type controls how the Brush Area on the Mesh is computed")
		.SetHideLabel());

	settingsPanel->BeginSection("Stamp");

	TWeakObjectPtr<UCTRuntimeTexturePaintTool> ToolWeak(Tool);
	auto StampPicker = std::make_shared<CTStampPickerWidget>(
		[ToolWeak]() { return ToolWeak.IsValid() ? ToolWeak->GetStampManager() : nullptr; },
		[ToolWeak]() { return (ToolWeak.IsValid() && ToolWeak->Settings) ? ToolWeak->Settings->ActiveStampIndex : -1; },
		[ToolWeak](int Index) { if (ToolWeak.IsValid()) ToolWeak->SetActiveStampByIndex(Index); });
	settingsPanel->AddWidget(StampPicker);

	auto HasActiveStamp = [ToolSettings]() { return ToolSettings->ActiveStampIndex >= 0; };

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Rotation", &ToolSettings->Rotation, Vector2i(0, 360), Vector2i(0, 360), HasActiveStamp)
		.SetTooltip("Rotation angle applied to the stamp, in degrees")
		.SetHideIfDisabled());

	settingsPanel->AddWidget(
		WidgetFactory::ToggleButtonSet("StampToggles", {
			{ "Ignore Falloff", "Apply the stamp at full strength regardless of brush falloff",  &ToolSettings->bIgnoreFalloff },
			{ "Align To Stroke", "Rotate the stamp to align with the stroke direction",          &ToolSettings->bAlignToStroke },
		}, HasActiveStamp)
		.SetHideLabel()
		.SetHideIfDisabled());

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
