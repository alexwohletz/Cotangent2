#include "Tools/CTCompareMeshesTool.h"
#include "InteractiveToolManager.h"
#include "ToolDataVisualizer.h"
#include "ToolSetupUtil.h"
#include "PreviewMesh.h"
#include "Drawing/MeshWireframeComponent.h"
#include "Tools/CTToolUtils.h"
#include "GSToolsSystem.h"

#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputBehaviors/GSClickOrDragBehavior.h"

#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/DynamicMeshSO.h"

#include "DynamicMeshEditor.h"
#include "Changes/MeshReplacementChange.h"
#include "DynamicMesh/MeshTransforms.h"

#include "Operations/MeshBoolean.h"


using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTCompareMeshesTool"

bool UCTCompareMeshesToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	int NumMeshes = 0;
	if (GS::GetCurrentMeshTargetState(&NumMeshes) == ECurrentMeshSOTargetState::MultipleMeshes)
		return (NumMeshes == 2);
	return false;
}

UInteractiveTool* UCTCompareMeshesToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	TArray<UDynamicMeshSO*> TargetMeshes = GS::GetTargetMeshSOs();
	UCTCompareMeshesTool* NewTool = NewObject<UCTCompareMeshesTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->SetTargetMeshes(TargetMeshes);
	return NewTool;
}


namespace local
{
	static const int UCTCompareMeshesTool_ShiftModifier = 1;
	static const int UCTCompareMeshesTool_CtrlModifier = 2;
}



void UCTCompareMeshesTool::Setup()
{
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::UCTCompareMeshesTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::UCTCompareMeshesTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	//DragBehavior->SetDragWheelBehavior();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::UCTCompareMeshesTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::UCTCompareMeshesTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTCompareMeshesToolSettings>(this);
	AddToolPropertySource(Settings);
	Settings->RestoreProperties(this);

	if (TargetMeshes.Num() != 2) {
		GetToolManager()->PostActiveToolShutdownRequest(this, EToolShutdownType::Cancel, true, LOCTEXT("IncorrentTargetCount", "Compare Tool only works with 2 Meshes"));
		return;
	}
	CompareTarget = TargetMeshes[0];
	CompareReference = TargetMeshes[1];

	//TransparentObjMaterial = ToolSetupUtil::GetSimpleCustomMaterial(GetToolManager(), FLinearColor(0.8f, 0.8f, 0.8f, 0.2f), 0.25f);
	TransparentObjMaterial = ToolSetupUtil::GetTransparentSculptMaterial(GetToolManager(),
		FLinearColor(0.0606, 0.309, 0.842), 0.25, true);

	TargetTransform = CompareTarget->GetTransform();

	TargetCopy = NewObject<UPreviewMesh>();
	TargetCopy->CreateInWorld(TargetWorld, TargetTransform);
	GS::ConfigurePreviewMeshForToolSystem(TargetCopy, true, true);
	TargetCopy->ReplaceMesh(CompareTarget->GetMeshCopy());
	
	ReferenceCopy = NewObject<UPreviewMesh>();
	ReferenceCopy->CreateInWorld(TargetWorld, TargetTransform);
	GS::ConfigurePreviewMeshForToolSystem(ReferenceCopy, true, true);
	ReferenceCopy->ReplaceMesh(CompareReference->GetMeshCopy());

	TargetCopy->SetVisible(false);
	ReferenceCopy->SetVisible(false);

	// hide original meshes
	CompareTarget->SetVisible(false);
	CompareReference->SetVisible(false);

	TargetPreview = NewObject<UPreviewMesh>();
	TargetPreview->CreateInWorld(TargetWorld, TargetTransform);
	GS::ConfigurePreviewMeshForToolSystem(TargetPreview, false, true);
	TargetPreview->SetMaterial(
		ToolSetupUtil::GetSimpleCustomMaterial(GetToolManager(), FLinearColor(0.1f, 0.9f, 0.1f, 1.0f))
	);

	ReferencePreview = NewObject<UPreviewMesh>();
	ReferencePreview->CreateInWorld(TargetWorld, TargetTransform);
	GS::ConfigurePreviewMeshForToolSystem(ReferencePreview, false, true);
	ReferencePreview->SetMaterial(
		ToolSetupUtil::GetSimpleCustomMaterial(GetToolManager(), FLinearColor(0.9f, 0.1f, 0.1f, 1.0f))
	);

	Settings->WatchProperty(Settings->bShowRemoved, [this](bool) { UpdateDisplay(); Settings->Preset = ECTCompareMeshToolPreset::Custom; });
	Settings->WatchProperty(Settings->bShowAdded, [this](bool) { UpdateDisplay(); Settings->Preset = ECTCompareMeshToolPreset::Custom; });
	Settings->WatchProperty(Settings->ShowA, [this](ECTCompareMeshToolDisplayMode) { UpdateDisplay(); Settings->Preset = ECTCompareMeshToolPreset::Custom; });
	Settings->WatchProperty(Settings->ShowB, [this](ECTCompareMeshToolDisplayMode) { UpdateDisplay(); Settings->Preset = ECTCompareMeshToolPreset::Custom; });
	Settings->WatchProperty(Settings->Preset, [this](ECTCompareMeshToolPreset NewPreset) {
		if (NewPreset != ECTCompareMeshToolPreset::Custom) {
			SetPreset(NewPreset);
			Settings->SilentUpdateWatched();
		}
	});

	if (Settings->Preset != ECTCompareMeshToolPreset::Custom) {
		SetPreset(Settings->Preset);
		Settings->SilentUpdateWatched();
	}

	Compute_Differences_MeshBoolean(true, true);
	UpdateDisplay();
}


