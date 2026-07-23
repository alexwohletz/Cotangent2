#include "Tools/GSPolyEditTool.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"

#include "ToolBuilderUtil.h"

#define LOCTEXT_NAMESPACE "URuntimeEditMeshPolygonsTool"


USingleTargetWithSelectionTool* UGSPolyEditToolBuilder::CreateNewTool(const FToolBuilderState& SceneState) const
{
	UGSPolyEditTool* PolyEditTool = NewObject<UGSPolyEditTool>(SceneState.ToolManager);
	PolyEditTool->LocalTargetWorld = SceneState.World;
	return PolyEditTool;
}




void UGSPolyEditTool::Setup()
{
	UEditMeshPolygonsTool::Setup();

	// mirror properties we want to expose at runtime 
	RuntimeProperties = NewObject<UGSPolyEditToolProperties>(this);

	AddToolPropertySource(RuntimeProperties);

	check(GEngine->WireframeMaterial != nullptr);
}


void UGSPolyEditTool::BeginExtrudeAction()
{
	RequestAction(EEditMeshPolygonsToolActions::Extrude);
}

void UGSPolyEditTool::BeginInsetAction()
{
	RequestAction(EEditMeshPolygonsToolActions::Inset);
}


void UGSPolyEditTool::BeginOutsetAction()
{
	RequestAction(EEditMeshPolygonsToolActions::Outset);
}

void UGSPolyEditTool::BeginCutFacesAction()
{
	RequestAction(EEditMeshPolygonsToolActions::CutFaces);
}

UWorld* UGSPolyEditTool::GetWorld() const
{ 
	return this->LocalTargetWorld;
}


#undef LOCTEXT_NAMESPACE