#include "Tools/GSMakeSolidTool.h"

#include "ModelingToolTargetUtil.h"
#include "GSToolsSystem.h"
#include "Tools/GSToolUtils.h"


void UGSMakeSolidTool::SetupProperties()
{
	Super::SetupProperties();

	SolidifyProperties->WatchProperty(SolidifyProperties->WindingThreshold, [&](double) { Preview->InvalidateResult(); });
	SolidifyProperties->WatchProperty(SolidifyProperties->bApplyThickenShells, [&](bool) { Preview->InvalidateResult(); });
	SolidifyProperties->WatchProperty(SolidifyProperties->ThickenShells, [&](double) { Preview->InvalidateResult(); });

	VoxProperties->WatchProperty(VoxProperties->VoxelCount, [&](int) { Preview->InvalidateResult(); });
	VoxProperties->WatchProperty(VoxProperties->bRemoveInternalSurfaces, [&](bool) { Preview->InvalidateResult(); });
	VoxProperties->WatchProperty(VoxProperties->CubeRootMinComponentVolume, [&](double) { Preview->InvalidateResult(); });
	VoxProperties->WatchProperty(VoxProperties->bAutoSimplify, [&](bool) { Preview->InvalidateResult(); });
	VoxProperties->WatchProperty(VoxProperties->SimplifyMaxErrorFactor, [&](double) { Preview->InvalidateResult(); });
}


void UGSMakeSolidTool::SetPreviewCallbacks()
{
	Super::SetPreviewCallbacks();

	CollisionProperties->bTransferCollision = false;

	//HandleSourcesProperties->OutputWriteTo = EBaseCreateFromSelectedTargetType::FirstInputObject;
	HandleSourcesProperties->OutputWriteTo = EBaseCreateFromSelectedTargetType::NewObject;
	HandleSourcesProperties->HandleInputs = EHandleSourcesMethod::KeepSources;


}

void UGSMakeSolidTool::ConvertInputsAndSetPreviewMaterials(bool bSetPreviewMesh)
{
	Super::ConvertInputsAndSetPreviewMaterials(bSetPreviewMesh);
	if (Preview) {
		Preview->ConfigureMaterials(
			UE::ToolTarget::GetMaterialSet(Targets[0]).Materials[0],
			Preview->WorkingMaterial
		);
		GS::ConfigurePreviewMeshForToolSystem(Preview->PreviewMesh, true, true);
	}
}

void UGSMakeSolidTool::ResetToDefaults()
{
	GS::ResetToDefaults(SolidifyProperties);
	GS::ResetToDefaults(VoxProperties);
}



UMultiSelectionMeshEditingTool* UGSMakeSolidToolBuilder::CreateNewTool(const FToolBuilderState& SceneState) const
{
	return NewObject<UGSMakeSolidTool>(SceneState.ToolManager);
}