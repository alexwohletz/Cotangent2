#include "Tools/GSPlaneCutTool.h"
#include "GSToolsSystem.h"
#include "Tools/GSToolUtils.h"

void UGSPlaneCutTool::Setup()
{
	UPlaneCutTool::Setup();

	UPlaneCutToolProperties* CutProperties = GetPlaneCutProperties();

	CutProperties->WatchProperty(CutProperties->bFillCutHole, [&](bool) { InvalidatePreviews(); });
	CutProperties->WatchProperty(CutProperties->bFillSpans, [&](bool) { InvalidatePreviews(); });
	CutProperties->WatchProperty(CutProperties->bSimplifyAlongCut, [&](bool) { InvalidatePreviews(); });
	CutProperties->WatchProperty(CutProperties->bKeepBothHalves, [&](bool) { InvalidatePreviews(); });
	CutProperties->WatchProperty(CutProperties->SpacingBetweenHalves, [&](float) { InvalidatePreviews(); });
	CutProperties->WatchProperty(CutProperties->bExportSeparatedPiecesAsNewMeshAssets, [&](bool) { InvalidatePreviews(); });
	CutProperties->WatchProperty(CutProperties->bShowPreview, [&](bool) { UpdateVisibility(); InvalidatePreviews(); });

	for (UMeshOpPreviewWithBackgroundCompute* Preview : Previews) {
		GS::ConfigurePreviewMeshForToolSystem(Preview->PreviewMesh, true, true);
	}
}

void UGSPlaneCutTool::ResetToDefaults()
{
	GS::ResetToDefaults(GetPlaneCutProperties());
}



UMultiSelectionMeshEditingTool* UGSPlaneCutToolBuilder::CreateNewTool(const FToolBuilderState& SceneState) const
{
	return NewObject<UGSPlaneCutTool>(SceneState.ToolManager);
}