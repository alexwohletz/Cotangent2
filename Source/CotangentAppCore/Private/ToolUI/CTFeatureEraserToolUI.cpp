// Copyright Gradientspace Corp. All Rights Reserved.
#include "ToolUI/CTFeatureEraserToolUI.h"
#include "Tools/CTFeatureEraserTool.h"
#include "ToolUI/ToolUIBuilder.h"
#include "AppUI/CTWeightsDownloadDialog.h"
#include "Util/UIUtils.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIActionSource.h"
#include "WidgetModel/GSUIText.h"
#include "WidgetModel/GSUIPromptEntry.h"
#include "WidgetModel/GSUIWidgetFactory.h"

#include "HAL/PlatformTime.h"

using namespace GS;


UClass* UCTFeatureEraserToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTFeatureEraserTool>()->GetClass();
}


void UCTFeatureEraserToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTFeatureEraserTool* Tool = Cast<UCTFeatureEraserTool>(BaseTool);
	if (!ensure(Tool)) return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTFeatureEraserToolSettings* ToolSettings = Tool->Settings;

	TWeakObjectPtr<UCTFeatureEraserTool> ToolWeak(Tool);

	settingsPanel->BeginSection("Selection");

	// Grow/Shrink the erased region by one triangle ring. Each runs an automatic selection-optimize
	// pass before the preview is recomputed (see UCTFeatureEraserTool::GrowShrinkWorkingSelection).
	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Grow", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->GrowSelection();
		}).SetTooltip("Grow the erased region outward by one ring of triangles, then auto-optimize the selection border"),
		WidgetFactory::ActionButton("Shrink", [ToolWeak]() {
			if (ToolWeak.IsValid()) ToolWeak->ShrinkSelection();
		}).SetTooltip("Shrink the erased region inward by one ring of triangles, then auto-optimize the selection border"));

	settingsPanel->BeginSection("Hole Fill");

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Smoothness", &ToolSettings->FillSmoothness,
			Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
		.SetTooltip("Smoothness of the hole-fill surface; larger values produce a flatter, smoother patch"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Density", &ToolSettings->FillDensity,
			Vector2d(0.25, 4.0), Vector2d(0.25, 4.0))
		.SetTooltip("Density of the hole-fill triangulation; larger values produce a finer fill mesh"));

	settingsPanel->BeginSection("UV Island");

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Normal Smooth", &ToolSettings->NormalSmoothingRounds,
			Vector2i(0, 25), Vector2i(0, 50))
		.SetTooltip("Number of normal-smoothing rounds applied before exponential-map UV flattening"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("UV Density", &ToolSettings->UVDensityScale,
			Vector2d(0.1, 4.0), Vector2d(0.1, 4.0))
		.SetTooltip("Extra multiplier on the matched UV density of the new island, relative to the existing UVs"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Margin", &ToolSettings->IslandMargin,
			Vector2d(0.0, 0.1), Vector2d(0.0, 0.25))
		.SetTooltip("Gap, in UV units, left between the existing UV islands and the newly placed island"));

	settingsPanel->BeginSection("Infill");

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTFeatureEraserInfillModel>("Model", &ToolSettings->InfillModel,
			{ {(int)ECTFeatureEraserInfillModel::SD2,           "Local: SD2"},
			  {(int)ECTFeatureEraserInfillModel::Flux,          "Local: Flux Fill"},
			  {(int)ECTFeatureEraserInfillModel::LocalKlein,    "Local: Klein 4B"},
			  {(int)ECTFeatureEraserInfillModel::FalQwen,       "Fal.AI: Qwen Inpaint"},
			  {(int)ECTFeatureEraserInfillModel::FalNanoBanana, "Fal.AI: Nano Banana 2"},
			  {(int)ECTFeatureEraserInfillModel::FalBria,       "Fal.AI: Bria GenFill"},
			  {(int)ECTFeatureEraserInfillModel::FalFluxProFill,"Fal.AI: Flux Pro Fill"} })
		.SetTooltip("Inpaint model. Local SD2 is commercially usable and prompt-driven (CFG 7.5); local Flux Fill is higher quality but NON-COMMERCIAL (FLUX.1-dev license); local Klein 4B is a fast commercially-usable (Apache-2.0) mask-free image edit like Nano Banana, run locally. Fal.AI Qwen, Bria GenFill and Flux Pro Fill run remotely as masked inpaints. Fal.AI Nano Banana 2 is a mask-free image edit: the fill region is painted orange and the model is asked to erase it (ignores the prompt below). All Fal.AI options require an API key set in app settings."));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Context", &ToolSettings->ContextRadiusScale,
			Vector2d(1.25, 8.0), Vector2d(1.25, 8.0))
		.SetTooltip("Radius of surrounding texture captured for inpainting, as a multiple of the fill region's geodesic radius"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Mask Grow", &ToolSettings->MaskExpansion,
			Vector2i(0, 32), Vector2i(0, 32))
		.SetTooltip("Pixels by which the inpaint mask is expanded past the fill region, so the generated fill blends into the surrounding texture"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Bleed", &ToolSettings->TextureBleedDistance,
			Vector2i(0, 64), Vector2i(0, 128))
		.SetTooltip("Distance (in working-image pixels) over which the generated fill is bled outward into the surrounding kept triangles — including those in other UV islands — so the texture transitions smoothly at the fill boundary instead of meeting the original texture with a hard seam. 0 disables."));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Tone Match", &ToolSettings->bToneMatchInfill)
		.SetTooltip("Match the generated fill to the surrounding texture. The model (especially mask-free Nano Banana) re-exposes and white-balances the whole image, so its fill comes back lighter/shifted; this matches each channel's mean and spread from the unchanged context pixels and remaps the fill so it blends in"));

	settingsPanel->AddWidget(
		WidgetFactory::PromptEntry("Prompt",
			[ToolSettings]() {
				return std::string(TCHAR_TO_UTF8(*ToolSettings->PromptText));
			},
			[ToolSettings](std::string newString) {
				ToolSettings->PromptText = FString(UTF8_TO_TCHAR(newString.c_str()));
			})
			.SetHideLabel()
			.SetTooltip("Optional text prompt guiding the diffusion inpaint of the fill region"));

	// Generate button: animated "Generating." label + orange pulse while a request is in
	// flight (shared with the AI Project Edit tool via GS::UIAnim), disabled then.
	{
		auto IsBusy = [ToolWeak]() { return ToolWeak.IsValid() && ToolWeak->bSDInfillInFlight; };

		auto LabelAccessor = GS::UIAnim::MakeBusyLabel("Generate Infill", "Generating", IsBusy);

		auto ActSrc = GS::ActionSource::MakeAction(
			[ToolWeak]() {
				if (ToolWeak.IsValid()) ToolWeak->GenerateInfill();
			},
			[ToolWeak]() {
				return ToolWeak.IsValid() && !ToolWeak->bSDInfillInFlight;
			});

		auto GenerateBtn = std::make_shared<GS::ActionButton>(LabelAccessor, ActSrc);
		GenerateBtn->SetTintColorAccessor(GS::UIAnim::MakeBusyPulseTint(IsBusy));
		settingsPanel->AddWidget(GS::WidgetBuilder<GS::ActionButton>(GenerateBtn)
			.SetTooltip("Run a masked inpaint (local SD/Flux or Fal.AI Qwen) to fill the new island's texture region using the surrounding texture as context"));
	}

	settingsPanel->BeginSection("Visualization");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Show ExpMap Patch", &ToolSettings->bShowExpMapPreview)
		.SetTooltip("Overlay a checkerboard-textured copy of the region exponential-map patch (the surrounding geometry parameterized for the infill), so the parameterization's UV distortion is visible in the viewport"));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);

	// Weights-download popup wired to UStableDiffusionCppSubsystem (auto-show on Started/Progress,
	// auto-hide on Completed/Failed; Cancel aborts the in-flight inpaint fetch).
	DownloadDialog = UCTWeightsDownloadDialog::CreateStableDiffusionSubsystemDialog(this);
}


void UCTFeatureEraserToolUI::EnumerateAdditionalTopLevelWidgets(
	TFunctionRef<void(std::shared_ptr<GS::Widget>, const GS::TopLevelWidgetConfig&)> AddWidgetFunc)
{
	if (!DownloadDialog) return;
	std::shared_ptr<GS::Widget> Widget = DownloadDialog->GetWidget();
	if (!Widget) return;

	AddWidgetFunc(Widget, UCTWeightsDownloadDialog::GetDefaultDialogConfig());
}
