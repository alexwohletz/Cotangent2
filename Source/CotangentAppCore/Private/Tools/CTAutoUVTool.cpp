#include "Tools/CTAutoUVTool.h"

#include "InteractiveToolManager.h"
#include "ToolSetupUtil.h"
#include "PreviewMesh.h"
#include "MeshOpPreviewHelpers.h"
#include "ModelingOperators.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Drawing/MeshElementsVisualizer.h"

#include "Materials/MaterialInstanceDynamic.h"
#include "Components/DynamicMeshComponent.h"

#include "Operators/CTAutoUVOp.h"
#include "Tools/CTToolUtils.h"
#include "Tools/GSToolUtils.h"
#include "Tools/GSAppImportMeshTool.h"
#include "MeshScene/DynamicMeshSO.h"
#include "Changes/MeshReplacementChange.h"
#include "GSToolsSystem.h"


using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTAutoUVTool"


class FCTAutoUVOpFactory : public UE::Geometry::IDynamicMeshOperatorFactory
{
public:
	UCTAutoUVTool* SourceTool = nullptr;
	TSharedPtr<const FDynamicMesh3, ESPMode::ThreadSafe> SourceMesh;

	virtual TUniquePtr<FDynamicMeshOperator> MakeNewOperator() override
	{
		TUniquePtr<FCTAutoUVOp> NewOp = MakeUnique<FCTAutoUVOp>();
		NewOp->SourceMesh = SourceMesh;
		if (SourceTool && SourceTool->Settings)
		{
			NewOp->TargetPatchCount = SourceTool->Settings->TargetPatchCount;
			NewOp->PatchNormalWeight = SourceTool->Settings->PatchNormalWeight;
			NewOp->NormalSmoothingRounds = SourceTool->Settings->SmoothingSteps;
			NewOp->NormalSmoothingAlpha = SourceTool->Settings->SmoothingAlpha;
			NewOp->MergingThreshold = SourceTool->Settings->MergingDistortionThreshold;
			NewOp->MaxNormalDeviationDeg = SourceTool->Settings->MergingAngleThreshold;
			NewOp->bRegenerateUnsetOnly = SourceTool->bHasUnsetUVs && SourceTool->Settings->bRegenerateUnsetOnly;
		}
		NewOp->SetResultTransform(FTransformSRT3d());
		return NewOp;
	}
};


bool UCTAutoUVToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return (GS::GetSingleTargetMeshSO() != nullptr);
}

UInteractiveTool* UCTAutoUVToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTAutoUVTool* NewTool = NewObject<UCTAutoUVTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->TargetMeshSO = GS::GetSingleTargetMeshSO();
	return NewTool;
}

void UCTAutoUVToolBuilder::PostSetupTool(UInteractiveTool* BaseTool, const FToolBuilderState& SceneState) const
{
	UCTAutoUVTool* Tool = Cast<UCTAutoUVTool>(BaseTool);
	if (!ensure(Tool) || !Tool->EditCompute) return;

	if (UDynamicMeshComponent* DMC = Cast<UDynamicMeshComponent>(Tool->EditCompute->PreviewMesh->GetRootComponent()))
	{
		GS::ConfigureDMCForToolSystem(DMC);
	}
}


UCTAutoUVTool::UCTAutoUVTool()
{
	UInteractiveTool::SetToolDisplayName(LOCTEXT("ToolName", "Auto UV"));
}


