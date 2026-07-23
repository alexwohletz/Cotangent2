// Copyright Gradientspace Corp. All Rights Reserved.
#include "ToolUI/CTHoleFillToolUI.h"
#include "Tools/CTHoleFillTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUITextView.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;


UClass* UCTHoleFillToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTHoleFillTool>()->GetClass();
}


void UCTHoleFillToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTHoleFillTool* Tool = Cast<UCTHoleFillTool>(BaseTool);
	if (!ensure(Tool)) return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UHoleFillToolProperties* Properties = Tool->GetProperties();
	USmoothHoleFillProperties* SmoothProps = Tool->GetSmoothFillProperties();
	UHoleFillStatisticsProperties* Stats = Tool->GetStatistics();

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EHoleFillOpFillType>("Fill Type", &Properties->FillType,
			{ {(int)EHoleFillOpFillType::TriangleFan,        "Triangle Fan",        "Fill with a fan of triangles connected to a new central vertex"},
			  {(int)EHoleFillOpFillType::PolygonEarClipping, "Polygon Ear Clipping","Incrementally triangulate the hole boundary without introducing new interior vertices"},
			  {(int)EHoleFillOpFillType::Planar,             "Planar",              "Project boundary to a best-fit plane and use 2D Delaunay triangulation"},
			  {(int)EHoleFillOpFillType::Minimal,            "Minimal",             "Triangulation that attempts to minimize Gaussian curvature without new interior vertices"},
			  {(int)EHoleFillOpFillType::Smooth,             "Smooth",              "Fill with simple triangulation, then alternate smoothing and remeshing"}
			})
	);

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Remove Isolated Tris", &Properties->bRemoveIsolatedTriangles)
		.SetTooltip("Clean up triangles that have no neighbors"));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Quick Fill Small Holes", &Properties->bQuickFillSmallHoles)
		.SetTooltip("Identify and quickly fill single-triangle holes"));


	auto IsSmoothFillFunc = [Properties]() { return Properties->FillType == EHoleFillOpFillType::Smooth; };
	auto IsSmoothFillAndUnconstrainedFunc = [Properties, SmoothProps]() {
		return Properties->FillType == EHoleFillOpFillType::Smooth && !SmoothProps->bConstrainToHoleInterior;
	};

	settingsPanel->BeginSection("Smooth Fill");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Constrain To Hole", &SmoothProps->bConstrainToHoleInterior)
		.SetIsVisibleAccessor(IsSmoothFillFunc)
		.SetTooltip("Allow smoothing and remeshing of triangles outside of the fill region"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Remesh Width", &SmoothProps->RemeshingExteriorRegionWidth,
			Vector2i(0, 10), Vector2i(0, 100))
		.SetIsVisibleAccessor(IsSmoothFillAndUnconstrainedFunc)
		.SetTooltip("Number of vertex rings outside of the fill region to allow remeshing"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Smooth Ext Width", &SmoothProps->SmoothingExteriorRegionWidth,
			Vector2i(0, 10), Vector2i(0, 100))
		.SetIsVisibleAccessor(IsSmoothFillFunc)
		.SetTooltip("Number of vertex rings outside of the fill region to perform smoothing"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Smooth Int Width", &SmoothProps->SmoothingInteriorRegionWidth,
			Vector2i(0, 10), Vector2i(0, 100))
		.SetIsVisibleAccessor(IsSmoothFillFunc)
		.SetTooltip("Number of vertex rings away from the fill region boundary to constrain smoothing"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Smoothness", &SmoothProps->InteriorSmoothness,
			Vector2d(0.0, 1.0), Vector2d(0.0, 100.0))
		.SetIsVisibleAccessor(IsSmoothFillFunc)
		.SetTooltip("Desired smoothness; larger values produce smoother results"));

	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Density Scale", &SmoothProps->FillDensityScalar,
			Vector2d(0.001, 10.0), Vector2d(0.001, 10.0))
		.SetIsVisibleAccessor(IsSmoothFillFunc)
		.SetTooltip("Relative triangle density of fill region"));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Project During Remesh", &SmoothProps->bProjectDuringRemesh)
		.SetIsVisibleAccessor(IsSmoothFillFunc)
		.SetTooltip("Project to the original mesh during post-smooth remeshing (expensive on large meshes)"));


	settingsPanel->BeginSection("Selection");

	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Select All",
			[Tool]() { Tool->RequestAction(EHoleFillToolActions::SelectAll); })
		.SetTooltip("Select all holes for filling"),
		WidgetFactory::ActionButton("Clear",
			[Tool]() { Tool->RequestAction(EHoleFillToolActions::ClearSelection); })
		.SetTooltip("Clear the current hole selection")
	);


	settingsPanel->BeginSection("Statistics");

	settingsPanel->AddWidget(
		WidgetFactory::TextView("Initial Holes",
			[Stats]() { return TCHAR_TO_ANSI(*Stats->InitialHoles); }, false));
	settingsPanel->AddWidget(
		WidgetFactory::TextView("Selected",
			[Stats]() { return TCHAR_TO_ANSI(*Stats->SelectedHoles); }, false));
	settingsPanel->AddWidget(
		WidgetFactory::TextView("Successful",
			[Stats]() { return TCHAR_TO_ANSI(*Stats->SuccessfulFills); }, false));
	settingsPanel->AddWidget(
		WidgetFactory::TextView("Failed",
			[Stats]() { return TCHAR_TO_ANSI(*Stats->FailedFills); }, false));
	settingsPanel->AddWidget(
		WidgetFactory::TextView("Remaining",
			[Stats]() { return TCHAR_TO_ANSI(*Stats->RemainingHoles); }, false));


	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
