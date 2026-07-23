#include "Tools/CTSplitMeshesTool.h"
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

#include "Selections/MeshConnectedComponents.h"
#include "DynamicMeshEditor.h"
#include "DynamicMesh/MeshTransforms.h"

using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTSplitMeshesTool"

bool UCTSplitMeshesToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return (GS::GetCurrentMeshTargetState() != ECurrentMeshSOTargetState::NoMeshes);
}

UInteractiveTool* UCTSplitMeshesToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	TArray<UDynamicMeshSO*> TargetMeshes = GS::GetTargetMeshSOs();
	UCTSplitMeshesTool* NewTool = NewObject<UCTSplitMeshesTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->SetTargetMeshes(TargetMeshes);
	return NewTool;
}


namespace local
{
	static const int UCTSplitMeshesTool_ShiftModifier = 1;
	static const int UCTSplitMeshesTool_CtrlModifier = 2;
}



void UCTSplitMeshesTool::Setup()
{
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::UCTSplitMeshesTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::UCTSplitMeshesTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	//DragBehavior->SetDragWheelBehavior();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::UCTSplitMeshesTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::UCTSplitMeshesTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTSplitMeshesToolSettings>(this);
	AddToolPropertySource(Settings);
	Settings->WatchProperty(Settings->SplitMode, [this](ECTSplitMeshesMode) { bPreviewsValid = false; });
	Settings->RestoreProperties(this);

	if (TargetMeshes.Num() == 0) {
		GetToolManager()->PostActiveToolShutdownRequest(this, EToolShutdownType::Cancel, true,
			LOCTEXT("NoTargets", "No Target Meshes"));
		return;
	}

	InitializePreviews();
	bPreviewsValid = false;
}


void UCTSplitMeshesTool::OnTick(float DeltaTime)
{
	if (!bPreviewsValid) {
		UpdateAllPreviews(true);
		bPreviewsValid = true;
	}
}

void UCTSplitMeshesTool::Render(IToolsContextRenderAPI* RenderAPI)
{
}

void UCTSplitMeshesTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
}

void UCTSplitMeshesTool::Shutdown(EToolShutdownType ShutdownType)
{
	Settings->SaveProperties(this);

	bool bAnyModified = false;
	for (bool b : ModifiedFlags)
		bAnyModified = bAnyModified || b;

	if (ShutdownType == EToolShutdownType::Accept && bAnyModified)
	{
		GS::BeginChanges(LOCTEXT("Split", "Split Meshes"));

		UGSSceneSubsystem::Get()->ClearSelection();

		TArray<UGSSceneObject*> NewSceneObjects;
		for (int ti = 0; ti < TargetMeshes.Num(); ++ti) {
			if (ModifiedFlags[ti] == false)
				continue;

			FString BaseName = TargetMeshes[ti]->GetObjectName().GetBaseName();
			FTransform BaseTransform = TargetMeshes[ti]->GetTransform();

			TUniquePtr<FDynamicMesh3> ResultMesh = TargetPreviews[ti]->ExtractPreviewMesh();
			TArray<FDynamicMesh3> PartMeshes;
			FDynamicMeshEditor::SplitMesh(ResultMesh.Get(), PartMeshes, 
				[&](int tid) { return ResultMesh->GetTriangleGroup(tid); });		// set gid == meshid in preview

			for ( int pi = 0; pi < PartMeshes.Num(); ++pi ){
				FDynamicMesh3& PartMesh = PartMeshes[pi];
				PartMesh.DiscardTriangleGroups();
				PartMesh.EnableTriangleGroups(0);

				FTransform PartTransform = BaseTransform;
				if (Settings->PivotMode != ECTSplitMeshesNewPivots::FromSource) {
					FAxisAlignedBox3d Bounds = PartMesh.GetBounds();
					FVector3d Pivot = Bounds.Center();
					if (Settings->PivotMode == ECTSplitMeshesNewPivots::Base)
						Pivot.Z = Bounds.Min.Z;
					FVector3d LocalTranslation = -Pivot;
					MeshTransforms::Translate(PartMesh, LocalTranslation);
					FVector3d WorldTranslation = PartTransform.TransformVector(-LocalTranslation);
					PartTransform.AddToTranslation(WorldTranslation);
				}

				FString PartName = FString::Printf(TEXT("%s_part"), *BaseName);
				UDynamicMeshSO* NewSO = UGSSceneSubsystem::Get()->CreateNewMeshSceneObject([&](UDynamicMeshSO& NewSO) {
					NewSO.Initialize(TargetWorld, MoveTemp(PartMesh));
					NewSO.EditName([&](FGSObjectName& Name) {
						Name.SetBaseName(PartName);
					});
					NewSO.SetTransform(PartTransform);
				});
				NewSceneObjects.Add(NewSO);
			}

			if ( Settings->bDeleteExisting )
				UGSSceneSubsystem::Get()->DeleteSceneObject(TargetMeshes[ti]);
		}

		if (NewSceneObjects.Num() > 0)
			UGSSceneSubsystem::Get()->SetSelected(NewSceneObjects);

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

void UCTSplitMeshesTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	//ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
	//	TEXT("SuperQ"), LOCTEXT("SuperQ", "SuperQ"),
	//	LOCTEXT("SuperQTooltip", "SuperQ Command for this Tool"),
	//	EModifierKey::None, EKeys::Q, [this]() {});
}

void UCTSplitMeshesTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}


