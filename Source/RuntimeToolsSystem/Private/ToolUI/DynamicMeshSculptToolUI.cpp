#include "ToolUI/ToolUIClasses.h"
#include "Tools/GSDynamicMeshSculptTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIToggleButton.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;


void UGSDynamicMeshSculptToolUI::Initialize(
	UGSDynamicMeshSculptTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);

	UDynamicMeshBrushProperties* BrushProps = Tool->BrushProperties;
	UDynamicMeshBrushSculptProperties* SculptProps = Tool->SculptProperties;
	UBrushRemeshProperties* RemeshProps = Tool->RemeshProperties;
	UGSDynamicMeshSculptToolExtendedSettings* ExtSettings = Tool->ExtendedSettings;
	//UFixedPlaneBrushProperties* PlaneProps = ;
	//USculptMaxBrushProperties
	//UKelvinBrushProperties
	//UMeshEditingViewProperties

	auto IsRemeshingEnabledF = [RemeshProps]() { return RemeshProps->bEnableRemeshing; };

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EDynamicMeshSculptBrushType>("Brush", &SculptProps->PrimaryBrushType,
		{ {(int)EDynamicMeshSculptBrushType::Move, "Move"},
		  {(int)EDynamicMeshSculptBrushType::PullKelvin, "Pull"},
		  //{(int)EDynamicMeshSculptBrushType::PullSharpKelvin, "Kelvin Sharp"},
		  {(int)EDynamicMeshSculptBrushType::Smooth, "Smooth"},
		  {(int)EDynamicMeshSculptBrushType::Offset, "Sculpt (Normal)"},
		  {(int)EDynamicMeshSculptBrushType::SculptView, "Sculpt (View)"},
		  {(int)EDynamicMeshSculptBrushType::SculptMax, "Sculpt Max"},
		  {(int)EDynamicMeshSculptBrushType::Inflate, "Inflate"},
		  {(int)EDynamicMeshSculptBrushType::ScaleKelvin, "Scale"},
		  {(int)EDynamicMeshSculptBrushType::Flatten, "Flatten"},
		  {(int)EDynamicMeshSculptBrushType::Plane, "Plane (Normal)"},
		  {(int)EDynamicMeshSculptBrushType::PlaneViewAligned, "Plane (View)"},
		  {(int)EDynamicMeshSculptBrushType::FixedPlane, "Plane (World)"},
		  {(int)EDynamicMeshSculptBrushType::Resample, "Remesh"},
		  {(int)EDynamicMeshSculptBrushType::TwistKelvin, "Twist"}
		}));

	//BrushProps->SizeType, BrushProps->WorldRadius

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Size", &BrushProps->BrushSize.AdaptiveSize, Vector2d(0.0, 1.0), Vector2d(0.0, 10.0))
			.SetTooltip("Power/Strength of each Brush stamp   [s/d] [shift+s/d]")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Strength", &SculptProps->PrimaryBrushSpeed, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
			.SetTooltip("Power/Strength of each Brush stamp   [w/e]")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Falloff", &BrushProps->BrushFalloffAmount, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))	
			.SetTooltip("Falloff of Brush Strength inside Stamp. 0 = Hard Edge, 1 = Smoothest.")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Depth", &BrushProps->Depth, Vector2d(-0.5, 0.5), Vector2d(-1.0, 1.0))
			.SetTooltip("Depth of brush relative to hit-point surface normal, calculated as Depth * BrushRadius")
	);

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Hit BackFaces", &BrushProps->bHitBackFaces)
			.SetTooltip("Allow Brush to be positioned on the back-side of the mesh")
	);

	//settingsPanel->AddWidget(
	//	WidgetFactory::Checkbox("Maintain UVs", &SculptProps->bPreserveUVFlow));
	

	//settingsPanel->BeginSection("Shift-Smooth");

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Smoothing", &SculptProps->SmoothBrushSpeed, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
			.SetTooltip("Shift-Smoothing Power")
	);

	//settingsPanel->AddWidget(
	//	WidgetFactory::Checkbox("Preserve Density", &SculptProps->bDetailPreservingSmooth, IsRemeshingEnabledF));


	settingsPanel->BeginSection("Remeshing");

	settingsPanel->AddWidgetRow(
		WidgetFactory::ToggleButton("Remeshing", &RemeshProps->bEnableRemeshing)
			.SetTooltip("Enable/Disable Adaptive Remeshing while Sculpting"),
		WidgetFactory::ToggleButton("In Smoothing", &ExtSettings->bEnableRemeshInSmoothing, IsRemeshingEnabledF)
			.SetTooltip("Enable/Disable Adaptive Remeshing while Smoothing (Shift)")
	);

	//settingsPanel->AddWidget(
	//	WidgetFactory::Checkbox("Enabled", &RemeshProps->bEnableRemeshing));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Density", &ExtSettings->RemeshTargetSize, Vector2i(-5,5), Vector2i(-5,5), IsRemeshingEnabledF)
			.SetTooltip("Desired Triangle Density inside Brush, relative to overall initial mesh density")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Preserve Detail", &RemeshProps->PreserveDetail, Vector2i(0, 5), Vector2i(0, 5), IsRemeshingEnabledF)
			.SetTooltip("Control how remeshing affects details in the brush area.")
	);

	//settingsPanel->AddWidget(
	//	WidgetFactory::SliderInt32("Iters", &RemeshProps->Iterations, Vector2i(1, 10), Vector2i(1, 50), IsRemeshingEnabledF));

	settingsPanel->BeginSection("Target");

	auto CanFreezeTarget = [SculptProps]() { return SculptProps->PrimaryBrushType == EDynamicMeshSculptBrushType::Offset || SculptProps->PrimaryBrushType == EDynamicMeshSculptBrushType::SculptMax || SculptProps->PrimaryBrushType == EDynamicMeshSculptBrushType::SculptView || SculptProps->PrimaryBrushType == EDynamicMeshSculptBrushType::Pinch || SculptProps->PrimaryBrushType == EDynamicMeshSculptBrushType::Resample; };
	settingsPanel->AddWidget(
		WidgetFactory::ToggleButton("Freeze Target", &SculptProps->bFreezeTarget, CanFreezeTarget)
			.SetTooltip("When Freeze Target is Enabled, repeat Sculpt (Normal/View/Max) brush strokes are applied relative to a fixed base surface")
	);


	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}