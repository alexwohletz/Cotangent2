#include "ToolUI/CTTextureUtilityToolUI.h"
#include "Tools/CTTextureUtilityTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIColorPicker.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUITextView.h"
#include "WidgetModel/GSUIWidgetFactory.h"
#include "WidgetModel/GSUIEnumSource.h"

#include <string>

using namespace GS;


UClass* UCTTextureUtilityToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTTextureUtilityTool>()->GetClass();
}


void UCTTextureUtilityToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTTextureUtilityTool* Tool = Cast<UCTTextureUtilityTool>(BaseTool);
	if (!ensure(Tool)) return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTTextureUtilityToolSettings* ToolSettings = Tool->Settings;

	// Size dropdowns store the actual pixel size as the int value, so the tool reads
	// Expand/ResizeTextureSize directly without an index-to-size lookup.
	auto IsExpand = [ToolSettings]() { return ToolSettings->Operation == ECTTextureUtilityOperation::Expand; };
	auto IsResize = [ToolSettings]() { return ToolSettings->Operation == ECTTextureUtilityOperation::Resize; };
	auto IsClear  = [ToolSettings]() { return ToolSettings->Operation == ECTTextureUtilityOperation::Clear; };
	// Clear and Set Alpha both expose the alpha slider; only Clear exposes the color picker.
	auto IsClearOrSetAlpha = [ToolSettings]() {
		return ToolSettings->Operation == ECTTextureUtilityOperation::Clear
			|| ToolSettings->Operation == ECTTextureUtilityOperation::SetAlpha;
	};

	settingsPanel->BeginSection("Texture");

	// Live read of the tool's current BaseColor size so the label tracks the texture as it changes
	// (after Apply, or when undo/redo resizes it underneath the tool - see UCTTextureUtilityTool::OnTick).
	settingsPanel->AddWidget(
		WidgetFactory::TextView("Current", [Tool]() {
			return (Tool->CurrentTextureWidth > 0)
				? (std::to_string(Tool->CurrentTextureWidth) + " x " + std::to_string(Tool->CurrentTextureHeight))
				: std::string("(none)");
		}));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTTextureUtilityOperation>("Operation", &ToolSettings->Operation,
			{ {(int)ECTTextureUtilityOperation::Expand,   "Expand",    "Enlarge the texture canvas: keep existing pixels in place and scale UVs into the lower-left of a larger texture"},
			  {(int)ECTTextureUtilityOperation::Resize,   "Resize",    "Resample the whole texture to a new resolution. UVs are left unchanged"},
			  {(int)ECTTextureUtilityOperation::Clear,    "Clear",     "Flood-fill the entire texture with the chosen color and alpha"},
			  {(int)ECTTextureUtilityOperation::SetAlpha, "Set Alpha", "Overwrite only the alpha channel of every texel, leaving RGB intact"} })
		.SetTooltip("Choose how the active material's BaseColor texture is changed when Apply is pressed."));

	// Expand size dropdown. Backed by a dynamic EnumSource that reads Tool->ExpandSizes live every
	// frame, so its option list follows the current texture size (which OnTick keeps in sync with
	// undo/redo) without rebuilding the panel. The list is empty when already at the maximum size.
	{
		auto ExpandEnumSrc = std::make_shared<GS::EnumSource>();
		ExpandEnumSrc->Initialize(
			[Tool, ToolSettings]() -> int {
				const int32 Idx = Tool->ExpandSizes.IndexOfByKey(ToolSettings->ExpandTextureSize);
				return (Idx == INDEX_NONE) ? 0 : Idx;
			},
			[Tool, ToolSettings](int Index) {
				if (Tool->ExpandSizes.IsValidIndex(Index))
					ToolSettings->ExpandTextureSize = Tool->ExpandSizes[Index];
			},
			[Tool]() -> int { return Tool->ExpandSizes.Num(); },
			[Tool](int Index) -> GS::EnumSource::EnumValueText {
				if (!Tool->ExpandSizes.IsValidIndex(Index))
					return GS::EnumSource::EnumValueText{ 0, std::string(), std::string() };
				const int32 S = Tool->ExpandSizes[Index];
				return GS::EnumSource::EnumValueText{ S, std::to_string(S), std::string() };
			});

		auto ExpandSizeWidget = std::make_shared<GS::EnumComboSelector>("Target Size", ExpandEnumSrc);
		ExpandSizeWidget->SetIsVisibleAccessor(IsExpand);
		ExpandSizeWidget->SetTooltip("New (larger) texture size. Existing pixels are copied into the lower-left corner; UVs are scaled so they continue to reference the same texels.");
		settingsPanel->AddWidget(ExpandSizeWidget);
	}

	// Resize size dropdown. The full standard list never changes with the current size, so this one
	// is a plain (static) dropdown bound straight to ResizeTextureSize. Visible for Resize.
	std::vector<GS::EnumSource::EnumValueText> ResizeOptions;
	ResizeOptions.reserve(Tool->ResizeSizes.Num());
	for (int32 S : Tool->ResizeSizes) {
		ResizeOptions.push_back({ S, std::to_string(S), std::string() });
	}
	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown("Target Size",
			[ToolSettings]() { return ToolSettings->ResizeTextureSize; },
			[ToolSettings](int V) { ToolSettings->ResizeTextureSize = V; },
			ResizeOptions)
		.SetIsVisibleAccessor(IsResize)
		.SetTooltip("Resample the whole texture to this resolution. UVs are unchanged."));

	// Fill controls for Clear / Set Alpha. The whole section collapses (no visible rows) for the
	// Expand/Resize operations. Color picker is Clear-only; the alpha slider serves both.
	settingsPanel->BeginSection("Fill");

	settingsPanel->AddWidget(
		WidgetFactory::ColorPicker("Fill Color",
			[ToolSettings]() { return (Vector4f)ToolSettings->FillColor; },
			[ToolSettings](Vector4f v) { ToolSettings->FillColor = (FLinearColor)v; })
		.SetIsVisibleAccessor(IsClear)
		.SetTooltip("RGB color the Clear operation fills the texture with. The fill's alpha comes from the Fill Alpha slider."));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Fill Alpha", &ToolSettings->FillAlpha, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
		.SetIsVisibleAccessor(IsClearOrSetAlpha)
		.SetTooltip("Alpha value written by Clear (full RGBA fill) and Set Alpha (alpha channel only)."));

	// AutoUV-unset only matters for Expand (it packs generated UVs into the new region), and only
	// when the mesh actually has triangles missing UVs.
	if (Tool->bHasUnsetUVs) {
		settingsPanel->BeginSection("UVs");
		settingsPanel->AddWidget(
			WidgetFactory::Checkbox("Auto UV Unset", &ToolSettings->bAutoUVUnsetTriangles)
			.SetIsVisibleAccessor(IsExpand)
			.SetTooltip("Auto-generate UVs for triangles with no UV assignment, then pack them into the newly-allocated (right-strip) region of the expanded texture."));
	}

	// Dedicated (unlabeled) section for the action so it isn't grouped under the section above:
	// a divider, then the Apply button that immediately edits the model and records an undo entry.
	settingsPanel->BeginSection("");
	settingsPanel->AddSeparator();
	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Apply",
			[Tool]() { Tool->ApplyTextureOperation(); },
			[Tool]() { return Tool->CanApply(); })
		.SetTooltip("Apply the selected operation to the mesh's texture (and UVs, for Expand). Updates the model immediately and can be undone."));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