void UCTAutoUVTool::Setup()
{
	UInteractiveTool::Setup();

	if (!ensure(TargetMeshSO)) return;

	// Detect whether the source mesh has any triangles missing UV assignment; the unset-only
	// checkbox is only meaningful (and visible in the ToolUI) when that's the case.
	bHasUnsetUVs = false;
	TargetMeshSO->ProcessMesh([this](const FDynamicMesh3& SrcMesh) {
		if (!SrcMesh.HasAttributes()) return;
		const FDynamicMeshUVOverlay* SrcUV = SrcMesh.Attributes()->PrimaryUV();
		if (!SrcUV) return;
		for (int TID : SrcMesh.TriangleIndicesItr())
		{
			if (!SrcUV->IsSetTriangle(TID)) { bHasUnsetUVs = true; break; }
		}
	});

	Settings = NewObject<UCTAutoUVToolSettings>(this);
	Settings->RestoreProperties(this);
	// Auto-enable unset-only mode when there are unset UVs; force off otherwise (checkbox is hidden).
	Settings->bRegenerateUnsetOnly = bHasUnsetUVs;
	AddToolPropertySource(Settings);
	Settings->WatchProperty(Settings->bRegenerateUnsetOnly,       [this](bool)  { if (EditCompute) EditCompute->InvalidateResult(); });
	Settings->WatchProperty(Settings->TargetPatchCount,           [this](int)   { if (EditCompute) EditCompute->InvalidateResult(); });
	Settings->WatchProperty(Settings->PatchNormalWeight,          [this](float) { if (EditCompute) EditCompute->InvalidateResult(); });
	Settings->WatchProperty(Settings->SmoothingSteps,             [this](int)   { if (EditCompute) EditCompute->InvalidateResult(); });
	Settings->WatchProperty(Settings->SmoothingAlpha,             [this](float) { if (EditCompute) EditCompute->InvalidateResult(); });
	Settings->WatchProperty(Settings->MergingDistortionThreshold, [this](float) { if (EditCompute) EditCompute->InvalidateResult(); });
	Settings->WatchProperty(Settings->MergingAngleThreshold,      [this](float) { if (EditCompute) EditCompute->InvalidateResult(); });

	OperatorFactory = MakePimpl<FCTAutoUVOpFactory>();
	OperatorFactory->SourceTool = this;
	OperatorFactory->SourceMesh = MakeShared<FDynamicMesh3, ESPMode::ThreadSafe>(TargetMeshSO->GetMeshCopy());

	EditCompute = NewObject<UMeshOpPreviewWithBackgroundCompute>(this);
	EditCompute->Setup(TargetWorld, OperatorFactory.Get());
	ToolSetupUtil::ApplyRenderingConfigurationToPreview(EditCompute->PreviewMesh);
	EditCompute->PreviewMesh->SetTransform(TargetMeshSO->GetTransform());
	EditCompute->PreviewMesh->SetTangentsMode(EDynamicMeshComponentTangentsMode::NoTangents);

	VisualizationOptions = NewObject<UCTAutoUVTool_VisualizationOptions>(this);
	VisualizationOptions->RestoreProperties(this);
	AddToolPropertySource(VisualizationOptions);

	if (UDynamicMeshComponent* SourceDMC = TargetMeshSO->GetMeshComponent())
	{
		int32 NumMats = SourceDMC->GetNumMaterials();
		OriginalMaterials.Reserve(FMath::Max(NumMats, 1));
		for (int32 i = 0; i < NumMats; ++i)
			OriginalMaterials.Add(SourceDMC->GetMaterial(i));
	}
	if (OriginalMaterials.Num() == 0)
		OriginalMaterials.Add(GS::GetDefaultMeshMaterial());

	CheckerMaterial = ToolSetupUtil::GetUVCheckerboardMaterial(VisualizationOptions->CheckerDensity);

	EditCompute->SetVisibility(true);

	MeshElementsDisplay = NewObject<UGSAppMeshElementsVisualizerExt>(this);
	MeshElementsDisplay->CreateInWorld(TargetWorld, TargetMeshSO->GetTransform());
	MeshElementsDisplay->SetMeshAccessFunction([this](UMeshElementsVisualizer::ProcessDynamicMeshFunc ProcessFunc) {
		EditCompute->PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {
			ProcessFunc(Mesh);
		});
	});
	if (MeshElementsDisplay->Settings)
	{
		MeshElementsDisplay->Settings->WireframeColor = FColor::Black;
		MeshElementsDisplay->Settings->BoundaryEdgeColor = FColor(15, 15, 200);
	}

	EditCompute->OnOpCompleted.AddUObject(this, &UCTAutoUVTool::HandleOpCompleted);

	VisualizationOptions->WatchProperty(VisualizationOptions->VisualizationMode, [this](ECTAutoUVVisualizationMode) { UpdateVisualizationMode(); });
	VisualizationOptions->WatchProperty(VisualizationOptions->bShowBorders, [this](bool) { UpdateVisualizationMode(); });
	VisualizationOptions->WatchProperty(VisualizationOptions->bShowUVSeams, [this](bool) { UpdateVisualizationMode(); });
	VisualizationOptions->WatchProperty(VisualizationOptions->bShowNormalSeams, [this](bool) { UpdateVisualizationMode(); });
	VisualizationOptions->WatchProperty(VisualizationOptions->CheckerDensity, [this](float) { UpdateCheckerDensity(); });
	UpdateVisualizationMode();

	TargetMeshSO->SetVisible(false);

	EditCompute->InvalidateResult();

	GetToolManager()->DisplayMessage(
		LOCTEXT("StartupMessage", "Auto-generate UVs for the selected mesh. Adjust visualization options to inspect the result."),
		EToolMessageLevel::UserNotification);
}