void UCTCompareMeshesTool::OnTick(float DeltaTime)
{
	if (TargetPreview == nullptr)
		return;

}

void UCTCompareMeshesTool::UpdateDisplay()
{
	TargetPreview->SetVisible(Settings->bShowRemoved);
	ReferencePreview->SetVisible(Settings->bShowAdded);

	switch (Settings->ShowA) {
		case ECTCompareMeshToolDisplayMode::Visible:
		case ECTCompareMeshToolDisplayMode::Hidden:
			TargetCopy->ClearOverrideRenderMaterial();
			TargetCopy->SetVisible(Settings->ShowA == ECTCompareMeshToolDisplayMode::Visible);
			break;
		case ECTCompareMeshToolDisplayMode::Transparent:
			TargetCopy->SetOverrideRenderMaterial(TransparentObjMaterial);
			TargetCopy->SetVisible(true);
			break;
	}

	switch (Settings->ShowB) {
		case ECTCompareMeshToolDisplayMode::Visible:
		case ECTCompareMeshToolDisplayMode::Hidden:
			ReferenceCopy->ClearOverrideRenderMaterial();
			ReferenceCopy->SetVisible(Settings->ShowB == ECTCompareMeshToolDisplayMode::Visible);
			break;
		case ECTCompareMeshToolDisplayMode::Transparent:
			ReferenceCopy->SetOverrideRenderMaterial(TransparentObjMaterial);
			ReferenceCopy->SetVisible(true);
			break;
	}
}

void UCTCompareMeshesTool::Render(IToolsContextRenderAPI* RenderAPI)
{
}

void UCTCompareMeshesTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
}

void UCTCompareMeshesTool::Shutdown(EToolShutdownType ShutdownType)
{
	UInteractiveTool::Shutdown(ShutdownType);

	Settings->SaveProperties(this);
	TargetMeshes.Reset();

	// show original meshes
	CompareTarget->SetVisible(true);
	CompareReference->SetVisible(true);

	if (TargetCopy) {
		TargetCopy->Disconnect();
		TargetCopy = nullptr;
	}
	if (ReferenceCopy) {
		ReferenceCopy->Disconnect();
		ReferenceCopy = nullptr;
	}
	if (TargetPreview) {
		TargetPreview->Disconnect();
		TargetPreview = nullptr;
	}
	if (ReferencePreview) {
		ReferencePreview->Disconnect();
		ReferencePreview = nullptr;
	}
}



void UCTCompareMeshesTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
		TEXT("CyclePreset"), LOCTEXT("CyclePreset", "CyclePreset"),
		LOCTEXT("CyclePresetTooltip", "Cycle through Presets"),
		EModifierKey::None, EKeys::Q, [this]() {
			int NextPreset = (((int)Settings->Preset + 1) % ((int)ECTCompareMeshToolPreset::LastPreset));
			if (NextPreset == 0)
				NextPreset = (int)ECTCompareMeshToolPreset::Original;
			Settings->Preset = (ECTCompareMeshToolPreset)NextPreset;
		});

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 200,
		TEXT("CycleShowLeft"), LOCTEXT("CycleShowLeft", "CycleShowLeft"),
		LOCTEXT("CycleShowLeftTooltip", "Hide the Reference and show the Target"),
		EModifierKey::None, EKeys::Left, [this]() {
			Settings->Preset = ECTCompareMeshToolPreset::Original;
		});
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 201,
		TEXT("CycleShowRight"), LOCTEXT("CycleShowRight", "CycleShowRight"),
		LOCTEXT("CycleShowRightTooltip", "Hide the Target and show the Reference"),
		EModifierKey::None, EKeys::Right, [this]() {
			Settings->Preset = ECTCompareMeshToolPreset::Reference;
		});
}


void UCTCompareMeshesTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}


void UCTCompareMeshesTool::SetPreset(ECTCompareMeshToolPreset Preset)
{
	switch (Preset) {
	case ECTCompareMeshToolPreset::Original:
		Settings->ShowA = ECTCompareMeshToolDisplayMode::Visible;
		Settings->ShowB = ECTCompareMeshToolDisplayMode::Hidden;
		Settings->bShowAdded = Settings->bShowRemoved = false;
		break;
	case ECTCompareMeshToolPreset::Reference:
		Settings->ShowA = ECTCompareMeshToolDisplayMode::Hidden;
		Settings->ShowB = ECTCompareMeshToolDisplayMode::Visible;
		Settings->bShowAdded = Settings->bShowRemoved = false;
		break;
	case ECTCompareMeshToolPreset::Added:
		Settings->ShowA = ECTCompareMeshToolDisplayMode::Visible;
		Settings->ShowB = ECTCompareMeshToolDisplayMode::Hidden;
		Settings->bShowAdded = true;  Settings->bShowRemoved = false;
		break;
	case ECTCompareMeshToolPreset::Removed:
		Settings->ShowA = ECTCompareMeshToolDisplayMode::Hidden;
		Settings->ShowB = ECTCompareMeshToolDisplayMode::Visible;
		Settings->bShowAdded = false;  Settings->bShowRemoved = true;
		break;
	case ECTCompareMeshToolPreset::Deltas:
		Settings->ShowA = ECTCompareMeshToolDisplayMode::Transparent;
		Settings->ShowB = ECTCompareMeshToolDisplayMode::Hidden;
		Settings->bShowAdded = true;  Settings->bShowRemoved = true;
		break;
	}
	UpdateDisplay();
}


FInputRayHit UCTCompareMeshesTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	return FInputRayHit();
}
void UCTCompareMeshesTool::OnClicked(const FInputDeviceRay& ClickPos)
{
}


FInputRayHit UCTCompareMeshesTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTCompareMeshesTool::OnClickPress(const FInputDeviceRay& PressPos)
{
}

void UCTCompareMeshesTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
}

void UCTCompareMeshesTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
}

void UCTCompareMeshesTool::OnTerminateDragSequence()
{
}


FInputRayHit UCTCompareMeshesTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTCompareMeshesTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
}

bool UCTCompareMeshesTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	return false;
}

void UCTCompareMeshesTool::OnEndHover()
{
}



void UCTCompareMeshesTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::UCTCompareMeshesTool_ShiftModifier) {
		bShiftToggle = bIsOn;
	}
	else if (ModifierID == local::UCTCompareMeshesTool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}


void UCTCompareMeshesTool::SetTargetMeshes(const TArray<UDynamicMeshSO*>& Meshes)
{
	for (auto m : Meshes)
		TargetMeshes.Add(m);
}


void UCTCompareMeshesTool::Compute_Differences_MeshBoolean(bool bAMinusB, bool bBMinusA)
{
	FDynamicMesh3 AMinusB, BMinusA;

	CompareTarget->ProcessMesh([&](const FDynamicMesh3& MeshA) {
		CompareReference->ProcessMesh([&](const FDynamicMesh3& MeshB) {

			// TODO async
			if (bAMinusB) {
				FMeshBoolean Boolean(&MeshA, &MeshB, &AMinusB, FMeshBoolean::EBooleanOp::Difference);
				Boolean.Compute();
			}
			if (bBMinusA) {
				FMeshBoolean Boolean(&MeshB, &MeshA, &BMinusA, FMeshBoolean::EBooleanOp::Difference);
				Boolean.Compute();
			}
		});
	});

	TargetPreview->UpdatePreview(MoveTemp(AMinusB));
	ReferencePreview->UpdatePreview(MoveTemp(BMinusA));
}


#undef LOCTEXT_NAMESPACE

