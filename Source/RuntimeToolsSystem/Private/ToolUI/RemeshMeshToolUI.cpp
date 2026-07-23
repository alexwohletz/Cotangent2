#include "ToolUI/ToolUIClasses.h"
#include "Tools/GSRemeshMeshTool.h"
#include "RemeshMeshTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIToggleButton.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIIntTextEntry.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;


bool UGSRemeshMeshToolUI::bShowAdvanced = false;

void UGSRemeshMeshToolUI::Initialize(
	UGSRemeshMeshTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);
	settingsPanel->SetEnableAdvancedToggle(true);

	URemeshMeshToolProperties* RemeshProps = Tool->BasicProperties;
	UMeshStatisticsProperties* MeshStats = Tool->MeshStatisticsProperties;

	//auto ShowAdvancedFunc  = []() { return UGSRemeshMeshToolUI::bShowAdvanced; };
	auto ShowAdvancedFunc = [settingsPanel]() { return settingsPanel->GetAdvancedToggleState(); };

	//settingsPanel->BeginSection("Remesh Options");

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ERemeshTargetType>("Target", 
		[Tool]() { return Tool->GetTargetType(); },
		[Tool](ERemeshTargetType NewType) { Tool->SetTargetType(NewType); },
		{ {(int)ERemeshTargetType::TriangleCount, "Triangle Count"},
		  {(int)ERemeshTargetType::TrianglePercent, "Triangles (%)"} } )
		  //{(int)ERemeshTargetType::EdgeLengthPercent, "Edge Len (%)"} })
	);

	auto IsTriCount = [Tool]() { return Tool->GetTargetType() == ERemeshTargetType::TriangleCount; };
	auto IsTriPercent = [Tool]() { return Tool->GetTargetType() == ERemeshTargetType::TrianglePercent; };
	auto IsEdgeLenPercent = [Tool]() { return Tool->GetTargetType() == ERemeshTargetType::EdgeLengthPercent; };

	int InitialTriCount = Tool->GetInitialTriCount();
	int MaxCount = GS::Max(25000, InitialTriCount * 2);
	settingsPanel->AddWidget(
		WidgetFactory::TextEntryInt("Tri Count", 
		[Tool]() { return Tool->GetTargetCount(); },
		[Tool](int NewCount) { Tool->SetTargetCount(NewCount); },
		Vector2i(1, 10 * MaxCount), IsTriCount));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Tri Percent",
		[Tool]() { return Tool->GetTargetPercent(); },
		[Tool](int NewPercent) { Tool->SetTargetPercent(NewPercent); },
		Vector2i(1, 200), Vector2i(1, 1000), IsTriPercent));


	//settingsPanel->AddWidget(
	//	WidgetFactory::EnumDropDown<ERemeshSmoothingType>("Smooth Type", &RemeshProps->SmoothingType,
	//	{ {(int)ERemeshSmoothingType::Uniform, "Uniform"},
	//	  {(int)ERemeshSmoothingType::Cotangent, "Cotangent"},
	//	  {(int)ERemeshSmoothingType::MeanValue, "Mean Value"} }));

	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Smooth Rate", 
			[RemeshProps]() { return (double)RemeshProps->SmoothingStrength; },
			[RemeshProps, Tool](double NewValue) { RemeshProps->SmoothingStrength = (float)NewValue; },
			Vector2d(0.1,1.0), Vector2d(0.1, 1.0) )
		.SetTooltip("Amount of smoothing of each vertex position during each Remesh pass")
	);

	//settingsPanel->AddWidget(
	//	WidgetFactory::Checkbox("Discard Attribs", &RemeshProps->bDiscardAttributes));
	//settingsPanel->AddWidget(
	//	WidgetFactory::Checkbox("Preserve Edges", &RemeshProps->bPreserveSharpEdges));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EMeshBoundaryConstraint>("Boundaries", &RemeshProps->MeshBoundaryConstraint,
		{ {(int)EMeshBoundaryConstraint::Fixed, "Fixed"},
		  {(int)EMeshBoundaryConstraint::Refine, "Refine"},
		  {(int)EMeshBoundaryConstraint::Free, "Free"} })
		.SetTooltip("Constraint applied to Open Mesh Boundaries\n\n" \
			"[Fixed] exactly preseve Boundary edges / vertices\n" \
			"[Refine] Allow Boundary edges to be split\n" \
			"[Free] Boundary edges can split and collapse. Vertices snapped back to initial edge loops.")
	);

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EGroupBoundaryConstraint>("Groups", &RemeshProps->GroupBoundaryConstraint,
		{ {(int)EGroupBoundaryConstraint::Fixed, "Fixed"},
		  {(int)EGroupBoundaryConstraint::Refine, "Refine"},
		  {(int)EGroupBoundaryConstraint::Free, "Free"},
		  {(int)EGroupBoundaryConstraint::Ignore, "Ignore"} })
		.SetTooltip("Constraint applied to Group Boundaries\n\n" \
			"[Fixed] exactly preseve Group border edges / vertices\n" \
			"[Refine] Allow Group border edges to be split\n" \
			"[Free] Group border edges can split and collapse. Vertices are snapped back to initial border edge loops.\n" \
			"[Ignore] Ignore groups entirely")
	);


	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ERemeshType>("Pass Type", &RemeshProps->RemeshType,
		{ {(int)ERemeshType::Standard, "Fast"},
		  {(int)ERemeshType::FullPass, "Full"}
		  //, {(int)ERemeshType::NormalFlow, "Normal Flow"}
		}, ShowAdvancedFunc).SetHideIfDisabled()
		.SetTooltip("Type of Remeshing Passes to use:\n" \
			"[Fast] Incremental updates of only modified edges.\n" \
			"[Full] Process the entire mesh each pass(better / slower)" )
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Passes", &RemeshProps->RemeshIterations, Vector2i(0, 50), Vector2i(0, 1000),
			[settingsPanel, RemeshProps]() { return settingsPanel->GetAdvancedToggleState() && RemeshProps->RemeshType == ERemeshType::FullPass; } ).SetHideIfDisabled() );

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Max Passes", &RemeshProps->MaxRemeshIterations, Vector2i(0, 50), Vector2i(0, 250),
			[settingsPanel, RemeshProps]() { return settingsPanel->GetAdvancedToggleState() && RemeshProps->RemeshType != ERemeshType::FullPass; } ).SetHideIfDisabled() );

	//settingsPanel->AddWidget(
	//	WidgetFactory::SliderInt32("Project Iters", &RemeshProps->ExtraProjectionIterations, Vector2i(0, 50), Vector2i(0, 250),
	//		[RemeshProps]() { return RemeshProps->RemeshType == ERemeshType::NormalFlow; } ));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Reproject", &RemeshProps->bReproject, ShowAdvancedFunc)
			.SetHideIfDisabled().SetTooltip("Snap modified vertices back onto the input Mesh") );

	//settingsPanel->AddWidget(
	//	WidgetFactory::Checkbox("Use Edge Len", &RemeshProps->bUseTargetEdgeLength));

	// todo this either needs a text-field or some kind of remapping
	//settingsPanel->AddWidget(
	//	WidgetFactory::SliderDouble("Target Length", 
	//		[RemeshProps]() { return (double)RemeshProps->TargetEdgeLength; },
	//		[RemeshProps, Tool](double NewValue) { RemeshProps->TargetEdgeLength = (float)NewValue; },
	//		SizeRange, SizeClamp,
	//		[RemeshProps]() { return RemeshProps->bUseTargetEdgeLength; }));


	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Reproj Constr", &RemeshProps->bReprojectConstraints, ShowAdvancedFunc).SetHideIfDisabled() );

	///** Angle threshold in degrees for classifying a boundary vertex as a corner. Corners will be fixed if Reproject Constraints is active. */
	//UPROPERTY(EditAnywhere, Category = Remeshing, AdvancedDisplay, meta = (EditCondition = "bReprojectConstraints", UIMin = "0", UIMax = "180", ClampMin = "0", ClampMax = "180"))
	//float BoundaryCornerAngleThreshold;

	settingsPanel->AddWidgetRow(
		WidgetFactory::ToggleButton("Flips", &RemeshProps->bFlips, ShowAdvancedFunc)
			.SetHideIfDisabled().SetTooltip("Allow Edge Flips"),
		WidgetFactory::ToggleButton("Splits", &RemeshProps->bSplits, ShowAdvancedFunc)
			.SetHideIfDisabled().SetTooltip("Allow Edge Splits"),
		WidgetFactory::ToggleButton("Collapses", &RemeshProps->bCollapses, ShowAdvancedFunc)
			.SetHideIfDisabled().SetTooltip("Allow Edge Collapses")
	);

	settingsPanel->AddWidgetRow(
		WidgetFactory::ToggleButton("Normal Flips", &RemeshProps->bPreventNormalFlips, ShowAdvancedFunc)
			.SetHideIfDisabled().SetTooltip("Prevent Normal Flips"),
		WidgetFactory::ToggleButton("Tiny Tris", &RemeshProps->bPreventTinyTriangles, ShowAdvancedFunc)
			.SetHideIfDisabled().SetTooltip("Collapse Tiny/Degenerate Triangles")
	);

	//settingsPanel->BeginSection("Visualization");

	// disable for now as it doesn't work w/ wireframe render
	//settingsPanel->AddWidget(
	//	WidgetFactory::Checkbox("Group Colors", &RemeshProps->bShowGroupColors));

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
};