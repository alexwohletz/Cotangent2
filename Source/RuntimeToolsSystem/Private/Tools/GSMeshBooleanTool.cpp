#include "Tools/GSMeshBooleanTool.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "Tools/GSToolUtils.h"


#include "ToolBuilderUtil.h"
#include "ModelingToolTargetUtil.h"
#include "DynamicMesh/MeshTransforms.h"
#include "DynamicMeshToMeshDescription.h"

#include "GSToolsSystem.h"

#define LOCTEXT_NAMESPACE "UGSMeshBooleanTool"

using namespace UE::Geometry;

UMultiSelectionMeshEditingTool* UGSMeshBooleanToolBuilder::CreateNewTool(const FToolBuilderState& SceneState) const
{
	return NewObject<UGSMeshBooleanTool>(SceneState.ToolManager);
}

void UGSMeshBooleanTool::Setup()
{
	UCSGMeshesTool::Setup();

	this->CSGProperties->bTryFixHoles = true;
	// write to first input asset
	this->HandleSourcesProperties->OutputWriteTo = EBaseCreateFromSelectedTargetType::FirstInputObject;
	// set to keep sources because we will handle deleting SceneObjects ourselves. We cannot
	// allow the Tool to do it because it will just call Actor.Destroy(), but we actually want
	// to keep the Actor around for undo/redo
	this->HandleSourcesProperties->HandleInputs = EHandleSourcesMethod::KeepSources;

	// mirror properties we want to expose at runtime 
	RuntimeProperties = NewObject<UGSMeshBooleanToolProperties>(this);

	RuntimeProperties->OperationType = (EGSMeshBooleanOpType)(int)CSGProperties->Operation;
	RuntimeProperties->WatchProperty(RuntimeProperties->OperationType,
		[this](EGSMeshBooleanOpType NewType) { CSGProperties->Operation = (ECSGOperation)NewType; Preview->InvalidateResult(); });

	AddToolPropertySource(RuntimeProperties);

	GS::ConfigurePreviewMeshForToolSystem(Preview->PreviewMesh, true, true);
}


void UGSMeshBooleanTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (ShutdownType == EToolShutdownType::Accept)
	{
		GetToolManager()->BeginUndoTransaction(GetActionName());

		// base UCSGMeshesTool will delete the Actor but we need to also delete the SO...
		AActor* KeepActor = UE::ToolTarget::GetTargetActor(Targets[0]);
		UGSSceneObject* KeepSO = UGSSceneSubsystem::Get()->FindSceneObjectByActor(KeepActor);
		UGSSceneSubsystem::Get()->SetSelected(KeepSO, true, false);
		UGSSceneSubsystem::Get()->DeleteSelectedSceneObjects(KeepActor);
	}

	UCSGMeshesTool::Shutdown(ShutdownType);

	if (ShutdownType == EToolShutdownType::Accept)
	{
		GetToolManager()->EndUndoTransaction();
	}
}

void UGSMeshBooleanTool::ResetToDefaults()
{
	GS::ResetToDefaults(CSGProperties);
	GS::ResetToDefaults(RuntimeProperties);
}


#undef LOCTEXT_NAMESPACE