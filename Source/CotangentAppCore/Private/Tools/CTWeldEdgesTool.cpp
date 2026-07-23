#include "Tools/CTWeldEdgesTool.h"
#include "InteractiveToolManager.h"
#include "ToolDataVisualizer.h"
#include "PreviewMesh.h"
#include "Drawing/MeshWireframeComponent.h"
#include "Tools/GSToolUtils.h"
#include "Tools/CTToolUtils.h"
#include "GSToolsSystem.h"

#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputBehaviors/GSClickOrDragBehavior.h"

#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/DynamicMeshSO.h"

#include "DynamicMesh/Operations/MergeCoincidentMeshEdges.h"
#include "Operations/MeshResolveTJunctions.h"
#include "Changes/MeshReplacementChange.h"

using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTWeldEdgesTool"

bool UCTWeldEdgesToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return (GS::GetCurrentMeshTargetState() != ECurrentMeshSOTargetState::NoMeshes);
}

UInteractiveTool* UCTWeldEdgesToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	TArray<UDynamicMeshSO*> TargetMeshes = GS::GetTargetMeshSOs();
	UCTWeldEdgesTool* NewTool = NewObject<UCTWeldEdgesTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->SetTargetMeshes(TargetMeshes);
	return NewTool;
}


namespace local
{
	static const int UCTWeldEdgesTool_ShiftModifier = 1;
	static const int UCTWeldEdgesTool_CtrlModifier = 2;
}



void UCTWeldEdgesTool::Setup()
{
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::UCTWeldEdgesTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::UCTWeldEdgesTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	//DragBehavior->SetDragWheelBehavior();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::UCTWeldEdgesTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::UCTWeldEdgesTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTWeldEdgesToolSettings>(this);
	AddToolPropertySource(Settings);
	Settings->WatchProperty(Settings->bResolveTJunctions, [this](bool) { bPreviewsValid = false; });
	Settings->WatchProperty(Settings->bOnlyUnique, [this](bool) { bPreviewsValid = false; });
	Settings->WatchProperty(Settings->ToleranceScale, [this](int) { bPreviewsValid = false; });
	Settings->RestoreProperties(this);

	if (TargetMeshes.Num() == 0) {
		GetToolManager()->PostActiveToolShutdownRequest(this, EToolShutdownType::Cancel, true,
			LOCTEXT("NoTargets", "No Target Meshes"));
		return;
	}

	InitializePreviews();
	bPreviewsValid = false;
}


void UCTWeldEdgesTool::OnTick(float DeltaTime)
{
	if (!bPreviewsValid) {
		UpdateAllPreviews(true);
		bPreviewsValid = true;
	}
}

void UCTWeldEdgesTool::Render(IToolsContextRenderAPI* RenderAPI)
{
}

void UCTWeldEdgesTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
}

void UCTWeldEdgesTool::Shutdown(EToolShutdownType ShutdownType)
{
	Settings->SaveProperties(this);

	bool bAnyModified = false;
	for (bool b : ModifiedFlags)
		bAnyModified = bAnyModified || b;

	if (ShutdownType == EToolShutdownType::Accept && bAnyModified)
	{
		GS::BeginChanges(LOCTEXT("Weld", "Weld Edges"));

		for (int i = 0; i < TargetMeshes.Num(); ++i) {
			if (ModifiedFlags[i] == false)
				continue;

			// before we modify the mesh we are going to clear the selection, just in case
			if (TargetMeshes[i]->HasCurrentElementSelection()) {
				auto SelectionChange = TargetMeshes[i]->ClearCurrentElementSelection();
				if (SelectionChange.IsValid())
					GS::AddChange(TargetMeshes[i], MoveTemp(SelectionChange), LOCTEXT("ClearSelection", "Clear Selection"), false);
			}

			TargetMeshes[i]->EditMesh([&](FDynamicMesh3& EditMesh) {
				TSharedPtr<FDynamicMesh3> Before = MakeShared<FDynamicMesh3>(EditMesh);

				TUniquePtr<FDynamicMesh3> NewMesh = TargetPreviews[i]->ExtractPreviewMesh();
				TSharedPtr<FDynamicMesh3> After = MakeShared<FDynamicMesh3>(*NewMesh);
				EditMesh = MoveTemp(*NewMesh);

				// emit change on DMC for now. Should make DynamicMeshSO-level mesh changes...
				UDynamicMeshComponent* TargetObj = TargetMeshes[i]->GetMeshComponent();
				TUniquePtr<FMeshReplacementChange> Change = MakeUnique<FMeshReplacementChange>(Before, After);
				GS::AddChange(TargetObj, MoveTemp(Change), LOCTEXT("Weld", "Weld Edges"), true);
				
			});
		}

		GS::EndChanges();
	}

	for (UPreviewMesh* Preview : TargetPreviews) 
		Preview->Disconnect();
	TargetPreviews.Reset();

	for (UDynamicMeshSO* SO : TargetMeshes)
		SO->SetVisible(true);
	TargetMeshes.Reset();

	UInteractiveTool::Shutdown(ShutdownType);
}

void UCTWeldEdgesTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	//ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
	//	TEXT("SuperQ"), LOCTEXT("SuperQ", "SuperQ"),
	//	LOCTEXT("SuperQTooltip", "SuperQ Command for this Tool"),
	//	EModifierKey::None, EKeys::Q, [this]() {});
}

void UCTWeldEdgesTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}



FInputRayHit UCTWeldEdgesTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	return FInputRayHit();
}
void UCTWeldEdgesTool::OnClicked(const FInputDeviceRay& ClickPos)
{
}


FInputRayHit UCTWeldEdgesTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTWeldEdgesTool::OnClickPress(const FInputDeviceRay& PressPos)
{
}

void UCTWeldEdgesTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
}

void UCTWeldEdgesTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
}

void UCTWeldEdgesTool::OnTerminateDragSequence()
{
}


FInputRayHit UCTWeldEdgesTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTWeldEdgesTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
}

bool UCTWeldEdgesTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	return false;
}

void UCTWeldEdgesTool::OnEndHover()
{
}



void UCTWeldEdgesTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::UCTWeldEdgesTool_ShiftModifier) {
		bShiftToggle = bIsOn;
	}
	else if (ModifierID == local::UCTWeldEdgesTool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}


void UCTWeldEdgesTool::SetTargetMeshes(const TArray<UDynamicMeshSO*>& Meshes)
{
	for (auto m : Meshes)
		TargetMeshes.Add(m);
}


void UCTWeldEdgesTool::InitializePreviews()
{
	for (UDynamicMeshSO* SO : TargetMeshes) {
		
		UPreviewMesh* Preview = NewObject<UPreviewMesh>(this);
		Preview->CreateInWorld(this->TargetWorld, SO->GetTransform());
		GS::ConfigurePreviewMeshForToolSystem(Preview, true, true);
		Preview->UpdatePreview(SO->GetMeshCopy());
		TargetPreviews.Add(Preview);

		UMeshWireframeComponent* BoundaryEdges = GS::CreateWireframeComponentForPreview(Preview);
		TargetBoundaries.Add(BoundaryEdges);

		ModifiedFlags.Add(false);

		SO->SetVisible(false);
	}
}


void UCTWeldEdgesTool::UpdatePreview(UDynamicMeshSO* MeshSO, UPreviewMesh* PreviewMesh, UMeshWireframeComponent* PreviewWires, bool& bModifiedOut)
{
	// todo: could track change here by saving all boundary edges...

	FDynamicMesh3 EditMesh = MeshSO->GetMeshCopy();

	bModifiedOut = false;

	if (Settings->bResolveTJunctions) {
		FMeshResolveTJunctions TJunctions(&EditMesh);
		if (TJunctions.Apply()) {
			bModifiedOut = bModifiedOut || (TJunctions.NumSplitEdges > 0);
		}
	}

	FMergeCoincidentMeshEdges Welder(&EditMesh);
	if (Settings->bOnlyUnique)
		Welder.OnlyUniquePairs = true;
	if (Settings->ToleranceScale > 1) {
		double Multiplier = FMathd::Pow(2.0, (double)(Settings->ToleranceScale-1));
		Welder.MergeVertexTolerance *= Multiplier;
	}
	if (Welder.Apply()) {
		bModifiedOut = bModifiedOut || (Welder.InitialNumBoundaryEdges != Welder.FinalNumBoundaryEdges);
	}

	GS::RegisterEndOfFrameSceneAction([PreviewMesh, PreviewWires, LocalMesh = MoveTemp(EditMesh)]() mutable {
		PreviewMesh->UpdatePreview(MoveTemp(LocalMesh));
		PreviewWires->UpdateWireframe();
	});
}

void UCTWeldEdgesTool::UpdateAllPreviews(bool bParallel)
{
	EParallelForFlags Flags = EParallelForFlags::Unbalanced;
	if (bParallel == false)
		Flags |= EParallelForFlags::ForceSingleThread;
	ParallelFor(TargetMeshes.Num(), [&](int idx) 
	{
		UpdatePreview(TargetMeshes[idx], TargetPreviews[idx], TargetBoundaries[idx], ModifiedFlags[idx]);

	}, Flags);
}


#undef LOCTEXT_NAMESPACE

