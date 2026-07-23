#include "Tools/CTCombineMeshesTool.h"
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

#include "DynamicMeshEditor.h"
#include "Changes/MeshReplacementChange.h"
#include "DynamicMesh/MeshTransforms.h"

using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTCombineMeshesTool"

bool UCTCombineMeshesToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return (GS::GetCurrentMeshTargetState() == ECurrentMeshSOTargetState::MultipleMeshes);
}

UInteractiveTool* UCTCombineMeshesToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	TArray<UDynamicMeshSO*> TargetMeshes = GS::GetTargetMeshSOs();
	UCTCombineMeshesTool* NewTool = NewObject<UCTCombineMeshesTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->SetTargetMeshes(TargetMeshes);
	return NewTool;
}


namespace local
{
	static const int UCTCombineMeshesTool_ShiftModifier = 1;
	static const int UCTCombineMeshesTool_CtrlModifier = 2;
}



void UCTCombineMeshesTool::Setup()
{
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::UCTCombineMeshesTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::UCTCombineMeshesTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	//DragBehavior->SetDragWheelBehavior();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::UCTCombineMeshesTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::UCTCombineMeshesTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTCombineMeshesToolSettings>(this);
	AddToolPropertySource(Settings);
	Settings->RestoreProperties(this);

	if (TargetMeshes.Num() <= 1) {
		GetToolManager()->PostActiveToolShutdownRequest(this, EToolShutdownType::Cancel, true, LOCTEXT("NoTargets", "No Target Meshes"));
		return;
	}
}


void UCTCombineMeshesTool::OnTick(float DeltaTime)
{
}

void UCTCombineMeshesTool::Render(IToolsContextRenderAPI* RenderAPI)
{
}

void UCTCombineMeshesTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
}

void UCTCombineMeshesTool::Shutdown(EToolShutdownType ShutdownType)
{
	Settings->SaveProperties(this);

	if (ShutdownType == EToolShutdownType::Accept)
	{
		if ( Settings->bDeleteExisting )
		{
			Accept_CombineToExisting(TargetMeshes.Num()-1);
		}
		else
		{
			Accept_CreateNew();
		}
	}

	TargetMeshes.Reset();

	UInteractiveTool::Shutdown(ShutdownType);
}


void UCTCombineMeshesTool::Accept_CombineToExisting(int Index)
{
	GS::BeginChanges(LOCTEXT("Combine", "Combine Meshes"));

	// clear current scene selection
	UGSSceneSubsystem::Get()->ClearSelection();

	UDynamicMeshSO* CombineTo = TargetMeshes[Index];

	FDynamicMesh3 AccumMesh = CombineTo->GetMeshCopy();
	TSharedPtr<FDynamicMesh3> Before = MakeShared<FDynamicMesh3>(AccumMesh);
	FDynamicMeshEditor Appender(&AccumMesh);
	FTransformSRT3d TargetTransform = CombineTo->GetTransform();

	FMeshIndexMappings TempMappings;
	for (int i = 0; i < TargetMeshes.Num(); ++i) 
	{
		if (i == Index)
			continue;

		TempMappings.Reset();
		TargetMeshes[i]->ProcessMesh([&](const FDynamicMesh3& Mesh) {
			FTransformSRT3d AppendedTransform = TargetMeshes[i]->GetTransform();

			Appender.AppendMesh(&Mesh, TempMappings,
				[&](int, const FVector3d& Pos) {
					FVector3d WorldPos = AppendedTransform.TransformPosition(Pos);
					return TargetTransform.InverseTransformPosition(WorldPos);
				},
				[&](int, const FVector3d& Normal) {
					FVector3d WorldNormal = AppendedTransform.TransformNormal(Normal);
					return TargetTransform.TransformNormal(WorldNormal);
				});
			});

		UGSSceneSubsystem::Get()->DeleteSceneObject(TargetMeshes[i]);
	}

	TSharedPtr<FDynamicMesh3> After = MakeShared<FDynamicMesh3>(AccumMesh);

	CombineTo->EditMesh([&](FDynamicMesh3& EditMesh) {
		EditMesh = MoveTemp(AccumMesh);
	});

	// emit change on DMC for now. Should make DynamicMeshSO-level mesh changes...
	UDynamicMeshComponent* TargetObj = CombineTo->GetMeshComponent();
	TUniquePtr<FMeshReplacementChange> Change = MakeUnique<FMeshReplacementChange>(Before, After);
	GS::AddChange(TargetObj, MoveTemp(Change), LOCTEXT("Combine", "Combine Meshes"), true);

	UGSSceneSubsystem::Get()->SetSelected(CombineTo);

	GS::EndChanges();
}


