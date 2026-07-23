#include "Tools/GSTriSelectTool.h"
#include "InteractiveToolManager.h"
#include "ModelingToolTargetUtil.h"
#include "Drawing/MeshElementsVisualizer.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicMeshOverlay.h"
#include "Utility/GSUEMeshUtil.h"


void UGSTriSelectTool::Setup()
{
	Super::Setup();

	BrushProperties->WatchProperty(BrushProperties->BrushSize, [&](float) { RecalculateBrushRadius(); } );

	this->MeshElementsDisplay->Settings->bShowWireframe = false;
	this->MeshElementsDisplay->Settings->bShowUVSeams = false;
	this->MeshElementsDisplay->Settings->bShowNormalSeams = false;
	this->MeshElementsDisplay->Settings->bShowTangentSeams = false;
	this->MeshElementsDisplay->Settings->bShowColorSeams = false;


	UDynamicMeshComponent* SourceDMC = Cast<UDynamicMeshComponent>(UE::ToolTarget::GetTargetComponent(GetTarget()));
	if (SourceDMC)
	{
		if (UDynamicMeshComponent* TargetDMC = Cast<UDynamicMeshComponent>(GetPreviewMesh()->GetRootComponent()))
		{
			TargetDMC->SetEnableFlatShading(SourceDMC->GetFlatShadingEnabled());
			if (TargetDMC->GetColorOverrideMode() == EDynamicMeshComponentColorOverrideMode::Polygroups)
				SelectionProps->FaceColorMode = EMeshFacesColorMode::ByGroup;
			else
				SelectionProps->FaceColorMode = EMeshFacesColorMode::None;
		}
	}

#ifdef USING_GSENGINE
	if (UDynamicMeshComponent* TargetDMC = Cast<UDynamicMeshComponent>(GetPreviewMesh()->GetRootComponent())) {
		TargetDMC->SetEnableBarycentricUVChannel(true, 1);
	}
#endif

}


void UGSTriSelectTool::DoSmoothBoundaryStep()
{
	SmoothSelectionBoundary();
	bFullMeshInvalidationPending = true;
}


UMeshSurfacePointTool* UGSTriSelectToolBuilder::CreateNewTool(const FToolBuilderState& SceneState) const
{
	UGSTriSelectTool* NewTool = NewObject<UGSTriSelectTool>(SceneState.ToolManager);
	NewTool->SetWorld(SceneState.World);
	return NewTool;
}