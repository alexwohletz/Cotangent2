#include "ToolUI/ToolUIClasses.h"
#include "Tools/GSAppExportMeshTool.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;


void UGSExportMeshesToolUI::Initialize(
	UGSAppExportMeshesTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);

	UGSAppExportMeshesToolProperties* Settings = Tool->Settings;
	UGSAppExportMeshesSettings_OBJFormat* OBJSettings = Tool->OBJSettings;
	UGSAppExportMeshesSettings_GLBFormat* GLBSettings = Tool->GLBSettings;

	settingsPanel->BeginSection("Format");

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EGSAppExportMeshesToolFormat>("Format", &Settings->Format,
			{ {(int)EGSAppExportMeshesToolFormat::OBJ, "OBJ"},
			  {(int)EGSAppExportMeshesToolFormat::STL, "STL"},
			  {(int)EGSAppExportMeshesToolFormat::GLB, "GLB"} }));

	///** Append all the input meshes into a single mesh and write a single file */
	//UPROPERTY(EditAnywhere, Category = "Settings", meta = (EditCondition = "NumTargetObjects>1", EditConditionHides))
	//bool bCombineInputs = false;

	settingsPanel->BeginSection("Transform");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("World Space", &Settings->bWorldSpace));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EExportMeshToolUpMode>("Up Axis", &Settings->UpTransform,
			{ {(int)EExportMeshToolUpMode::Unmodified, "Unmodified"},
			  {(int)EExportMeshToolUpMode::ZUpToYUp, "Z-Up to Y-Up"} }));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EExportMeshHandedMode>("Handedness", &Settings->HandedTransform,
			{ {(int)EExportMeshHandedMode::Unmodified, "Unmodified"},
			  {(int)EExportMeshHandedMode::LHStoRHS, "LHS to RHS"} }));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EExportMeshDestUnits>("Units", &Settings->Units,
			{ {(int)EExportMeshDestUnits::Centimeters, "Centimeters"},
			  {(int)EExportMeshDestUnits::Meters, "Meters"},
			  {(int)EExportMeshDestUnits::Millimeters, "Millimeters"},
			  {(int)EExportMeshDestUnits::Inches, "Inches"},
			  {(int)EExportMeshDestUnits::Feet, "Feet"},
			}));

	Vector2d ScaleRange(0.01, 10); Vector2d ScaleClamp(0.001, 10000);
	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Scale", &Settings->Scale, ScaleRange, ScaleClamp));

	// transform presets


	// FString Settings->BaseName


	// Per-format sections are hidden when their format isn't selected. The renderer
	// drops the whole section header automatically when every row is invisible.
	auto IsOBJFormat = [Settings]() { return Settings->Format == EGSAppExportMeshesToolFormat::OBJ; };
	auto IsGLBFormat = [Settings]() { return Settings->Format == EGSAppExportMeshesToolFormat::GLB; };

	settingsPanel->BeginSection("OBJ Format");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Vertex Colors", &OBJSettings->bVertexColors)
		.SetIsVisibleAccessor(IsOBJFormat));
	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Normals", &OBJSettings->bNormals)
		.SetIsVisibleAccessor(IsOBJFormat));
	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("UV 0", &OBJSettings->bUVs)
		.SetIsVisibleAccessor(IsOBJFormat));


	settingsPanel->BeginSection("GLB Format");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Materials", &GLBSettings->bMaterials)
		.SetIsVisibleAccessor(IsGLBFormat));

	auto IsGLBFormatAndMaterials = [Settings, GLBSettings]() {
		return Settings->Format == EGSAppExportMeshesToolFormat::GLB && GLBSettings->bMaterials;
	};
	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EGSGLBImageType>("Image Type", &GLBSettings->ImageType,
			{ {(int)EGSGLBImageType::JPEG, "JPEG"},
			  {(int)EGSGLBImageType::PNG,  "PNG"} })
		.SetIsVisibleAccessor(IsGLBFormatAndMaterials));


	settingsPanel->BeginSection("Export");


	GS::ActionButtonPtr ExportButton = std::make_shared<GS::ActionButton>("Export",
		GS::ActionSource::MakeAction(
			[Tool]() { Tool->ExecuteExport_File(); })
	);
	settingsPanel->AddWidget(ExportButton);

}
