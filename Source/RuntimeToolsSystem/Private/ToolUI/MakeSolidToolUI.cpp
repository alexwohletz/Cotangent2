#include "ToolUI/ToolUIClasses.h"
#include "Tools/GSMakeSolidTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;




void UGSMakeSolidToolUI::Initialize(
	UGSMakeSolidTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);

	UVoxelProperties* VoxProps = Tool->GetVoxelProperties();
	UVoxelSolidifyMeshesToolProperties* SolidifyProps = Tool->GetSolidifyProperties();

	settingsPanel->BeginSection("Solidify Options");

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Resolution", &VoxProps->VoxelCount, Vector2i(8,256), Vector2i(8, 1024))
			.SetTooltip("Grid Resolution along the longest bounding-box axis")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Winding Thresh", &SolidifyProps->WindingThreshold, Vector2d(0.1,0.9), Vector2d(-10,10) )
		.SetTooltip("Winding Thresh controls how inside/outside will be determined around holes in the mesh (larger = less inside). Isocontour of the Fast Winding field.")
	);

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Thicken Shells", &SolidifyProps->bApplyThickenShells)
			.SetTooltip("Thicken open shells, rather than attempting to interpolate holes with the Fast Winding Number")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Thickness", &SolidifyProps->ThickenShells, Vector2d(0.1, 100), Vector2d(0.001, 1000),
			[SolidifyProps] { return SolidifyProps->bApplyThickenShells; } ));

	settingsPanel->BeginSection("Filtering");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Internal Parts", &VoxProps->bRemoveInternalSurfaces)
			.SetTooltip("Remove disconnected mesh parts fully enclosed by other mesh parts") 
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Small Parts", &VoxProps->CubeRootMinComponentVolume, Vector2d(0.0, 100), Vector2d(0.0, 1000) )
			.SetTooltip("Remove small disconnected mesh parts")
	);


	settingsPanel->BeginSection("Simplification");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Simplify", &VoxProps->bAutoSimplify)
			.SetTooltip("Simplify the resulting mesh based on a Geometric Deviation tolerance")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Simplify Tol", &VoxProps->SimplifyMaxErrorFactor, Vector2d(0.1, 5), Vector2d(0.001, 10),
			[VoxProps] { return VoxProps->bAutoSimplify; })
		.SetTooltip("Geometric Tolerance used for Simplification (multiple of voxel size)")
	);


	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
};