FInputRayHit UCTSplitMeshesTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	return FInputRayHit();
}
void UCTSplitMeshesTool::OnClicked(const FInputDeviceRay& ClickPos)
{
}


FInputRayHit UCTSplitMeshesTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTSplitMeshesTool::OnClickPress(const FInputDeviceRay& PressPos)
{
}

void UCTSplitMeshesTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
}

void UCTSplitMeshesTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
}

void UCTSplitMeshesTool::OnTerminateDragSequence()
{
}


FInputRayHit UCTSplitMeshesTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTSplitMeshesTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
}

bool UCTSplitMeshesTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	return false;
}

void UCTSplitMeshesTool::OnEndHover()
{
}



void UCTSplitMeshesTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::UCTSplitMeshesTool_ShiftModifier) {
		bShiftToggle = bIsOn;
	}
	else if (ModifierID == local::UCTSplitMeshesTool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}


void UCTSplitMeshesTool::SetTargetMeshes(const TArray<UDynamicMeshSO*>& Meshes)
{
	for (auto m : Meshes)
		TargetMeshes.Add(m);
}


void UCTSplitMeshesTool::InitializePreviews()
{
	for (UDynamicMeshSO* SO : TargetMeshes) {
		
		UPreviewMesh* Preview = NewObject<UPreviewMesh>(this);
		Preview->CreateInWorld(this->TargetWorld, SO->GetTransform());
		GS::ConfigurePreviewMeshForToolSystem(Preview, true, true, true);
		Preview->UpdatePreview(SO->GetMeshCopy());
		TargetPreviews.Add(Preview);

		UMeshWireframeComponent* BoundaryEdges = GS::CreateWireframeComponentForPreview(Preview);
		TargetBoundaries.Add(BoundaryEdges);

		ModifiedFlags.Add(false);

		SO->SetVisible(false);
	}
}


void UCTSplitMeshesTool::UpdatePreview(UDynamicMeshSO* MeshSO, UPreviewMesh* PreviewMesh, UMeshWireframeComponent* PreviewWires, bool& bModifiedOut)
{
	// todo: could track change here by saving all boundary edges...

	FDynamicMesh3 EditMesh;
	FDynamicMeshEditor Appender(&EditMesh);

	bModifiedOut = false;

	MeshSO->ProcessMesh([&](const FDynamicMesh3& SourceMesh) {

		EditMesh.EnableMatchingAttributes(SourceMesh);

		FMeshConnectedComponents Components(&SourceMesh);

		if (Settings->SplitMode == ECTSplitMeshesMode::ByComponent) {
			Components.FindConnectedTriangles();
		} else if ( Settings->SplitMode == ECTSplitMeshesMode::ByGroup) {
			Components.FindConnectedTriangles([&](int Triangle0, int Triangle1) {
				return SourceMesh.GetTriangleGroup(Triangle0) == SourceMesh.GetTriangleGroup(Triangle1);
			});
		}

		if (Components.Num() == 1) {
			EditMesh = SourceMesh;
			return;
		}

		FMeshIndexMappings Mappings;
		FDynamicMeshEditResult EditResult;
		int AppendIdx = 0;
		for (auto& Component : Components) {
			Mappings.Reset();
			EditResult.Reset();
			Appender.AppendTriangles(&SourceMesh, Component.Indices, Mappings, EditResult, false);
			for ( int tid : EditResult.NewTriangles ) 
				EditMesh.SetTriangleGroup(tid, AppendIdx);
			AppendIdx++;
		}
		bModifiedOut = true;
	});

	GS::RegisterEndOfFrameSceneAction([PreviewMesh, PreviewWires, LocalMesh = MoveTemp(EditMesh)]() mutable {
		PreviewMesh->UpdatePreview(MoveTemp(LocalMesh));
		PreviewWires->UpdateWireframe();
	});
}

void UCTSplitMeshesTool::UpdateAllPreviews(bool bParallel)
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

