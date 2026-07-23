#include "Tools/GSRemeshMeshTool.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"

#include "ToolBuilderUtil.h"
#include "MeshQueries.h"
#include "TriangleTypes.h"
#include "Drawing/MeshElementsVisualizer.h"
#include "CleaningOps/RemeshMeshOp.h"

#include "Math/GSMath.h"
#include "Utility/GSUEMeshUtil.h"
#include "GSToolsSystem.h"
#include "Tools/GSToolUtils.h"

using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UGSRemeshMeshTool"

UMultiSelectionMeshEditingTool* UGSRemeshMeshToolBuilder::CreateNewTool(const FToolBuilderState& SceneState) const
{
	return NewObject<UGSRemeshMeshTool>(SceneState.ToolManager);
}


static double CalculateTargetEdgeLength(const FDynamicMesh3* Mesh, int TargetTriCount, double PrecomputedMeshArea)
{
	double InitialMeshArea = PrecomputedMeshArea;
	if (InitialMeshArea <= 0)
	{
		InitialMeshArea = TMeshQueries<FDynamicMesh3>::GetVolumeArea(*Mesh).Y;
	}

	double TargetTriArea = InitialMeshArea / (double)TargetTriCount;
	double EdgeLen = TriangleUtil::EquilateralEdgeLengthForArea(TargetTriArea);
	return (double)FMath::RoundToInt(EdgeLen * 100.0) / 100.0;
}



void UGSRemeshMeshTool::Setup()
{
	URemeshMeshTool::Setup();

	// disable most of visualization
	this->MeshElementsDisplay->Settings->bShowWireframe = false;
	this->MeshElementsDisplay->Settings->bShowUVSeams = false;
	this->MeshElementsDisplay->Settings->bShowNormalSeams = false;
	this->MeshElementsDisplay->Settings->bShowTangentSeams = false;
	this->MeshElementsDisplay->Settings->bShowColorSeams = false;

	GS::ConfigurePreviewMeshForToolSystem(Preview->PreviewMesh, true, true);

	//BasicProperties->MaterialBoundaryConstraint = EMaterialBoundaryConstraint::Ignore;

	// disable wireframe because it crashes at runtime
	//this->BasicProperties->bShowWireframe = false;

	InitialTriCount = OriginalMesh->TriangleCount();
	InitialTargetEdgeLength = CalculateTargetEdgeLength(OriginalMesh.Get(), GetInitialTriCount(), InitialMeshArea);

	TargetType = ERemeshTargetType::TrianglePercent;
	TargetCount = BasicProperties->TargetTriangleCount;
	TargetPercent = GS::Clamp( (int)( (double)TargetCount / (double)TargetPercent * 100.0), 1, 100 );
	TargetEdgeLengthPercent = 100;

	UpdateParameters();

	// hardcoded for cotangent..
	BasicProperties->bDiscardAttributes = true;
	BasicProperties->bPreserveSharpEdges = false;
	// forcing this to improve results on Free boundaries. Otherwise it's broken.
	BasicProperties->bReprojectConstraints = true;
	BasicProperties->SmoothingType = ERemeshSmoothingType::Uniform;
	// fast-pass is not as good, doesn't smooth properly
	BasicProperties->RemeshType = ERemeshType::FullPass;


	// handling these via our wrapped target type params
	//BasicProperties->WatchProperty(BasicProperties->TargetTriangleCount, [&](int) { Preview->InvalidateResult(); });
	//BasicProperties->WatchProperty(BasicProperties->bUseTargetEdgeLength, [&](bool) { Preview->InvalidateResult(); });

	BasicProperties->WatchProperty(BasicProperties->bPreserveSharpEdges, [&](bool) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->bDiscardAttributes, [&](bool) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->bReproject, [&](bool) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->bReprojectConstraints, [&](bool) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->bFlips, [&](bool) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->bSplits, [&](bool) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->bCollapses, [&](bool) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->bCollapses, [&](bool) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->bPreventNormalFlips, [&](bool) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->bPreventNormalFlips, [&](bool) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->bPreventTinyTriangles, [&](bool) { Preview->InvalidateResult(); });

	BasicProperties->WatchProperty(BasicProperties->SmoothingType, [&](ERemeshSmoothingType) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->SmoothingStrength, [&](float) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->RemeshType, [&](ERemeshType) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->MeshBoundaryConstraint, [&](EMeshBoundaryConstraint) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->GroupBoundaryConstraint, [&](EGroupBoundaryConstraint) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->RemeshIterations, [&](int) { Preview->InvalidateResult(); });
	BasicProperties->WatchProperty(BasicProperties->MaxRemeshIterations, [&](int) { Preview->InvalidateResult(); });

	// why does this have to invalidate?
	BasicProperties->WatchProperty(BasicProperties->bShowGroupColors, [&](bool) { Preview->InvalidateResult(); });
}

