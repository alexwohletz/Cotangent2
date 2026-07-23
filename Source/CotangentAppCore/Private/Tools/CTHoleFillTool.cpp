// Copyright Gradientspace Corp. All Rights Reserved.
#include "Tools/CTHoleFillTool.h"

#include "InteractiveToolManager.h"
#include "MeshOpPreviewHelpers.h"
#include "ModelingOperators.h"
#include "ModelingToolTargetUtil.h"
#include "PreviewMesh.h"
#include "Selection/BoundarySelectionMechanic.h"
#include "TargetInterfaces/PrimitiveComponentBackedTarget.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicMeshOverlay.h"

#include "GSToolsSystem.h"
#include "Tools/GSToolUtils.h"

using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UCTHoleFillTool"


USingleSelectionMeshEditingTool* UCTHoleFillToolBuilder::CreateNewTool(const FToolBuilderState& SceneState) const
{
	return NewObject<UCTHoleFillTool>(SceneState.ToolManager);
}


void UCTHoleFillTool::Setup()
{
	UHoleFillTool::Setup();

	if (Preview && Preview->PreviewMesh)
	{
		GS::ConfigurePreviewMeshForToolSystem(Preview->PreviewMesh, true, true);
	}

	// snapshot all initial TriangleIDs; anything not in this set is a fill triangle
	InitialTriangleIDs.Reset();
	if (OriginalMesh.IsValid())
	{
		InitialTriangleIDs.Reserve(OriginalMesh->TriangleCount());
		for (int32 TID : OriginalMesh->TriangleIndicesItr())
		{
			InitialTriangleIDs.Add(TID);
		}
	}

	// flag a clear after each op so the live preview also shows fill tris with no UVs
	if (Preview)
	{
		Preview->OnOpCompleted.AddLambda([this](const FDynamicMeshOperator*) {
			bPendingClearFillUVs = true;
		});
	}
}


void UCTHoleFillTool::OnTick(float DeltaTime)
{
	UHoleFillTool::OnTick(DeltaTime);

	if (bPendingClearFillUVs && Preview && Preview->PreviewMesh)
	{
		bPendingClearFillUVs = false;
		Preview->PreviewMesh->EditMesh([this](FDynamicMesh3& Mesh) {
			ClearFillTriangleUVs(Mesh);
		});
	}
}


void UCTHoleFillTool::ClearFillTriangleUVs(FDynamicMesh3& Mesh)
{
	if (!Mesh.HasAttributes()) return;
	FDynamicMeshAttributeSet* Attribs = Mesh.Attributes();
	int NumLayers = Attribs->NumUVLayers();
	for (int32 TID : Mesh.TriangleIndicesItr())
	{
		if (InitialTriangleIDs.Contains(TID)) continue;
		for (int Layer = 0; Layer < NumLayers; ++Layer)
		{
			FDynamicMeshUVOverlay* UVOverlay = Attribs->GetUVLayer(Layer);
			if (UVOverlay && UVOverlay->IsSetTriangle(TID))
			{
				UVOverlay->UnsetTriangle(TID);
			}
		}
	}
}


void UCTHoleFillTool::OnShutdown(EToolShutdownType ShutdownType)
{
	// NOTE: this is a copy of UHoleFillTool::OnShutdown so we can modify the result
	// mesh before it is committed. Do NOT call UHoleFillTool::OnShutdown.

	Properties->SaveProperties(this);
	SmoothHoleFillProperties->SaveProperties(this);

	if (SelectionMechanic)
	{
		SelectionMechanic->Shutdown();
	}

	Cast<IPrimitiveComponentBackedTarget>(Target)->SetOwnerVisibility(true);

	FDynamicMeshOpResult Result = Preview->Shutdown();
	if (ShutdownType == EToolShutdownType::Accept)
	{
		GetToolManager()->BeginUndoTransaction(LOCTEXT("HoleFillToolTransactionName", "Hole Fill Tool"));

		check(Result.Mesh.Get() != nullptr);

		ClearFillTriangleUVs(*Result.Mesh.Get());

		Result.Mesh->CompactInPlace();

		UE::ToolTarget::CommitDynamicMeshUpdate(Target, *Result.Mesh.Get(), true);

		GetToolManager()->EndUndoTransaction();
	}
}


void UCTHoleFillTool::ResetToDefaults()
{
	GS::ResetToDefaults(Properties);
	GS::ResetToDefaults(SmoothHoleFillProperties);
}

#undef LOCTEXT_NAMESPACE
