#include "ToolUI/ToolUIClasses.h"
#include "Tools/GSTriSelectTool.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;


void UGSTriSelectToolUI::Initialize(
	UGSTriSelectTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);

	UMeshSelectionToolProperties* SelectProps = Tool->SelectionProps;
	UBrushBaseProperties* BrushProps = Tool->BrushProperties;

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EMeshSelectionToolPrimaryMode>("Mode", &SelectProps->SelectionMode,
		{ {(int)EMeshSelectionToolPrimaryMode::Brush, "Brush"},
		  {(int)EMeshSelectionToolPrimaryMode::VolumetricBrush, "VolBrush"},
		  {(int)EMeshSelectionToolPrimaryMode::AngleFiltered, "By Angle"},
		  {(int)EMeshSelectionToolPrimaryMode::AllWithinAngle, "By Angle (All)"},
		  {(int)EMeshSelectionToolPrimaryMode::Visible, "Visible"},
		  {(int)EMeshSelectionToolPrimaryMode::AllConnected, "Connected"},
		  {(int)EMeshSelectionToolPrimaryMode::AllInGroup, "Group"},
		  {(int)EMeshSelectionToolPrimaryMode::ByUVIsland, "UV Island"}
		} ));

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Brush Size", &BrushProps->BrushSize, Vector2d(0.0, 1.0), Vector2d(0.0, 10.0)));

	// AngleTolerance

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Hit Backfaces", &SelectProps->bHitBackFaces));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EMeshFacesColorMode>("Color Mode", &SelectProps->FaceColorMode,
		{ {(int)EMeshFacesColorMode::None, "None"},
		  {(int)EMeshFacesColorMode::ByGroup, "Group"},
		  {(int)EMeshFacesColorMode::ByMaterialID, "MaterialID"},
		  {(int)EMeshFacesColorMode::ByUVIsland, "UV Island"}
		}));

	settingsPanel->BeginSection("Selection Edits");

	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Clear", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::ClearSelection); }),
		WidgetFactory::ActionButton("All", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::SelectAll); }),
		WidgetFactory::ActionButton("Invert", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::InvertSelection); })  
	);
	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Grow", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::GrowSelection); }),
		WidgetFactory::ActionButton("Shrink", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::ShrinkSelection); })  
	);
	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("FloodFill", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::ExpandToConnected); }),
		WidgetFactory::ActionButton("Optimize", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::OptimizeSelection); })  
	);
	//settingsPanel->AddWidget(
	//	WidgetFactory::ActionButton("Largest Tri", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::SelectLargestComponentByTriCount); }));
	//settingsPanel->AddWidget(
	//	WidgetFactory::ActionButton("Largest Area", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::SelectLargestComponentByArea); }));


	settingsPanel->BeginSection("Mesh Edits");

	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Delete", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::DeleteSelected); }),
		WidgetFactory::ActionButton("New Group", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::CreateGroup); })
	);
	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Disconnect", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::DisconnectSelected); }),
		WidgetFactory::ActionButton("Separate", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::SeparateSelected); }) 
	);
	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Flip Normals", [Tool]() { Tool->RequestAction(EMeshSelectionToolActions::FlipSelected); }),
		WidgetFactory::ActionButton("Smooth Border", [Tool]() { Tool->DoSmoothBoundaryStep(); })
	);


};