void UGSRemeshMeshTool::ResetToDefaults()
{
	GS::ResetToDefaults(BasicProperties);

	// re-set cotan defaults (from above)
	BasicProperties->bDiscardAttributes = true;
	BasicProperties->bPreserveSharpEdges = false;
	BasicProperties->bReprojectConstraints = true;
	BasicProperties->SmoothingType = ERemeshSmoothingType::Uniform;
	BasicProperties->RemeshType = ERemeshType::FullPass;

	// leave Target and Count/Percent unchanged, just do an update of internal properties
	UpdateParameters();
}



int UGSRemeshMeshTool::GetInitialTriCount() const
{
	return OriginalMesh->TriangleCount();
}


void UGSRemeshMeshTool::SetTargetType(ERemeshTargetType NewType)
{
	if (TargetType == NewType) return;
	TargetType = NewType;
	UpdateParameters();
}

void UGSRemeshMeshTool::SetTargetCount(int Count)
{
	Count = GS::Clamp(Count, 1, 10000000 );
	if (TargetCount == Count) return;
	TargetCount = Count;
	TargetPercent = (int)( (double)TargetCount / (double)InitialTriCount * 100.0 );
	UpdateParameters();
}

void UGSRemeshMeshTool::SetTargetPercent(int Percent)
{
	Percent = GS::Clamp(Percent, 1, 1000);
	if (TargetPercent == Percent) return;
	TargetPercent = Percent;
	TargetCount = (int)(TargetPercent/100.0 * InitialTriCount);
	UpdateParameters();
}

void UGSRemeshMeshTool::SetTargetEdgeLengthPercent(int Percent)
{
	Percent = GS::Clamp(Percent, 1, 1000);
	if (TargetEdgeLengthPercent == Percent) return;
	TargetEdgeLengthPercent = Percent;
	UpdateParameters();
}


void UGSRemeshMeshTool::UpdateParameters()
{
	if (TargetType == ERemeshTargetType::TriangleCount) {
		BasicProperties->bUseTargetEdgeLength = false;
		BasicProperties->TargetTriangleCount = TargetCount;
	}
	else if (TargetType == ERemeshTargetType::TrianglePercent) {
		double PercentCount = ((double)TargetPercent / 100.0) * (double)GetInitialTriCount();
		int SaneMax = GS::Clamp(100 * GetInitialTriCount(), 100000, 10000000);
		int SaneCount = GS::Clamp( (int)PercentCount, 1, SaneMax);
		BasicProperties->bUseTargetEdgeLength = false;
		BasicProperties->TargetTriangleCount = SaneCount;
	}
	else if (TargetType == ERemeshTargetType::EdgeLengthPercent) {
		double PercentLength = ((double)TargetEdgeLengthPercent / 100.0) * InitialTargetEdgeLength;
		BasicProperties->bUseTargetEdgeLength = true;
		BasicProperties->TargetEdgeLength = PercentLength;
		BasicProperties->TargetTriangleCount = 5000;
	}

	Preview->InvalidateResult();
}


TUniquePtr<FDynamicMeshOperator> UGSRemeshMeshTool::MakeNewOperator()
{
	TUniquePtr<FDynamicMeshOperator> Operator = URemeshMeshTool::MakeNewOperator();

	//FRemeshMeshOp* RemeshOp = static_cast<FRemeshMeshOp*>(Operator.Get());
	//if (BasicProperties->MeshBoundaryConstraint == EMeshBoundaryConstraint::Free)
	//	BasicProperties->bReprojectConstraints = true;

	return Operator;
}


#undef LOCTEXT_NAMESPACE