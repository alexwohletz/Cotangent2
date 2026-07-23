#include "Tools/GSAddPrimitiveTool.h"
#include "Tools/GSToolUtils.h"
#include "GSToolsSystem.h"

#include "AddPrimitiveTool.h"
#include "InteractiveToolManager.h"
#include "Generators/GridBoxMeshGenerator.h"

using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UGSAddBoxPrimitiveTool"

UInteractiveTool* UGSAddBoxPrimitiveToolBuilder::BuildTool(const FToolBuilderState& SceneState) const 
{
	UGSAddBoxPrimitiveTool* NewTool = NewObject<UGSAddBoxPrimitiveTool>(SceneState.ToolManager);
	NewTool->SetWorld(SceneState.World);
	return NewTool;
}

UGSAddBoxPrimitiveTool::UGSAddBoxPrimitiveTool(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UProceduralBoxToolProperties>(TEXT("ShapeSettings")))
{
	AssetName = TEXT("Box");
	UInteractiveTool::SetToolDisplayName(LOCTEXT("BoxToolName", "Create Box"));
}

void UGSAddBoxPrimitiveTool::Setup()
{
	UAddPrimitiveTool::Setup();

	GS::ConfigurePreviewMeshForToolSystem(this->PreviewMesh, true, true, false);
	MaterialProperties->Material = this->PreviewMesh->GetMaterial(0);
}

void UGSAddBoxPrimitiveTool::GenerateMesh(FDynamicMesh3* OutMesh) const
{
	FGridBoxMeshGenerator BoxGen;
	const UProceduralBoxToolProperties* BoxSettings = GetBoxProperties();
	BoxGen.Box = UE::Geometry::FOrientedBox3d(FVector3d::Zero(), 0.5 * FVector3d(BoxSettings->Depth, BoxSettings->Width, BoxSettings->Height));
	BoxGen.EdgeVertices = FIndex3i(BoxSettings->DepthSubdivisions + 1,
		BoxSettings->WidthSubdivisions + 1,
		BoxSettings->HeightSubdivisions + 1);
	BoxGen.bPolygroupPerQuad = ShapeSettings->PolygroupMode == EMakeMeshPolygroupMode::PerQuad;
	BoxGen.Generate();
	OutMesh->Copy(&BoxGen);
}

void UGSAddBoxPrimitiveTool::NotifyToolSettingsModified()
{
	this->OnPropertyModified(nullptr, nullptr);
}

void UGSAddBoxPrimitiveTool::ResetToDefaults()
{
	GS::ResetToDefaults(GetBoxProperties());

	NotifyToolSettingsModified();
}


#undef LOCTEXT_NAMESPACE