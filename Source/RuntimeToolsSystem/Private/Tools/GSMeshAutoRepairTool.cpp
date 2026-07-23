// Copyright Gradientspace Corp. All Rights Reserved.
#include "Tools/GSMeshAutoRepairTool.h"

#include "InteractiveToolManager.h"
#include "ToolSetupUtil.h"
#include "PreviewMesh.h"
#include "ModelingToolTargetUtil.h"
#include "DynamicMesh/MeshNormals.h"

#include "Utility/GSUEMeshUtil.h"
#include "GSToolsSystem.h"
#include "Tools/GSToolUtils.h"

#include "Operations/MeshSelfUnion.h"
#include "MeshOps/AutoRepairMesh.h"

using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UGSMeshAutoRepairTool"


USingleSelectionMeshEditingTool* UGSMeshAutoRepairToolBuilder::CreateNewTool(const FToolBuilderState& SceneState) const
{
	return NewObject<UGSMeshAutoRepairTool>(SceneState.ToolManager);
}



void UGSMeshAutoRepairTool::Setup()
{
	UInteractiveTool::Setup();
	SetToolDisplayName(LOCTEXT("ToolName", "AutoRepair Mesh"));

	if (!Target)
		return;

	OriginalMesh = MakeShared<FDynamicMesh3>();
	*OriginalMesh = UE::ToolTarget::GetDynamicMeshCopy(Target);

	UE::ToolTarget::SetSourceObjectVisible(Target, false);

	Settings = NewObject<UGSMeshAutoRepairToolSettings>(this);
	AddToolPropertySource(Settings);
	Settings->RestoreProperties(this);

	Settings->WatchProperty(Settings->RepairTolerance, [this](double) { bResultValid = false; });
	Settings->WatchProperty(Settings->MinEdgeLength, [this](double) { bResultValid = false; });
	Settings->WatchProperty(Settings->ErosionIterations, [this](int) { bResultValid = false; });
	Settings->WatchProperty(Settings->RemoveMode, [this](EMeshAutoRepairRemoveMode) { bResultValid = false; });
	Settings->WatchProperty(Settings->bApplySelfUnion, [this](bool) { bResultValid = false; });

	//Properties = NewObject<PropType>(this);
	//Properties->RestoreProperties(this);
	//AddToolPropertySource(Properties);
	//SetToolPropertySourceEnabled(Properties, true);

	PreviewMesh = NewObject<UPreviewMesh>(this);
	PreviewMesh->CreateInWorld(GetTargetWorld(), UE::ToolTarget::GetLocalToWorldTransform(Target));
	ToolSetupUtil::ApplyRenderingConfigurationToPreview(PreviewMesh, nullptr);
	FComponentMaterialSet MaterialSet = UE::ToolTarget::GetMaterialSet(Target, false);
	PreviewMesh->SetMaterials(MaterialSet.Materials);
	GS::ConfigurePreviewMeshForToolSystem(PreviewMesh, true, true);

	bResultValid = false;

	GetToolManager()->DisplayMessage(LOCTEXT("ToolHelpMessage", "Autorepair the mesh"), EToolMessageLevel::UserNotification);
}


void UGSMeshAutoRepairTool::UpdateResult()
{
	FDynamicMesh3 InputMesh = *OriginalMesh;

	// not handling this in GS::AutoRepairMesh yet...
	InputMesh.ReverseOrientation();

	FDynamicMesh3 RepairedMesh;
	GS::AutoRepairMeshOptions Options;
	Options.RepairTolerance = Settings->RepairTolerance;
	Options.MinEdgeLengthTol = Settings->MinEdgeLength;
	Options.ErosionIterations = Settings->ErosionIterations;
	Options.RemoveMode = (int)Settings->RemoveMode;
	bool bRepairOK = GS::AutoRepairMesh(*OriginalMesh, RepairedMesh, Options);
	if (!bRepairOK)
	{
		// C# AutoRepair backend is unavailable (the app has shown the init-failure dialog via
		// UGSCSharpSubsystem::OnInitializeFailed). Leave the preview showing the unmodified
		// input rather than an empty mesh, so Accept is a harmless no-op.
		FDynamicMesh3 Unchanged = *OriginalMesh;
		PreviewMesh->UpdatePreview(MoveTemp(Unchanged));
		return;
	}

	RepairedMesh.ReverseOrientation();

	RepairedMesh.EnableAttributes();
	FMeshNormals::InitializeOverlayToPerVertexNormals(RepairedMesh.Attributes()->PrimaryNormals());
	//GS::AddUV1BarycentricsChannel(RepairedMesh);

	if (Settings->bApplySelfUnion) 
	{
		FDynamicMesh3 Copy(RepairedMesh);
		FMeshSelfUnion Union(&Copy);
		Union.WindingThreshold = 0.9;
		Union.bTrimFlaps = true;
		Union.bSimplifyAlongNewEdges = true;
		bool bOK = Union.Compute();
		if (bOK) {
			RepairedMesh = MoveTemp(Copy);
			RepairedMesh.CompactInPlace();
		}
	}

	// set initial repaired mesh
	PreviewMesh->UpdatePreview(MoveTemp(RepairedMesh));
}


void UGSMeshAutoRepairTool::OnShutdown(EToolShutdownType ShutdownType)
{
	Settings->SaveProperties(this);

	UE::ToolTarget::SetSourceObjectVisible(Target, true);

	if (PreviewMesh)
	{
		if (ShutdownType == EToolShutdownType::Accept)
		{
			GetToolManager()->BeginUndoTransaction(LOCTEXT("OnAccept", "Repair Mesh"));

			TUniquePtr<UE::Geometry::FDynamicMesh3> ResultMesh = PreviewMesh->ExtractPreviewMesh();
			UE::ToolTarget::CommitDynamicMeshUpdate(Target, *ResultMesh, true);

			GetToolManager()->EndUndoTransaction();
		}

		PreviewMesh->Disconnect();
		PreviewMesh = nullptr;
	}
}

bool UGSMeshAutoRepairTool::CanAccept() const
{
	return PreviewMesh != nullptr;
}


void UGSMeshAutoRepairTool::OnTick(float DeltaTime)
{
	if (!bResultValid && PreviewMesh != nullptr) {
		UpdateResult();
		bResultValid = true;
	}
	// todo async things?
}


void UGSMeshAutoRepairTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}



#undef LOCTEXT_NAMESPACE





