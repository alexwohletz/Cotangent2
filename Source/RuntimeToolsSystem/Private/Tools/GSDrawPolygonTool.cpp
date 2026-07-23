#include "Tools/GSDrawPolygonTool.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "MeshScene/GSSceneSubsystem.h"

#define LOCTEXT_NAMESPACE "UGSDrawPolygonTool"

UInteractiveTool* UGSDrawPolygonToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UGSDrawPolygonTool* NewTool = NewObject<UGSDrawPolygonTool>(SceneState.ToolManager);
	NewTool->SetWorld(SceneState.World);
	return NewTool;
}



void UGSDrawPolygonTool::Setup()
{
	UDrawPolygonTool::Setup();

	// initialize to drawing material
	this->MaterialProperties->Material = UGSSceneSubsystem::Get()->StandardMeshMaterial;

	// mirror properties we want to expose at runtime 
	RuntimeProperties = NewObject<UGSDrawPolygonToolProperties>(this);

	RuntimeProperties->SelectedPolygonType = (int)PolygonProperties->PolygonDrawMode;
	RuntimeProperties->WatchProperty(RuntimeProperties->SelectedPolygonType,
		[this](int NewType) { PolygonProperties->PolygonDrawMode = (EDrawPolygonDrawMode)NewType; });

	AddToolPropertySource(RuntimeProperties);
}


#undef LOCTEXT_NAMESPACE