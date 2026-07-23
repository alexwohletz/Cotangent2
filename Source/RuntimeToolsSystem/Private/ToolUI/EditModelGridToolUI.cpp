#include "ToolUI/EditModelGridToolUI.h"
#include "Tools/RuntimeModelGridEditorTool.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUIToolbar.h"
#include "WidgetModel/GSUIToggleButton.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;


void UGSModelGridEditorToolUI::Initialize(
	UModelGridEditorTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);

	settingsPanel->BeginSection("Mode");
	UModelGridEditorToolProperties* ModeProperties = Tool->Settings;

	settingsPanel->AddWidget(
		WidgetFactory::EnumButtonSet<EModelGridEditorToolType>("Tool Mode", &ModeProperties->EditingMode,
			{ {(int)EModelGridEditorToolType::Model, "Model"},
			  {(int)EModelGridEditorToolType::Paint, "Paint"} }
		));


	settingsPanel->BeginSection("Model");
	UModelGridEditorTool_ModelProperties* ModelProperties = Tool->ModelSettings;

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EModelGridDrawCellType>("Cell Type", &ModelProperties->CellType,
			{ {(int)EModelGridDrawCellType::Solid, "Solid"},
			  {(int)EModelGridDrawCellType::Slab, "Slab"},
			  {(int)EModelGridDrawCellType::Ramp, "Ramp"},
			  {(int)EModelGridDrawCellType::Corner, "Corner"},
			  {(int)EModelGridDrawCellType::CutCorner, "CutCorner"},
			  {(int)EModelGridDrawCellType::Pyramid, "Pyramid"},
			  {(int)EModelGridDrawCellType::Peak, "Peak"},
			  {(int)EModelGridDrawCellType::Cylinder, "Cylinder"} }
		));



	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EModelGridDrawMode>("Draw Mode", &ModelProperties->DrawMode,
			{ {(int)EModelGridDrawMode::Single, "Single Block"},
			  {(int)EModelGridDrawMode::Connected, "Connected Area"},
			  {(int)EModelGridDrawMode::Brush3D, "3D Brush Volume"},
			  {(int)EModelGridDrawMode::Brush2D, "2D Brush Volume"},
			  {(int)EModelGridDrawMode::FloodFill2D, "2D Flood Fill"},
			  {(int)EModelGridDrawMode::Rect2D, "2D Rectangle"} }
		));
	
	settingsPanel->AddWidget(
		WidgetFactory::EnumButtonSet<EModelGridDrawEditType>("Edit Type", &ModelProperties->EditType,
			{ {(int)EModelGridDrawEditType::Add, "Add"},
			  {(int)EModelGridDrawEditType::Replace, "Replace"},
			  {(int)EModelGridDrawEditType::Erase, "Erase"} }
		));

	settingsPanel->AddWidget(
		WidgetFactory::EnumButtonSet<EModelGridWorkPlane>("Plane", &ModelProperties->WorkPlane,
			{ {(int)EModelGridWorkPlane::Auto, "Auto"},
			  {(int)EModelGridWorkPlane::X, "X"},
			  {(int)EModelGridWorkPlane::Y, "Y"},
			  {(int)EModelGridWorkPlane::Z, "Z"} }
		));

	// EditCondition="DrawMode==EModelGridDrawMode::Single && EditType == EModelGridDrawEditType::Add")
	settingsPanel->AddWidget(
		WidgetFactory::EnumButtonSet<EModelGridDrawOrientationType>("Align", &ModelProperties->OrientationMode,
			{ {(int)EModelGridDrawOrientationType::Fixed, "Fixed"},
			  {(int)EModelGridDrawOrientationType::AlignedToView, "ViewAlign"} }
		));

	UModelGridEditorTool_PaintProperties* PaintProperties = Tool->PaintSettings;
	UModelGridEditorTool_ColorProperties* ColorProperties = Tool->ColorSettings;
	UModelGridEditorTool_MiscProperties* MiscProperties = Tool->MiscSettings;

	UModelGridEditorTool_FillLayerProperties* FillLayerProperties = Tool->FillLayerSettings;
	UModelGridEditorTool_BrushProperties* BrushProperties = Tool->BrushSettings;

	UModelGridStandardRSTCellProperties* CellProperties = Tool->CellSettings_StandardRST;


	MakeSubToolsPalette(Tool);
}


void UGSModelGridEditorToolUI::EnumerateAdditionalTopLevelWidgets(
	TFunctionRef<void(std::shared_ptr<GS::Widget>, const GS::TopLevelWidgetConfig& TLConfig)> AddWidgetFunc)
{
	GS::TopLevelWidgetConfig SubToolsConfig;
	SubToolsConfig.ViewportPlacement.bFixedPosition = true;
	SubToolsConfig.ViewportPlacement.AnchorPosT = GS::Vector2f(0.5f, 0.0f);
	SubToolsConfig.ViewportPlacement.ViewportPosT = GS::Vector2f(0.5f, 0.0f);
	SubToolsConfig.ViewportPlacement.FixedOffset = GS::Vector2i(0, 0);

	AddWidgetFunc(SubToolsPalette, SubToolsConfig);
}


void UGSModelGridEditorToolUI::MakeSubToolsPalette(UModelGridEditorTool* Tool)
{
	SubToolsPalette = std::make_shared<GS::Toolbar>("ModelGridEditSubTools");

	UModelGridEditorToolProperties* ModeProperties = Tool->Settings;
	UModelGridEditorTool_ModelProperties* ModelProperties = Tool->ModelSettings;

	auto CreateModelButton = [&](EModelGridDrawMode Mode, const std::string& label) {
		GS::BoolSourcePtr ToggleBool = std::make_shared<GS::BoolSource>();
		ToggleBool->Initialize(
			[ModeProperties, ModelProperties, Mode]() { 
				return ModeProperties->EditingMode == EModelGridEditorToolType::Model && ModelProperties->DrawMode == Mode; },
			[ModeProperties, ModelProperties, Mode](bool bNewValue) {
				ModeProperties->EditingMode = EModelGridEditorToolType::Model;
				ModelProperties->DrawMode = Mode;
			});
		GS::ToggleButtonPtr NewButton = std::make_shared<GS::ToggleButton>(label, ToggleBool);

		//GS::ToggleButtonPtr NewButton = std::make_shared<GS::ToggleButton>(label,
		//	GS::BoolSource::MakeAction(
		//		[ModeProperties, ModelProperties, Mode]() { 
		//			ModeProperties->EditingMode = EModelGridEditorToolType::Model;
		//			ModelProperties->DrawMode = Mode;
		//		})
		//);
		return NewButton;
	};

	SubToolsPalette->AddWidget(CreateModelButton(EModelGridDrawMode::Single, "Single"));
	SubToolsPalette->AddWidget(CreateModelButton(EModelGridDrawMode::Connected, "Connected"));
	SubToolsPalette->AddWidget(CreateModelButton(EModelGridDrawMode::Brush3D, "Brush3D"));
	SubToolsPalette->AddWidget(CreateModelButton(EModelGridDrawMode::Brush2D, "Brush2D"));
	SubToolsPalette->AddWidget(CreateModelButton(EModelGridDrawMode::FloodFill2D, "Fill2D"));
	SubToolsPalette->AddWidget(CreateModelButton(EModelGridDrawMode::Rect2D, "Rect2D"));
}