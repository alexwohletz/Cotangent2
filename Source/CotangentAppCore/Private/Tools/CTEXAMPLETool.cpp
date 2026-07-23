#include "Tools/CTEXAMPLETool.h"
#include "InteractiveToolManager.h"
#include "ToolDataVisualizer.h"
#include "Tools/GSToolUtils.h"


#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputBehaviors/GSClickOrDragBehavior.h"

#include "MeshScene/GSSceneSubsystem.h"

using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTEXAMPLETool"

bool UCTEXAMPLEToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return true;
}

UInteractiveTool* UCTEXAMPLEToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTEXAMPLETool* NewTool = NewObject<UCTEXAMPLETool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	return NewTool;
}


namespace local
{
	static const int UCTEXAMPLETool_ShiftModifier = 1;
	static const int UCTEXAMPLETool_CtrlModifier = 2;
}



void UCTEXAMPLETool::Setup()
{
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::UCTEXAMPLETool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::UCTEXAMPLETool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	//DragBehavior->SetDragWheelBehavior();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::UCTEXAMPLETool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::UCTEXAMPLETool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTEXAMPLEToolSettings>(this);
	AddToolPropertySource(Settings);
	Settings->WatchProperty(Settings->bToggle, [this](bool) { });
	Settings->WatchProperty(Settings->Parameter, [this](float) {});
	Settings->RestoreProperties(this);
}


void UCTEXAMPLETool::OnTick(float DeltaTime)
{
}

void UCTEXAMPLETool::Render(IToolsContextRenderAPI* RenderAPI)
{
}

void UCTEXAMPLETool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
}

void UCTEXAMPLETool::Shutdown(EToolShutdownType ShutdownType)
{
	Settings->SaveProperties(this);

	UInteractiveTool::Shutdown(ShutdownType);
}

void UCTEXAMPLETool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
		TEXT("SuperQ"), LOCTEXT("SuperQ", "SuperQ"),
		LOCTEXT("SuperQTooltip", "SuperQ Command for this Tool"),
		EModifierKey::None, EKeys::Q, [this]() { });
}

void UCTEXAMPLETool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}



FInputRayHit UCTEXAMPLETool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	return FInputRayHit();
}
void UCTEXAMPLETool::OnClicked(const FInputDeviceRay& ClickPos)
{
}


FInputRayHit UCTEXAMPLETool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTEXAMPLETool::OnClickPress(const FInputDeviceRay& PressPos)
{
}

void UCTEXAMPLETool::OnClickDrag(const FInputDeviceRay& DragPos)
{
}

void UCTEXAMPLETool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
}

void UCTEXAMPLETool::OnTerminateDragSequence()
{
}


FInputRayHit UCTEXAMPLETool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTEXAMPLETool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
}

bool UCTEXAMPLETool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	return false;
}

void UCTEXAMPLETool::OnEndHover()
{
}



void UCTEXAMPLETool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::UCTEXAMPLETool_ShiftModifier) {
		bShiftToggle = bIsOn;
	} else if (ModifierID == local::UCTEXAMPLETool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}


#undef LOCTEXT_NAMESPACE

