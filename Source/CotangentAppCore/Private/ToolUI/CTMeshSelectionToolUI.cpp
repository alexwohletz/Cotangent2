#include "ToolUI/CTMeshSelectionToolUI.h"
#include "Tools/CTMeshSelectionTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"


using namespace GS;

UClass* UCTMeshSelectionToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTMeshSelectionTool>()->GetClass();
}

void UCTMeshSelectionToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTMeshSelectionTool* Tool = Cast<UCTMeshSelectionTool>(BaseTool);
	check(Tool != nullptr);

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTMeshSelectionToolProperties* ToolSettings = Tool->Settings;
	//UBrushBaseProperties* BrushProps = Tool->BrushProperties;

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTMeshSelectionBrushMode>("Mode", &ToolSettings->BrushType,
			{ {(int)ECTMeshSelectionBrushMode::Sphere, "Sphere"},
			  {(int)ECTMeshSelectionBrushMode::Unwrap, "Unwrap"},
			  {(int)ECTMeshSelectionBrushMode::Lasso, "Lasso"}
			})
		.SetTooltip("Active type of Brush/Selection Operation [q to cycle]\n\n" \
			"[Sphere] Select triangles inside a volumetric 3D sphere\n" \
			"[Unwrap] Select triangles inside a connected geodesic disk\n" \
			"[Lasso] Select triangles by drawing a freehand or polygonal region in screen space"
		)
	);

	auto IsSurface = [ToolSettings]() { return ToolSettings->BrushType == ECTMeshSelectionBrushMode::Unwrap; };
	auto IsVolumetric = [ToolSettings]() { return ToolSettings->BrushType != ECTMeshSelectionBrushMode::Unwrap; };

	//settingsPanel->AddWidget(
	//	WidgetFactory::EnumDropDown<EMeshSelectionToolPrimaryMode>("Mode", &SelectProps->SelectionMode,
	//		{ {(int)EMeshSelectionToolPrimaryMode::Brush, "Brush"},
	//		  {(int)EMeshSelectionToolPrimaryMode::VolumetricBrush, "VolBrush"},
	//		  {(int)EMeshSelectionToolPrimaryMode::AngleFiltered, "By Angle"},
	//		  {(int)EMeshSelectionToolPrimaryMode::AllWithinAngle, "By Angle (All)"},
	//		  {(int)EMeshSelectionToolPrimaryMode::Visible, "Visible"},
	//		  {(int)EMeshSelectionToolPrimaryMode::AllConnected, "Connected"},
	//		  {(int)EMeshSelectionToolPrimaryMode::AllInGroup, "Group"},
	//		  {(int)EMeshSelectionToolPrimaryMode::ByUVIsland, "UV Island"}
	//		}));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Brush Size", &ToolSettings->BrushSize.AdaptiveSize, Vector2d(0.0, 1.0), Vector2d(0.0, 1.0))
		.SetTooltip("Brush Size. [s/d] or [ ] (shift for smallstep) , and shift-right-drag")
	);


	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Loose", &ToolSettings->bBrushLoose)
			.SetTooltip("Select triangles if a single vertex is inside the selection, rather than all 3 vertices")
	);

	settingsPanel->BeginSection("Filters");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Front Facing", &ToolSettings->bFrontFacing)
			.SetTooltip("Only select triangles that are front-facing relative to the camera. Disable to select on backfaces / the back side of the mesh")
	);
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Crease Angle", &ToolSettings->AngleThreshold, Vector2i(0, 90), GS::Vector2i(0, 90), IsSurface)
			.SetTooltip("Limit selection based on the angle deviation between the triangle normal and the brush hit-point normal")
	);


	settingsPanel->BeginSection("Selection Edits");

	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Clear", [Tool]() { Tool->ClearSelection(); }).SetTooltip("Clear the selection [esc]"),
		WidgetFactory::ActionButton("All", [Tool]() { Tool->SelectAll(); }).SetTooltip("Select All triangles [ctrl+a]"),
		WidgetFactory::ActionButton("Invert", [Tool]() { Tool->InvertSelection(); }).SetTooltip("Invert the selection (select all non-selected) [i]")
	);
	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("FloodFill", [Tool]() { Tool->ExpandToConnected(); }).SetTooltip("Grow the selection to all connected triangles [e]"),
		WidgetFactory::ActionButton("Invert (Conn)", [Tool]() { Tool->InvertConnected(); }).SetTooltip("Invert the selection to all non-selected connected triangles [shift+i]")
	);
	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Largest (Tris)", [Tool]() { Tool->SelectLargest(false); }).SetTooltip("Select the entire mesh part with the largest triangle count"),
		WidgetFactory::ActionButton("Largest (Area)", [Tool]() { Tool->SelectLargest(true); }).SetTooltip("Select the entire mesh part with the largest surface area")
	);

	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Grow", [Tool]() { Tool->GrowSelection(); }).SetTooltip("Grow the selection to the next ring of triangles [>]"),
		WidgetFactory::ActionButton("Shrink", [Tool]() { Tool->ShrinkSelection(); }).SetTooltip("Remove the outermost ring of triangles from the selection [<]")
	);
	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Optimize", [Tool]() { Tool->OptimizeSelection(); }).SetTooltip("Simplify the selection border by adding/removing 'ear' and 'fin' triangles [o]")
	);
	//settingsPanel->AddWidget(
	//	WidgetFactory::ActionButton("Largest Tri", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::SelectLargestComponentByTriCount); }));
	//settingsPanel->AddWidget(
	//	WidgetFactory::ActionButton("Largest Area", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::SelectLargestComponentByArea); }));


	settingsPanel->BeginSection("Mesh Edits");

	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Delete", [Tool]() { Tool->DeleteSelectedTriangles(); }).SetTooltip("Delete the selected triangles [x] [del] [bkspc]"),
		WidgetFactory::ActionButton("New Groups", [Tool]() { Tool->NewPolygroupsForSelection(); }).SetTooltip("Assign a new group to each connected region of selected triangles [ctrl+g]")
	);
	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Disconnect", [Tool]() { Tool->DisconnectSelectedTriangles(); }).SetTooltip("Disconnect the mesh along the selection boundary"),
		WidgetFactory::ActionButton("Separate", [Tool]() { Tool->SeparateSelectedTriangles(); }).SetTooltip("Disconnect the mesh along the selection boundary and move the selected triangles to a new Mesh")
	);
	//settingsPanel->AddWidgetRow(
	//	WidgetFactory::ActionButton("Flip Normals", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::FlipSelected); }),
	//	WidgetFactory::ActionButton("Smooth Border", [Tool]() { Tool->DoSmoothBoundaryStep(); })
	//);

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
};