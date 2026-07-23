#include "ToolUI/ToolUIClasses.h"
#include "Tools/RuntimeCreateModelGridTool.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;


void UGSCreateModelGridToolUI::Initialize(
	URuntimeCreateModelGridTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCreateModelGridSettings* Settings = Tool->Settings;

	settingsPanel->BeginSection("Grid Shape");

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECreateModelGridInitialGrid>("Grid Shape", &Settings->GridType,
			{ {(int)ECreateModelGridInitialGrid::SingleCell, "Single Cell"},
			  {(int)ECreateModelGridInitialGrid::NoCells, "Empty"},
			  {(int)ECreateModelGridInitialGrid::Plane, "Plane XY"},
			  {(int)ECreateModelGridInitialGrid::Box, "Box"} }) );

	auto HasXY = [Settings]() { return Settings->GridType == ECreateModelGridInitialGrid::Plane || Settings->GridType == ECreateModelGridInitialGrid::Box; };
	auto HasZ = [Settings]() { return Settings->GridType == ECreateModelGridInitialGrid::Box; };

	Vector2i CountRange(1, 100), CountClamp(1, 512);
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Num X", &Settings->NumCellsX, CountRange, CountClamp, HasXY).SetHideIfDisabled() );
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Num Y", &Settings->NumCellsY, CountRange, CountClamp, HasXY).SetHideIfDisabled() );
	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Num Z", &Settings->NumCellsZ, CountRange, CountClamp, HasZ).SetHideIfDisabled() );
	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECreateModelGridOrigin>("Origin", &Settings->Origin,
			{ {(int)ECreateModelGridOrigin::Center, "Center"},
			  {(int)ECreateModelGridOrigin::BaseZ, "BaseZ"},
			  {(int)ECreateModelGridOrigin::Zero, "Zero"} },
			HasXY) );

	settingsPanel->BeginSection("Grid Cell Size");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("NonUniform", &Settings->bNonUniform));
	auto IsUniform = [Settings]() { return ! Settings->bNonUniform; };
	auto IsNonUniform = [Settings]() { return Settings->bNonUniform; };

	Vector2d DimensionRange(5, 250); Vector2d DimensionClamp(0.1, 1000);
	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Dimension", &Settings->Dimension, DimensionRange, DimensionClamp, IsUniform).SetHideIfDisabled() );
	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Dimension X", &Settings->DimensionX, DimensionRange, DimensionClamp, IsNonUniform).SetHideIfDisabled() );
	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Dimension Y", &Settings->DimensionY, DimensionRange, DimensionClamp, IsNonUniform).SetHideIfDisabled() );
	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Dimension Z", &Settings->DimensionZ, DimensionRange, DimensionClamp, IsNonUniform).SetHideIfDisabled() );
}