bool UCTAutoUVTool::CanAccept() const
{
	return EditCompute && EditCompute->HaveValidNonEmptyResult();
}


void UCTAutoUVTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
	GS::ResetToDefaults(VisualizationOptions);
}


void UCTAutoUVTool::OnTick(float DeltaTime)
{
	if (EditCompute)
		EditCompute->Tick(DeltaTime);

	if (MeshElementsDisplay)
		MeshElementsDisplay->OnTick(DeltaTime);
}


void UCTAutoUVTool::HandleOpCompleted(const FDynamicMeshOperator* OpBase)
{
	if (MeshElementsDisplay)
		MeshElementsDisplay->NotifyMeshChanged();
}


void UCTAutoUVTool::UpdateVisualizationMode()
{
	if (MeshElementsDisplay && MeshElementsDisplay->Settings)
	{
		MeshElementsDisplay->Settings->bShowWireframe = false;
		MeshElementsDisplay->Settings->bShowBorders = VisualizationOptions->bShowBorders;
		MeshElementsDisplay->Settings->bShowUVSeams = VisualizationOptions->bShowUVSeams;
		MeshElementsDisplay->Settings->bShowNormalSeams = VisualizationOptions->bShowNormalSeams;
		MeshElementsDisplay->ForceSettingsModified();
	}

	if (!EditCompute) return;

	if (VisualizationOptions->VisualizationMode == ECTAutoUVVisualizationMode::UVs)
	{
		TArray<UMaterialInterface*> Materials = { CheckerMaterial };
		EditCompute->ConfigureMaterials(Materials, nullptr);
	}
	else
	{
		TArray<UMaterialInterface*> Materials;
		Materials.Reserve(OriginalMaterials.Num());
		for (UMaterialInterface* M : OriginalMaterials)
			Materials.Add(M);
		EditCompute->ConfigureMaterials(Materials, nullptr);
	}

	CurVisualizationMode = VisualizationOptions->VisualizationMode;
}


void UCTAutoUVTool::UpdateCheckerDensity()
{
	if (CheckerMaterial)
	{
		CheckerMaterial->SetScalarParameterValue(TEXT("Density"), VisualizationOptions->CheckerDensity);
	}
}


void UCTAutoUVTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings)
		Settings->SaveProperties(this);
	if (VisualizationOptions)
		VisualizationOptions->SaveProperties(this);

	if (MeshElementsDisplay)
	{
		MeshElementsDisplay->Disconnect();
		MeshElementsDisplay = nullptr;
	}

	if (EditCompute != nullptr)
	{
		FDynamicMeshOpResult ComputeResult = EditCompute->Shutdown();
		EditCompute->ClearOpFactory();
		EditCompute->OnOpCompleted.RemoveAll(this);
		EditCompute = nullptr;

		if (ShutdownType == EToolShutdownType::Accept && TargetMeshSO && ComputeResult.Mesh.IsValid())
		{
			GS::BeginChanges(LOCTEXT("AutoUV", "Auto UV"));

			if (TargetMeshSO->HasCurrentElementSelection()) {
				auto SelectionChange = TargetMeshSO->ClearCurrentElementSelection();
				if (SelectionChange.IsValid())
					GS::AddChange(TargetMeshSO, MoveTemp(SelectionChange), LOCTEXT("ClearSelection", "Clear Selection"), false);
			}

			TargetMeshSO->EditMesh([&](FDynamicMesh3& EditMesh) {
				TSharedPtr<FDynamicMesh3> Before = MakeShared<FDynamicMesh3>(EditMesh);
				TSharedPtr<FDynamicMesh3> After = MakeShared<FDynamicMesh3>(*ComputeResult.Mesh);
				EditMesh = MoveTemp(*ComputeResult.Mesh);

				UDynamicMeshComponent* TargetObj = TargetMeshSO->GetMeshComponent();
				TUniquePtr<FMeshReplacementChange> Change = MakeUnique<FMeshReplacementChange>(Before, After);
				GS::AddChange(TargetObj, MoveTemp(Change), LOCTEXT("AutoUV", "Auto UV"), true);
			});

			GS::EndChanges();
		}
	}

	if (TargetMeshSO)
		TargetMeshSO->SetVisible(true);

	UInteractiveTool::Shutdown(ShutdownType);
}


#undef LOCTEXT_NAMESPACE
