#include "Tools/CTDuplicateMeshesTool.h"
#include "InteractiveToolManager.h"
#include "ToolDataVisualizer.h"
#include "PreviewMesh.h"
#include "Drawing/MeshWireframeComponent.h"
#include "Tools/CTToolUtils.h"
#include "GSToolsSystem.h"

#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputBehaviors/GSClickOrDragBehavior.h"

#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"

#include "DynamicMeshEditor.h"
#include "Changes/MeshReplacementChange.h"
#include "DynamicMesh/MeshTransforms.h"

using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTDuplicateMeshesTool"

bool UCTDuplicateMeshesToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return (GS::GetCurrentMeshTargetState() != ECurrentMeshSOTargetState::NoMeshes);
}

UInteractiveTool* UCTDuplicateMeshesToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	TArray<UDynamicMeshSO*> TargetMeshes = GS::GetTargetMeshSOs();
	UCTDuplicateMeshesTool* NewTool = NewObject<UCTDuplicateMeshesTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->SetTargetMeshes(TargetMeshes);
	return NewTool;
}


namespace local
{
	static const int UCTDuplicateMeshesTool_ShiftModifier = 1;
	static const int UCTDuplicateMeshesTool_CtrlModifier = 2;
}



void UCTDuplicateMeshesTool::Setup()
{
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::UCTDuplicateMeshesTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::UCTDuplicateMeshesTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	//DragBehavior->SetDragWheelBehavior();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::UCTDuplicateMeshesTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::UCTDuplicateMeshesTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTDuplicateMeshesToolSettings>(this);
	AddToolPropertySource(Settings);
	Settings->RestoreProperties(this);

	if (TargetMeshes.Num() <= 0) {
		GetToolManager()->PostActiveToolShutdownRequest(this, EToolShutdownType::Cancel, true, LOCTEXT("NoTargets", "No Target Meshes"));
		return;
	}
}


void UCTDuplicateMeshesTool::OnTick(float DeltaTime)
{
	// immediately auto-accept (cannot do in Setup() for reasons)
	GetToolManager()->PostActiveToolShutdownRequest(this, EToolShutdownType::Accept);
}

void UCTDuplicateMeshesTool::Render(IToolsContextRenderAPI* RenderAPI)
{
}

void UCTDuplicateMeshesTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
}

void UCTDuplicateMeshesTool::Shutdown(EToolShutdownType ShutdownType)
{
	Settings->SaveProperties(this);

	if (ShutdownType == EToolShutdownType::Accept)
	{
		GS::BeginChanges(LOCTEXT("Duplicate", "Duplicate Meshes"));

		// clear current scene selection
		UGSSceneSubsystem::Get()->ClearSelection();

		TArray<UGSSceneObject*> NewSOs;
		for (int i = 0; i < TargetMeshes.Num(); ++i)
		{
			FDynamicMesh3 CopyMesh = TargetMeshes[i]->GetMeshCopy();
			FGSObjectName CopyName = TargetMeshes[i]->GetObjectName();
			FTransform CopyTransform = TargetMeshes[i]->GetTransform();
			UGSMaterialSet* SourceMaterialSet = TargetMeshes[i]->GetMaterialSet();

			UDynamicMeshSO* NewSO = UGSSceneSubsystem::Get()->CreateNewMeshSceneObject([&](UDynamicMeshSO& NewSO) {
				NewSO.Initialize(TargetWorld, MoveTemp(CopyMesh));
				NewSO.EditName([&](FGSObjectName& Name) {
					Name.SetBaseName(CopyName.GetBaseName());
				});
				NewSO.SetTransform(CopyTransform);
			});

			// Give the duplicate its own deep copy of the source MaterialSet, so edits to either
			// mesh's materials (including BaseColor textures) stay independent. This must happen
			// after CreateNewMeshSceneObject returns: that routine resets all materials to the
			// standard material once the init callback finishes, which would clobber a set applied
			// inside the callback (matching how GSAppImportMeshTool assigns its material set).
			if (NewSO != nullptr && SourceMaterialSet != nullptr)
			{
				NewSO->SetMaterialSet(SourceMaterialSet->Duplicate(NewSO));
			}
			NewSOs.Add(NewSO);
		}

		UGSSceneSubsystem::Get()->SetSelected(NewSOs);

		GS::EndChanges();
	}

	TargetMeshes.Reset();
	UInteractiveTool::Shutdown(ShutdownType);
}



void UCTDuplicateMeshesTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	//ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
	//	TEXT("SuperQ"), LOCTEXT("SuperQ", "SuperQ"),
	//	LOCTEXT("SuperQTooltip", "SuperQ Command for this Tool"),
	//	EModifierKey::None, EKeys::Q, [this]() {});
}



FInputRayHit UCTDuplicateMeshesTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	return FInputRayHit();
}
void UCTDuplicateMeshesTool::OnClicked(const FInputDeviceRay& ClickPos)
{
}


FInputRayHit UCTDuplicateMeshesTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTDuplicateMeshesTool::OnClickPress(const FInputDeviceRay& PressPos)
{
}

void UCTDuplicateMeshesTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
}

void UCTDuplicateMeshesTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
}

void UCTDuplicateMeshesTool::OnTerminateDragSequence()
{
}


FInputRayHit UCTDuplicateMeshesTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTDuplicateMeshesTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
}

bool UCTDuplicateMeshesTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	return false;
}

void UCTDuplicateMeshesTool::OnEndHover()
{
}



void UCTDuplicateMeshesTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::UCTDuplicateMeshesTool_ShiftModifier) {
		bShiftToggle = bIsOn;
	}
	else if (ModifierID == local::UCTDuplicateMeshesTool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}


void UCTDuplicateMeshesTool::SetTargetMeshes(const TArray<UDynamicMeshSO*>& Meshes)
{
	for (auto m : Meshes)
		TargetMeshes.Add(m);
}


#undef LOCTEXT_NAMESPACE

