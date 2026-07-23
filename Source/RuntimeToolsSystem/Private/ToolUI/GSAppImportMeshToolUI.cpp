#include "ToolUI/GSAppImportMeshToolUI.h"
#include "Tools/GSAppImportMeshTool.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIRealTextEntry.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIWidgetFactory.h"
#include "WidgetModel/GSUIEnumSource.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIEnumButtonSet.h"

using namespace GS;


UClass* UGSAppImportMeshToolUI::GetSupportedToolClass() const
{
	return GetDefault<UGSAppImportMeshTool>()->GetClass();
}


void UGSAppImportMeshToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSAppImportMeshTool* Tool = Cast<UGSAppImportMeshTool>(BaseTool);
	if (!ensure(Tool)) return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UGSAppImportMeshTool_TransformOptions* Transform = Tool->TransformOptions;
	UGSAppImportMeshTool_OBJOptions* OBJ = Tool->OBJFormatOptions;
	UGSAppImportMeshTool_STLOptions* STL = Tool->STLFormatOptions;
	UGSAppImportMeshTool_GLTFOptions* GLTF = Tool->GLTFFormatOptions;

	std::vector<GS::EnumSource::EnumValueText> SourceUnitsValues = {
		{ (int)EGSAppImportMeshSourceUnits::Centimeters, "Centimeters" },
		{ (int)EGSAppImportMeshSourceUnits::Meters,      "Meters" },
		{ (int)EGSAppImportMeshSourceUnits::Millimeters, "Millimeters" },
		{ (int)EGSAppImportMeshSourceUnits::Inches,      "Inches" },
		{ (int)EGSAppImportMeshSourceUnits::Feet,        "Feet" },
	};
	std::vector<GS::EnumSource::EnumValueText> UpAxisValues = {
		{ (int)EGSAppImportMeshUpMode::Unmodified, "Z-Up", "Source file is already Z-up (Unreal convention)" },
		{ (int)EGSAppImportMeshUpMode::YUpToZUp,   "Y-Up", "Source file is Y-up; rotate to Z-up" },
	};
	std::vector<GS::EnumSource::EnumValueText> HandednessValues = {
		{ (int)EGSAppImportMeshHandedMode::Unmodified, "LHS", "Source file is already Left-Handed (Unreal convention)" },
		{ (int)EGSAppImportMeshHandedMode::RHStoLHS,   "RHS", "Source file is Right-Handed; mirror to Left-Handed" },
	};
	std::vector<GS::EnumSource::EnumValueText> PivotValues = {
		{ (int)EGSAppImportMeshPivotMode::FromFile, "From File", "Keep the pivot location from the source file" },
		{ (int)EGSAppImportMeshPivotMode::Center,   "Center",    "Move pivot to the bounding-box center" },
		{ (int)EGSAppImportMeshPivotMode::Base,     "Base",      "Move pivot to the bounding-box center-base" },
	};

	settingsPanel->BeginSection("Transform");

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EGSAppImportMeshSourceUnits>(
			"Source Units", &Transform->SourceUnits, SourceUnitsValues)
		.SetTooltip("Units of the source file; mesh is converted to UE units (centimeters)"));

	settingsPanel->AddWidget(
		WidgetFactory::TextEntryDouble("Scale", &Transform->Scale, Vector2d(0.0001, 100000.0))
		.SetTooltip("Additional scale factor applied to the imported mesh"));

	settingsPanel->AddWidget(
		WidgetFactory::EnumButtonSet<EGSAppImportMeshUpMode>(
			"Up Axis", &Transform->UpTransform, UpAxisValues));

	settingsPanel->AddWidget(
		WidgetFactory::EnumButtonSet<EGSAppImportMeshHandedMode>(
			"Handedness", &Transform->HandedTransform, HandednessValues));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Invert", &Transform->bInvert)
		.SetTooltip("Invert triangle orientation and normal direction"));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<EGSAppImportMeshPivotMode>(
			"Pivot", &Transform->PivotLocation, PivotValues));


	std::vector<GS::EnumSource::EnumValueText> GroupModeValues = {
		{ (int)EGSAppImportMeshGroupLayerType::FromFile,            "From File",   "Use grouping information from the source file" },
		{ (int)EGSAppImportMeshGroupLayerType::PerPolygon,          "Per Polygon", "One Polygroup per source polygon" },
		{ (int)EGSAppImportMeshGroupLayerType::ConnectedComponents, "Components",  "One Polygroup per connected component" },
		{ (int)EGSAppImportMeshGroupLayerType::UVIslands,           "UV Islands",  "One Polygroup per UV island" },
	};

	settingsPanel->BeginSection("OBJ Options");

	GS::WidgetPtr OBJIgnoreColorsWidget = WidgetFactory::Checkbox("Ignore Colors", &OBJ->bIgnoreColors)
		.SetTooltip("Discard per-vertex colors stored in the OBJ file");
	GS::WidgetPtr OBJWeldWidget = WidgetFactory::Checkbox("Weld Vertices", &OBJ->bWeldVertices)
		.SetTooltip("Merge coincident boundary edges after import (welds duplicate vertices)");
	GS::WidgetPtr OBJGroupModeWidget = WidgetFactory::EnumDropDown<EGSAppImportMeshGroupLayerType>(
			"Polygroups", &OBJ->GroupMode, GroupModeValues)
		.SetTooltip("How Polygroups on the imported mesh should be determined");

	settingsPanel->AddWidget(OBJIgnoreColorsWidget);
	settingsPanel->AddWidget(OBJWeldWidget);
	settingsPanel->AddWidget(OBJGroupModeWidget);


	settingsPanel->BeginSection("STL Options");

	GS::WidgetPtr STLWeldWidget = WidgetFactory::Checkbox("Weld Vertices", &STL->bWeldVertices)
		.SetTooltip("Merge coincident vertices after import (STL files store unwelded triangle soup)");
	settingsPanel->AddWidget(STLWeldWidget);


	settingsPanel->BeginSection("GLTF Options");

	GS::WidgetPtr GLTFIgnoreColorsWidget = WidgetFactory::Checkbox("Ignore Colors", &GLTF->bIgnoreColors)
		.SetTooltip("Discard per-vertex COLOR_0 attribute from the source file");
	GS::WidgetPtr GLTFIgnoreNormalsWidget = WidgetFactory::Checkbox("Ignore Normals", &GLTF->bIgnoreNormals)
		.SetTooltip("Discard NORMAL attribute from the source file (recompute per-vertex normals)");
	GS::WidgetPtr GLTFIgnoreUVsWidget = WidgetFactory::Checkbox("Ignore UVs", &GLTF->bIgnoreUVs)
		.SetTooltip("Discard TEXCOORD_0 attribute from the source file");
	GS::WidgetPtr GLTFWeldWidget = WidgetFactory::Checkbox("Weld Vertices", &GLTF->bWeldVertices)
		.SetTooltip("Merge coincident boundary edges after import (welds duplicate vertices)");

	settingsPanel->AddWidget(GLTFIgnoreColorsWidget);
	settingsPanel->AddWidget(GLTFIgnoreNormalsWidget);
	settingsPanel->AddWidget(GLTFIgnoreUVsWidget);
	settingsPanel->AddWidget(GLTFWeldWidget);


	std::vector<GS::EnumSource::EnumValueText> VizModeValues = {
		{ (int)EGSAppImportMeshVisualizationMode::Shaded,       "Shaded" },
		{ (int)EGSAppImportMeshVisualizationMode::VertexColors, "Colors", "Show vertex colors" },
		{ (int)EGSAppImportMeshVisualizationMode::Polygroups,   "Groups", "Show polygroup colors" },
	};

	settingsPanel->BeginSection("Visualization");

	settingsPanel->AddWidget(
		WidgetFactory::EnumButtonSet<EGSAppImportMeshVisualizationMode>(
			"Mode", &Tool->VisualizationOptions->VisualizationMode, VizModeValues));

	settingsPanel->AddWidget(
		WidgetFactory::ToggleButtonSet("Overlays", {
			{ "Borders",      "Show mesh boundary edges",         &Tool->VisualizationOptions->bShowBorders },
			{ "UV Seams",     "Show UV seam edges",               &Tool->VisualizationOptions->bShowUVSeams },
			{ "Normal Seams", "Show normal-discontinuity edges",  &Tool->VisualizationOptions->bShowNormalSeams },
		}));


	// Show only the per-format section that matches the active file. Setup() blocks on
	// the modal file picker, so by the time InitializeUI runs here, the format is settled.
	const bool bHaveFile = Tool->HasImportedFile();
	const EGSAppImportMeshFormatType ActiveType = Tool->GetActiveImportType();
	const bool bIsOBJ = bHaveFile && ActiveType == EGSAppImportMeshFormatType::OBJFormat;
	const bool bIsSTL = bHaveFile && ActiveType == EGSAppImportMeshFormatType::STLFormat;
	const bool bIsGLTF = bHaveFile && (ActiveType == EGSAppImportMeshFormatType::GLTFFormat
									|| ActiveType == EGSAppImportMeshFormatType::GLBFormat);
	OBJIgnoreColorsWidget->SetIsVisible(bIsOBJ);
	OBJWeldWidget->SetIsVisible(bIsOBJ);
	OBJGroupModeWidget->SetIsVisible(bIsOBJ);
	STLWeldWidget->SetIsVisible(bIsSTL);
	GLTFIgnoreColorsWidget->SetIsVisible(bIsGLTF);
	GLTFIgnoreNormalsWidget->SetIsVisible(bIsGLTF);
	GLTFIgnoreUVsWidget->SetIsVisible(bIsGLTF);
	GLTFWeldWidget->SetIsVisible(bIsGLTF);
}
