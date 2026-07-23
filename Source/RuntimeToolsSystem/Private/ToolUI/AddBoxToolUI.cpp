#include "ToolUI/ToolUIClasses.h"
#include "AddPrimitiveTool.h"
#include "Tools/GSAddPrimitiveTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;




void UGSAddBoxPrimitiveToolUI::Initialize(
	UGSAddBoxPrimitiveTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);
	
	UProceduralBoxToolProperties* BoxSettings = Tool->GetBoxProperties();

	settingsPanel->BeginSection("Box Settings");

	Vector2d SizeRange(1, 500), SizeClamp(0.001, 100000.0);
	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("X Width", 
			[BoxSettings]() { return (double)BoxSettings->Width; },
			[BoxSettings, Tool](double NewValue) { BoxSettings->Width = (float)NewValue; Tool->NotifyToolSettingsModified(); },
			SizeRange, SizeClamp));
	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Y Depth", 
			[BoxSettings]() { return (double)BoxSettings->Depth; },
			[BoxSettings, Tool](double NewValue) { BoxSettings->Depth = (float)NewValue; Tool->NotifyToolSettingsModified(); },
			SizeRange, SizeClamp));
	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Z Height", 
			[BoxSettings]() { return (double)BoxSettings->Height; },
			[BoxSettings, Tool](double NewValue) { BoxSettings->Height = (float)NewValue; Tool->NotifyToolSettingsModified(); },
			SizeRange, SizeClamp));

	Vector2i SubdivsRange(1, 100), SubdivsClamp(1, 512);
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("X Steps", 
			[BoxSettings]() { return BoxSettings->WidthSubdivisions; },
			[BoxSettings, Tool](int NewValue) { BoxSettings->WidthSubdivisions = NewValue; Tool->NotifyToolSettingsModified(); },
			SubdivsRange, SubdivsClamp));
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Y Steps", 
			[BoxSettings]() { return BoxSettings->DepthSubdivisions; },
			[BoxSettings, Tool](int NewValue) { BoxSettings->DepthSubdivisions = NewValue; Tool->NotifyToolSettingsModified(); },
			SubdivsRange, SubdivsClamp));
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Z Steps", 
			[BoxSettings]() { return BoxSettings->HeightSubdivisions; },
			[BoxSettings, Tool](int NewValue) { BoxSettings->HeightSubdivisions = NewValue; Tool->NotifyToolSettingsModified(); },
			SubdivsRange, SubdivsClamp));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EMakeMeshPivotLocation>("Pivot", &BoxSettings->PivotLocation,
			{ {(int)EMakeMeshPivotLocation::Base, "Base"},
			  {(int)EMakeMeshPivotLocation::Centered, "Center"},
			  {(int)EMakeMeshPivotLocation::Top, "Top"} }
		).SetOnModifiedCallback([Tool]() { Tool->NotifyToolSettingsModified(); })
	);

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EMakeMeshPolygroupMode>("Group Mode", &BoxSettings->PolygroupMode,
			{ {(int)EMakeMeshPolygroupMode::PerShape, "Single"},
			  {(int)EMakeMeshPolygroupMode::PerFace, "Per Face"},
			  {(int)EMakeMeshPolygroupMode::PerQuad, "Per Quad"} }
		).SetOnModifiedCallback([Tool]() { Tool->NotifyToolSettingsModified(); })
	);

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EMakeMeshPlacementType>("Placement", &BoxSettings->TargetSurface,
			{ {(int)EMakeMeshPlacementType::GroundPlane, "On Ground"},
			  {(int)EMakeMeshPlacementType::OnScene, "On Scene"},
			  {(int)EMakeMeshPlacementType::AtOrigin, "At Origin"} }
		).SetOnModifiedCallback([Tool]() { Tool->NotifyToolSettingsModified(); })
	);

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}