void UCTCombineMeshesTool::Accept_CreateNew()
{
	GS::BeginChanges(LOCTEXT("Combine", "Combine Meshes"));

	// clear current scene selection
	UGSSceneSubsystem::Get()->ClearSelection();

	FDynamicMesh3 WorldAccumMesh;
	FDynamicMeshEditor Appender(&WorldAccumMesh);

	FMeshIndexMappings TempMappings;
	for (int i = 0; i < TargetMeshes.Num(); ++i) 
	{
		TempMappings.Reset();
		TargetMeshes[i]->ProcessMesh([&](const FDynamicMesh3& Mesh) {
			FTransformSRT3d AppendedTransform = TargetMeshes[i]->GetTransform();

			if (i == 0)
				WorldAccumMesh.EnableMatchingAttributes(Mesh);

			Appender.AppendMesh(&Mesh, TempMappings,
				[&](int, const FVector3d& Pos) {
					return AppendedTransform.TransformPosition(Pos);
				},
				[&](int, const FVector3d& Normal) {
					return AppendedTransform.TransformNormal(Normal);
				});
		});
	}

	FAxisAlignedBox3d WorldBounds = WorldAccumMesh.GetBounds(true);
	MeshTransforms::Translate(WorldAccumMesh, -WorldBounds.Center());

	UDynamicMeshSO* NewSO = UGSSceneSubsystem::Get()->CreateNewMeshSceneObject([&](UDynamicMeshSO& NewSO) {
		NewSO.Initialize(TargetWorld, MoveTemp(WorldAccumMesh));
		NewSO.EditName([&](FGSObjectName& Name) {
			Name.SetBaseName(TEXT("Combined"));
		});
		NewSO.SetTransform(FTransform(WorldBounds.Center()));
	});

	UGSSceneSubsystem::Get()->SetSelected(NewSO);

	GS::EndChanges();
}


void UCTCombineMeshesTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	//ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
	//	TEXT("SuperQ"), LOCTEXT("SuperQ", "SuperQ"),
	//	LOCTEXT("SuperQTooltip", "SuperQ Command for this Tool"),
	//	EModifierKey::None, EKeys::Q, [this]() {});
}

void UCTCombineMeshesTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}


FInputRayHit UCTCombineMeshesTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	return FInputRayHit();
}
void UCTCombineMeshesTool::OnClicked(const FInputDeviceRay& ClickPos)
{
}


FInputRayHit UCTCombineMeshesTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTCombineMeshesTool::OnClickPress(const FInputDeviceRay& PressPos)
{
}

void UCTCombineMeshesTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
}

void UCTCombineMeshesTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
}

void UCTCombineMeshesTool::OnTerminateDragSequence()
{
}


FInputRayHit UCTCombineMeshesTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTCombineMeshesTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
}

bool UCTCombineMeshesTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	return false;
}

void UCTCombineMeshesTool::OnEndHover()
{
}



void UCTCombineMeshesTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::UCTCombineMeshesTool_ShiftModifier) {
		bShiftToggle = bIsOn;
	}
	else if (ModifierID == local::UCTCombineMeshesTool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}


void UCTCombineMeshesTool::SetTargetMeshes(const TArray<UDynamicMeshSO*>& Meshes)
{
	for (auto m : Meshes)
		TargetMeshes.Add(m);
}


#undef LOCTEXT_NAMESPACE

