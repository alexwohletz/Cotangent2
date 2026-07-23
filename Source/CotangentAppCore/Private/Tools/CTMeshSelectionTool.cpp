#include "Tools/CTMeshSelectionTool.h"

#include "InteractiveToolManager.h"
#include "InteractiveGizmoManager.h"
#include "BaseGizmos/BrushStampIndicator.h"
#include "PreviewMesh.h"
#include "ToolDataVisualizer.h"
#include "Tools/GSToolUtils.h"
#include "Tools/CTToolUtils.h"
#include "Selections/GeometrySelectionUtil.h"


#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputBehaviors/GSClickOrDragBehavior.h"
#include "Mechanics/RightClickDragClutchMechanic.h"

#include "DynamicMesh/MeshNormals.h"
#include "Tools/BrushToolUtils.h"
#include "Tools/MeshSelectionEdits.h"
#include "Selections/MeshVertexSelection.h"
#include "Selections/MeshFaceSelection.h"

#include "Polygon2.h"
#include "Parameterization/MeshDijkstra.h"


using namespace UE::Geometry;
using namespace GS;

static const int UCTMeshSelectionTool_ShiftModifier = 1;
static const int UCTMeshSelectionTool_CtrlModifier = 2;
static const float UCTMeshSelectionTool_DefaultBrushSize = 0.3f;

#define LOCTEXT_NAMESPACE "UCTMeshSelectionTool"


namespace {  // local
	const FString CTMeshSelectionIndicatorGizmoType = TEXT("CTMeshSelectionIndicatorGizmoType");
}


bool UCTMeshSelectionToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return (GS::GetSingleTargetMeshSO() != nullptr);
}
UInteractiveTool* UCTMeshSelectionToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UDynamicMeshSO* MeshSO = GS::GetSingleTargetMeshSO();
	UCTMeshSelectionTool* NewTool = NewObject<UCTMeshSelectionTool>(SceneState.ToolManager);
	NewTool->TargetMesh = MeshSO;
	return NewTool;
}
void UCTMeshSelectionToolBuilder::PostBuildTool(UInteractiveTool* Tool, const FToolBuilderState& SceneState) const
{
	// return;
}



void UCTMeshSelectionTool::Setup()
{
	SetToolDisplayName(LOCTEXT("ToolName","Mesh Selection"));

	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(UCTMeshSelectionTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(UCTMeshSelectionTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	//DragBehavior->SetDragWheelBehavior();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(UCTMeshSelectionTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(UCTMeshSelectionTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	// brush indicator
	GetToolManager()->GetPairedGizmoManager()->RegisterGizmoType(CTMeshSelectionIndicatorGizmoType, NewObject<UBrushStampIndicatorBuilder>());
	BrushIndicator = GetToolManager()->GetPairedGizmoManager()->CreateGizmo<UBrushStampIndicator>(CTMeshSelectionIndicatorGizmoType, FString(), this);
	BrushIndicator->LineThickness = 1.0;
	BrushIndicator->LineColor = FLinearColor(0.9f, 0.4f, 0.4f);
	BrushIndicatorMesh = GS::MakeIndicatorSphereMesh(this, TargetMesh->GetWorld());
	BrushIndicator->AttachedComponent = BrushIndicatorMesh->GetRootComponent();

	Settings = NewObject<UCTMeshSelectionToolProperties>(this);
	AddToolPropertySource(Settings);
	Settings->RestoreProperties(this);
	Settings->WatchProperty(Settings->BrushType, [this](ECTMeshSelectionBrushMode) { OnBrushTypeChanged(); });

	// configure brush size range
	FAxisAlignedBox3d Bounds;
	TargetMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		Bounds = Mesh.GetBounds(true);
		});
	double MaxDimension = Bounds.MaxDim();
	FInterval1d BrushRelativeSizeRange = FInterval1d(MaxDimension * 0.01, MaxDimension * 0.6);
	Settings->BrushSize.InitializeWorldSizeRange(
		TInterval<float>((float)BrushRelativeSizeRange.Min, (float)BrushRelativeSizeRange.Max));
	//Settings->BrushSize.AdaptiveSize = UCTMeshSelectionTool_DefaultBrushSize;

	OnBrushTypeChanged();


	// brush-size clutch mechanic
	ResizeClutchMechanic = NewObject<URightClickDragClutchMechanic>(this);
	ResizeClutchMechanic->Setup(this, URightClickDragClutchMechanic::EClutchModifier::Shift);
	ResizeClutchMechanic->OnClutchDelta = [this](float delta) {
		Settings->BrushSize.AdaptiveSize += delta * 0.001f;
		Settings->BrushSize.AdaptiveSize = FMath::Clamp(Settings->BrushSize.AdaptiveSize, 0.0f, 2.0f);
	};

	// geodesic-expand clutch mechanic
	ExpandClutchMechanic = NewObject<URightClickDragClutchMechanic>(this);
	ExpandClutchMechanic->Setup(this, URightClickDragClutchMechanic::EClutchModifier::Ctrl);
	ExpandClutchMechanic->EnableClutchFilterFunc = [this]() { return TargetMesh->HasCurrentElementSelection(); };
	ExpandClutchMechanic->OnClutchDelta = [this](float delta) {
		CurGrowShrinkParam += delta * 0.001f;
		UpdateGeodesicGrowShrink();
	};
	ExpandClutchMechanic->OnChangeClutchState = [this](bool bIsEnd) {
		if (bIsEnd) {
			EndGeodesicGrowShrink(); ResetGeodesicCache();
		} else {
			InitializeGeodesicCache(); BeginGeodesicGrowShrink();
		}
	};




	// Set up lasso mechanic
	PolyLassoMechanic = NewObject<UPolyLassoMarqueeMechanic>(this);
	PolyLassoMechanic->Setup(this);
	PolyLassoMechanic->SpacingTolerance = 10.0f;
	PolyLassoMechanic->LineThickness = 3.0f;
	PolyLassoMechanic->OnDrawPolyLassoFinished.AddUObject(this, &UCTMeshSelectionTool::OnPolyLassoFinished);

	// compute per-vertex normals for use in unwrap brush
	// todo make function for this, fold in  FMeshNormals::SmoothVertexNormals. do it async.
	TargetMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		FMeshNormals Normals(&Mesh);
		Normals.ComputeVertexNormals();
		VertexNormals = Normals.GetNormals();
	});

	BrushROI = MakeShared<GS::FBrushROICache>();

}


void UCTMeshSelectionTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	auto IncreaseBrushSize = [this]() {
		Settings->BrushSize.AdaptiveSize = FMath::Clamp(Settings->BrushSize.AdaptiveSize + 0.1f, 0.0f, 2.0f);
	};
	auto DecreaseBrushSize = [this]() {
		Settings->BrushSize.AdaptiveSize = FMath::Clamp(Settings->BrushSize.AdaptiveSize - 0.1f, 0.0f, 2.0f);
	};
	auto IncreaseBrushSizeSmall = [this]() {
		Settings->BrushSize.AdaptiveSize = FMath::Clamp(Settings->BrushSize.AdaptiveSize + 0.025f, 0.0f, 2.0f);
	};
	auto DecreaseBrushSizeSmall = [this]() {
		Settings->BrushSize.AdaptiveSize = FMath::Clamp(Settings->BrushSize.AdaptiveSize - 0.025f, 0.0f, 2.0f);
	};

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 9999,
		TEXT("SuperQ"), LOCTEXT("SuperQ", "Cycle Selection Mode"),
		LOCTEXT("SuperQTooltip", "Cycle through Selection Modes"),
		EModifierKey::None, EKeys::Q, [this]() {
			Settings->BrushType = (ECTMeshSelectionBrushMode)(
				((int)Settings->BrushType + 1) % (int)ECTMeshSelectionBrushMode::LAST_SELECTION_MODE);
			OnBrushTypeChanged();
		});

	// this doesn't work because it prevents escape from cancelling the tool
	// need to use nested accept/cancel (and if that doesn't work on Complete tool, a hack...)
	//ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 90,
	//	TEXT("Clear"), LOCTEXT("Clear", "Clear"),
	//	LOCTEXT("ClearTooltip", "Clear Selection"),
	//	EModifierKey::None, EKeys::Escape, [this]() { ClearSelection(); });

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 110,
		TEXT("SelectAll"), LOCTEXT("SelectAll", "Select All"),
		LOCTEXT("SelectAllTooltip", "Select All"),
		EModifierKey::Control, EKeys::A, [this]() { SelectAll(); });

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
		TEXT("Invert"), LOCTEXT("Invert", "Invert"),
		LOCTEXT("InvertTooltip", "Invert Selection"),
		EModifierKey::None, EKeys::I, [this]() { InvertSelection(); });

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 111,
		TEXT("ExpandConnected"), LOCTEXT("ExpandConnected", "Expand (Connected)"),
		LOCTEXT("ExpandConnectedTooltip", "Expand Selection (Connected)"),
		EModifierKey::None, EKeys::E, [this]() { ExpandToConnected(); });

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 101,
		TEXT("InvertConnected"), LOCTEXT("InvertConnected", "Invert (Connected)"),
		LOCTEXT("InvertConnectedTooltip", "Invert Selection (Connected)"),
		EModifierKey::Shift, EKeys::I, [this]() { InvertConnected(); });

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 1100,
		TEXT("ExpandToGroups"), LOCTEXT("ExpandToGroups", "Expand To Groups"),
		LOCTEXT("ExpandToGroupsTooltip", "Expand selection to include all connected triangle groups"),
		EModifierKey::None, EKeys::G, [this]() { ExpandToGroups(); });

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 120,
		TEXT("Grow"), LOCTEXT("Grow", "Grow"),
		LOCTEXT("GrowTooltip", "Grow Selection to adjacent One-Rings"),
		EModifierKey::Shift, EKeys::Period, [this]() { GrowSelection(); });
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 121,
		TEXT("Shrink"), LOCTEXT("Shrink", "Shrink"),
		LOCTEXT("ShrinkTooltip", "Shrink Selection to adjacent One-Rings"),
		EModifierKey::Shift, EKeys::Comma, [this]() { ShrinkSelection(); });

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 130,
		TEXT("Optimize"), LOCTEXT("Optimize", "Optimize"),
		LOCTEXT("OptimizeTooltip", "Optimize Selection boundary to remove ear/fin triangles"),
		EModifierKey::None, EKeys::O, [this]() { OptimizeSelection(); });


	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 1000,
		TEXT("Edits|Delete"), LOCTEXT("Delete", "Delete"),
		LOCTEXT("DeleteTooltip", "Delete selected triangles"),
		EModifierKey::None, EKeys::Delete, [this]() { DeleteSelectedTriangles(); });
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 1001,
		TEXT("Edits|Delete2"), LOCTEXT("Delete", "Delete"),
		LOCTEXT("DeleteTooltip", "Delete selected triangles"),
		EModifierKey::None, EKeys::BackSpace, [this]() { DeleteSelectedTriangles(); });
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 1002,
		TEXT("Edits|Delete3"), LOCTEXT("Delete", "Delete"),
		LOCTEXT("DeleteTooltip", "Delete selected triangles"),
		EModifierKey::None, EKeys::X, [this]() { DeleteSelectedTriangles(); });

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 1101,
		TEXT("Edits|NewGroups"), LOCTEXT("NewGroups", "New Groups"),
		LOCTEXT("NewGroupsTooltip", "Assign New Groups to selected regions"),
		EModifierKey::Control, EKeys::G, [this]() { NewPolygroupsForSelection(); });
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 1102,
		TEXT("Edits|ClearGroups"), LOCTEXT("ClearGroups", "Clear Groups"),
		LOCTEXT("ClearGroupsTooltip", "Clear Groups on selected triangles"),
		EModifierKey::Control | EModifierKey::Shift, EKeys::G, [this]() { ClearPolygroupsForSelection(); });


	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 50,
		TEXT("Brush|TriSelectIncreaseSize"), LOCTEXT("TriSelectIncreaseSize", "Increase Size"), LOCTEXT("TriSelectIncreaseSizeTooltip", "Increase Brush Size"),
		EModifierKey::None, EKeys::D, IncreaseBrushSize);
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 51,
		TEXT("Brush|TriSelectIncreaseSize2"), LOCTEXT("TriSelectIncreaseSize", "Increase Size"), LOCTEXT("TriSelectIncreaseSizeTooltip", "Increase Brush Size"),
		EModifierKey::None, EKeys::RightBracket, IncreaseBrushSize);
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 52,
		TEXT("Brush|TriSelectIncreaseSizeSmall"), LOCTEXT("TriSelectIncreaseSize", "Increase Size"), LOCTEXT("TriSelectIncreaseSizeTooltip", "Increase Brush Size"),
		EModifierKey::Shift, EKeys::D, IncreaseBrushSizeSmall);
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 53,
		TEXT("Brush|TriSelectIncreaseSize2Small"), LOCTEXT("TriSelectIncreaseSize", "Increase Size"), LOCTEXT("TriSelectIncreaseSizeTooltip", "Increase Brush Size"),
		EModifierKey::Shift, EKeys::RightBracket, IncreaseBrushSizeSmall);

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 60,
		TEXT("Brush|TriSelectDecreaseSize"), LOCTEXT("TriSelectDecreaseSize", "Decrease Size"), LOCTEXT("TriSelectDecreaseSizeTooltip", "Decrease Brush Size"),
		EModifierKey::None, EKeys::S, DecreaseBrushSize);
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 61,
		TEXT("Brush|TriSelectDecreaseSize2"), LOCTEXT("TriSelectDecreaseSize", "Decrease Size"), LOCTEXT("TriSelectDecreaseSizeTooltip", "Decrease Brush Size"),
		EModifierKey::None, EKeys::LeftBracket, DecreaseBrushSize);
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 62,
		TEXT("Brush|TriSelectDecreaseSizeSmall"), LOCTEXT("TriSelectDecreaseSize", "Decrease Size"), LOCTEXT("TriSelectDecreaseSizeTooltip", "Decrease Brush Size"),
		EModifierKey::Shift, EKeys::S, DecreaseBrushSizeSmall);
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 63,
		TEXT("Brush|TriSelectDecreaseSize2Small"), LOCTEXT("TriSelectDecreaseSize", "Decrease Size"), LOCTEXT("TriSelectDecreaseSizeTooltip", "Decrease Brush Size"),
		EModifierKey::Shift, EKeys::LeftBracket, DecreaseBrushSizeSmall);

}

void UCTMeshSelectionTool::ResetToDefaults()
{
	static TSet<FString> IgnoreProperties = { TEXT("BrushSize") };
	GS::ResetToDefaults(Settings, &IgnoreProperties);
	
	Settings->BrushSize.AdaptiveSize = UCTMeshSelectionTool_DefaultBrushSize;
}


void UCTMeshSelectionTool::Shutdown(EToolShutdownType ShutdownType)
{
	UInteractiveTool::Shutdown(ShutdownType);

	Settings->SaveProperties(this);

	BrushIndicatorMesh->Disconnect();
	BrushIndicatorMesh = nullptr;

	GetToolManager()->GetPairedGizmoManager()->DestroyAllGizmosByOwner(this);
	BrushIndicator = nullptr;
	GetToolManager()->GetPairedGizmoManager()->DeregisterGizmoType(CTMeshSelectionIndicatorGizmoType);

}


void UCTMeshSelectionTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	FViewCameraState CamState = RenderAPI->GetCameraState();
	CameraFrameWorld = FFrame3d(CamState.Position, CamState.Orientation);
	// note: in camera frame, X is Forward, Z is Up, Y is Right
	FTransform InvTransform = TargetMesh->GetTransform().Inverse();
	CameraFrameLocal = CameraFrameWorld;
	CameraFrameLocal.Transform(InvTransform);

	FToolDataVisualizer Render;
	Render.BeginFrame(RenderAPI);

	// at zero brush radius the brush circle is hidden; draw a single point at the
	// cursor's surface location instead (selection only hits the single triangle there)
	if (IsZeroBrushRadius())
		Render.DrawPoint(IndicatorWorldFrame.Origin, FLinearColor(0.9f, 0.4f, 0.4f), 10.0f, false);

	Render.PushTransform(TargetMesh->GetTransform());
	//TargetMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {
	//	for (int vid : BrushROI->ROIVertexSet)
	//		Render.DrawPoint(Mesh.GetVertex(vid), FLinearColor::Blue, 20, true);
	//});
}

void UCTMeshSelectionTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
	if (PolyLassoMechanic)
	{
		bool bInErase = (bCtrlToggle == true);
		PolyLassoMechanic->LineColor = bInErase ? FLinearColor::Red : FLinearColor::Green;
		PolyLassoMechanic->DrawHUD(Canvas, RenderAPI);
	}
}


void UCTMeshSelectionTool::OnTick(float DeltaTime)
{
	// at zero brush radius, hide the brush circle / volumetric indicator (Render draws a
	// single surface point instead); otherwise restore visibility for the current brush type
	if (IsZeroBrushRadius())
	{
		BrushIndicator->bVisible = false;
		BrushIndicatorMesh->SetVisible(false);
	}
	else
	{
		const bool bVolumetricIndicator = (Settings->BrushType == ECTMeshSelectionBrushMode::Sphere);
		BrushIndicator->bVisible = !bVolumetricIndicator;
		BrushIndicatorMesh->SetVisible(bVolumetricIndicator);
	}

	// always using HoverStamp here because it's position should always be up-to-date for the current apply-stamp...
	//if (Settings->BrushType != ECTMeshSelectionBrushMode::Lasso) {
	//	BrushIndicator->bVisible = true;
	//	PolyLassoMechanic->SetIsEnabled(false);
		BrushIndicator->Update((float)GetBrushRadiusWorld(),
			IndicatorWorldFrame.ToFTransform(), 1.0f);
	//}
	//else {
	//	BrushIndicator->bVisible = false;
	//	PolyLassoMechanic->SetIsEnabled(true);
	//}

}


void UCTMeshSelectionTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == UCTMeshSelectionTool_ShiftModifier)
	{
		bShiftToggle = bIsOn;
		//UpdateActiveInteraction();
	}
	else if (ModifierID == UCTMeshSelectionTool_CtrlModifier)
	{
		bCtrlToggle = bIsOn;
		//UpdateActiveInteraction();
	}
}


float UCTMeshSelectionTool::GetBrushRadiusWorld() const
{
	if (Settings->BrushSize.SizeType == EBrushToolSizeType::Adaptive)
	{
		double t = FMath::Max(Settings->BrushSize.AdaptiveSize, 0);
		if (t <= 0.5)
		{
			t *= 2;			// map [0,0.5] to [0,1]
			t = t * t;		// nonlinear [0,1]
			t = FMath::Lerp(0, 0.25, t);	// map to [0,0.25]
		}
		else
		{
			t = (t - 0.5) * 2;	// map [0.5,1] to [0,1]
			t = FMath::Lerp(0.25, 1.0, t);	// map to [.25,1]
		}
		return 0.25 * Settings->BrushSize.WorldSizeRange.Interpolate(t);
	}
	return Settings->BrushSize.WorldRadius;
}

bool UCTMeshSelectionTool::IsZeroBrushRadius() const
{
	// matches the brushing special-case in OnClickDrag (AdaptiveSize > 0 -> brush region)
	return Settings->BrushSize.AdaptiveSize <= 0.f;
}




FInputRayHit UCTMeshSelectionTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	return FInputRayHit();
}
void UCTMeshSelectionTool::OnClicked(const FInputDeviceRay& ClickPos)
{
}

FInputRayHit UCTMeshSelectionTool::CalculateHit(FRay3d WorldRay)
{
	FGSHitResult HitResult;
	if (TargetMesh->IntersectRay(WorldRay, HitResult)) 
	{
		// when Front Facing filter is enabled, reject hits on back-facing triangles so the
		// brush cannot be positioned on (and thus select) the back side of the mesh
		if (Settings->bFrontFacing && WorldRay.Direction.Dot(HitResult.HitNormal) > 0)
			return FInputRayHit();

		return FInputRayHit(HitResult.HitDistance);
	}
	return FInputRayHit();
}

FInputRayHit UCTMeshSelectionTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	if (Settings->BrushType == ECTMeshSelectionBrushMode::Lasso)
		return FInputRayHit();

	return CalculateHit(PressPos.WorldRay);
}
void UCTMeshSelectionTool::OnClickPress(const FInputDeviceRay& PressPos)
{
	TargetMesh->BeginElementSelectionChange();

	if (bLastWasSingleClick 
		&& FVector2d::Distance(PressPos.ScreenPosition, LastClickStartPos.ScreenPosition) < 2.5f
		&& (FDateTime::Now()-LastClickStartTime).GetTotalMilliseconds() < 400 ) 
	{
		FGSHitResult HitResult;
		if (TargetMesh->IntersectRay(PressPos.WorldRay, HitResult))
		{
			// if the double-clicked triangle is connected to an open mesh boundary, select
			// the one-rings of all vertices on that boundary loop; otherwise flood-fill groups
			if (GS::TryExpandToBoundaryLoopRing(TargetMesh, HitResult.HitElementID, true) == false)
				GS::ExpandToGroups(TargetMesh, HitResult.HitElementID, true);
		}
		bLastWasSingleClick = false;
	} else {
		bLastWasSingleClick = true;
	}
	LastClickStartPos = PressPos;
	LastClickStartTime = FDateTime::Now();

	OnClickDrag(PressPos);
}

void UCTMeshSelectionTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
	if (FVector2d::Distance(DragPos.ScreenPosition, LastClickStartPos.ScreenPosition) > 2.5f)
		bLastWasSingleClick = false;

	FGSHitResult HitResult;
	if (TargetMesh->IntersectRay(DragPos.WorldRay, HitResult))
	{
		IndicatorWorldFrame = FFrame3d(HitResult.HitPoint, HitResult.HitNormal);

		// todo should process on tick...

		TSet<int> BrushedTris;	// todo use cache intead
		BrushedTris.Add(HitResult.HitElementID);

		// if size is 0, just hit individual tri
		if (Settings->BrushSize.AdaptiveSize > 0) 
		{
			if ( Settings->BrushType == ECTMeshSelectionBrushMode::Sphere )
				CalculateBrushRegion_Sphere(DragPos.WorldRay, HitResult.HitPoint, HitResult.HitElementID, BrushedTris);
			else
				CalculateBrushRegion_Unwrap(DragPos.WorldRay, HitResult.HitPoint, HitResult.HitElementID, BrushedTris);

		}

		TargetMesh->UpdateElementSelection(BrushedTris, bShiftToggle);
	}
}

void UCTMeshSelectionTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
	auto ChangeUniquePtr = TargetMesh->EndElementSelectionChange();
	if (ChangeUniquePtr.IsValid())
		GetToolManager()->GetContextTransactionsAPI()->AppendChange(TargetMesh, MoveTemp(ChangeUniquePtr), LOCTEXT("SelectionChange", "Edit Mesh Selection"));
}

void UCTMeshSelectionTool::OnTerminateDragSequence()
{
}


FInputRayHit UCTMeshSelectionTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	//if (Settings->BrushType == ECTMeshSelectionBrushMode::Lasso)
	//	return FInputRayHit();

	return CalculateHit(PressPos.WorldRay);
}
void UCTMeshSelectionTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
}
bool UCTMeshSelectionTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	FGSHitResult HitResult;
	if (TargetMesh->IntersectRay(DevicePos.WorldRay, HitResult)) {
		IndicatorWorldFrame = FFrame3d(HitResult.HitPoint, HitResult.HitNormal);
		return true;
	}
	return false;
}
void UCTMeshSelectionTool::OnEndHover()
{
}


void UCTMeshSelectionTool::OnBrushTypeChanged()
{
	BrushIndicator->bDrawIndicatorLines = true;
	BrushIndicator->bDrawSecondaryLines = false;
	BrushIndicator->bDrawRadiusCircle = true;
	const bool bVolumetricIndicator = (Settings->BrushType == ECTMeshSelectionBrushMode::Sphere);
	BrushIndicator->bVisible = !bVolumetricIndicator;
	BrushIndicatorMesh->SetVisible(bVolumetricIndicator);
}


void UCTMeshSelectionTool::CalculateBrushRegion_Sphere(FRay3d WorldRay, FVector3d WorldHitPoint, int HitTri, TSet<int>& BrushedTris)
{
	FVector3d LocalHitPoint = TargetMesh->GetTransform().InverseTransformPosition(WorldHitPoint);

	TargetMesh->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& Spatial) {
		GS::ComputeStampROIVertices_Sphere(Mesh, HitTri, LocalHitPoint, GetBrushRadiusWorld(),
			BrushROI->ROIVertices);
		BrushROI->UpdateVertexSet();
		GS::ComputeROITriangles(Mesh, BrushROI->ROIVertexSet, BrushedTris, BrushROI->ScratchSpace, !Settings->bBrushLoose);
		ApplyROIFilters(BrushedTris, false);
	});
}


void UCTMeshSelectionTool::CalculateBrushRegion_Unwrap(FRay3d WorldRay, FVector3d WorldHitPoint, int HitTri, TSet<int>& BrushedTris)
{
	FVector3d LocalHitPoint = TargetMesh->GetTransform().InverseTransformPosition(WorldHitPoint);

	TargetMesh->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& Spatial) {
		FFrame3d Frame = Mesh.GetTriFrame(HitTri);
		Frame.Origin = LocalHitPoint;
		GS::ComputeStampROIVertices_Unwrap(Mesh, VertexNormals,
			HitTri, Frame, GetBrushRadiusWorld(),
			BrushROI->ROIVertices, BrushROI->ROIVertexUVs, false);
		BrushROI->UpdateVertexSet();
		GS::ComputeROITriangles(Mesh, BrushROI->ROIVertexSet, BrushedTris, BrushROI->ScratchSpace, !Settings->bBrushLoose);
		ApplyROIFilters(BrushedTris, true, HitTri);
	});

}


void UCTMeshSelectionTool::ApplyROIFilters(TSet<int>& TriangleROI, bool bConnected, int SeedTriID)
{
	bool bOnlyFrontFacing = Settings->bFrontFacing;
	int FilterAngle = (bConnected) ? Settings->AngleThreshold : 0;

	bool bAnyFilter = (bOnlyFrontFacing || FilterAngle != 0);
	if (!bAnyFilter)
		return;

	double AngleDotThresh = FMathd::DegToRad * FMath::Clamp((double)FilterAngle, 0, 90);
	AngleDotThresh = FMathd::Cos(AngleDotThresh);
	FVector3d InitialTriNormal = FVector3d::UnitZ();

	auto FilterFunc = [&](const FDynamicMesh3& Mesh, int tid) {
		FVector3d C, N; double A;
		Mesh.GetTriInfo(tid, N, A, C);

		if (bOnlyFrontFacing && (C - CameraFrameLocal.Origin).Dot(N) > 0)
			return false;
		if (FilterAngle != 0 && InitialTriNormal.Dot(N) < AngleDotThresh )
			return false;
		return true;
	};

	TargetMesh->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& Spatial) 
	{
		if (Mesh.IsTriangle(SeedTriID))
			InitialTriNormal = Mesh.GetTriNormal(SeedTriID);

		if (bConnected)
			GS::FilterROITriangles_Connected(Mesh, TriangleROI, SeedTriID, BrushROI->ScratchSpace, FilterFunc);
		else
			GS::FilterROITriangles_All(Mesh, TriangleROI, BrushROI->ScratchSpace, FilterFunc);
	});
}

bool UCTMeshSelectionTool::HasSelection() const
{
	return TargetMesh->HasCurrentElementSelection();
}

void UCTMeshSelectionTool::ClearSelection() {
	GS::ClearSelection(TargetMesh);
}
void UCTMeshSelectionTool::SelectAll() {
	GS::SelectAll(TargetMesh);
}
void UCTMeshSelectionTool::InvertSelection() {
	GS::InvertSelection(TargetMesh);
}

void UCTMeshSelectionTool::ExpandToConnected() {
	GS::ExpandOrInvertConnected(TargetMesh, false);
}
void UCTMeshSelectionTool::InvertConnected() {
	GS::ExpandOrInvertConnected(TargetMesh, true);
}

void UCTMeshSelectionTool::ExpandToGroups() {
	GS::ExpandToGroups(TargetMesh);
}

void UCTMeshSelectionTool::GrowSelection() {
	GS::GrowShrinkSelection(TargetMesh, true);
}
void UCTMeshSelectionTool::ShrinkSelection() {
	GS::GrowShrinkSelection(TargetMesh, false);
}
void UCTMeshSelectionTool::OptimizeSelection() {
	GS::OptimizeSelection(TargetMesh);
}

void UCTMeshSelectionTool::SelectLargest(bool bByArea) {
	GS::SelectLargest(TargetMesh, bByArea);
}


void UCTMeshSelectionTool::DeleteSelectedTriangles() {
	GS::DeleteSelectedTriangles(TargetMesh);
}
void UCTMeshSelectionTool::DisconnectSelectedTriangles() {
	GS::DisconnectSelectedTriangles(TargetMesh);
}
void UCTMeshSelectionTool::SeparateSelectedTriangles() {
	GS::SeparateSelectedTriangles(TargetMesh);
}
void UCTMeshSelectionTool::NewPolygroupsForSelection() {
	GS::NewPolygroupsForSelection(TargetMesh, -1, true);
}
void UCTMeshSelectionTool::ClearPolygroupsForSelection() {
	GS::NewPolygroupsForSelection(TargetMesh, 0, true);
}



void UCTMeshSelectionTool::OnPolyLassoFinished(const FCameraPolyLasso& Lasso, bool bCanceled)
{
	// construct polyline
	TArray<FVector2D> Polyline = Lasso.Polyline;
	if (Polyline.Num() < 2) return;

	// todo this should become a utility function...

	// Try to clip polyline to be closed, or closed-enough for winding evaluation to work.
	// If that returns false, the polyline is "too open". In that case we will extend
	// outwards from the endpoints and then try to create a closed very large polygon
	int32 N = Polyline.Num();
	if (UPolyLassoMarqueeMechanic::ApproximateSelfClipPolyline(Polyline) == false)
	{
		FVector2d StartDirOut = UE::Geometry::Normalized(Polyline[0] - Polyline[1]);
		FLine2d StartLine(Polyline[0], StartDirOut);
		FVector2d EndDirOut = UE::Geometry::Normalized(Polyline[N-1] - Polyline[N-2]);
		FLine2d EndLine(Polyline[N-1], EndDirOut);

		// if we did not intersect, we are in ambiguous territory. Check if a segment along either end-direction
		// intersects the polyline. If it does, we have something like a spiral and will be OK. 
		// If not, make a closed polygon by interpolating outwards from each endpoint, and then in perp-directions.
		FPolygon2d Polygon(Polyline);
		float PerpSign = Polygon.IsClockwise() ? -1.0 : 1.0;

		Polyline.Insert(StartLine.PointAt(10000.0f), 0);
		Polyline.Insert(Polyline[0] + 1000 * PerpSign * UE::Geometry::PerpCW(StartDirOut), 0);

		Polyline.Add(EndLine.PointAt(10000.0f));
		Polyline.Add(Polyline.Last() + 1000 * PerpSign * UE::Geometry::PerpCW(EndDirOut));
		FVector2d StartPos = Polyline[0];
		Polyline.Add(StartPos);		// close polyline (cannot use Polyline[0] in case Add resizes!)
	}
	N = Polyline.Num();		// count may be changed

	int MinVertexCount = (Settings->bBrushLoose) ? 1 : 3;
	const double WindingThreshold = 0.3;

	TSet<int> SelectedFaces;
	FTransform WorldTransform = TargetMesh->GetTransform();
	TargetMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		TempLassoBuffer.SetNum(Mesh.MaxVertexID());
		ParallelFor(Mesh.MaxVertexID(), [&](int32 vid)
		{
			TempLassoBuffer[vid] = -1;
			if (Mesh.IsVertex(vid))
			{
				FVector3d WorldPos = WorldTransform.TransformPosition(Mesh.GetVertex(vid));
				FVector2d PlanePos = Lasso.GetProjectedPoint(WorldPos);

				// calc polygon winding number of point relative to polyline. Note the polyline is 
				// possibly open, so the result is not necessarily an integer, it may be
				// the winding field number. So we have to use a threshold
				double WindingSum = 0;
				FVector2d a = Polyline[0] - PlanePos, b = FVector2d::Zero();
				for (int32 i = 1; i < N; ++i)
				{
					b = Polyline[i] - PlanePos;
					WindingSum += (double)FMathd::Atan2(a.X*b.Y - a.Y*b.X, a.X*b.X + a.Y*b.Y);
					a = b;
				}
				WindingSum /= FMathd::TwoPi;
				TempLassoBuffer[vid] = (FMathd::Abs(WindingSum) > WindingThreshold) ? 1 : 0;
			}
		});

		// convert to vertex selection, and then select faces that pass vertex-enclosure threshold
		// (do we really need to convert to VertexSelection? it's expensive...can just count via TempLassoBuffer...)
		// ((same goes for MeshFaceSelection TBH))
		FMeshVertexSelection VertexSelection(&Mesh);
		VertexSelection.SelectByVertexID([&](int32 vid) { return TempLassoBuffer[vid] == 1; });
 		FMeshFaceSelection FaceSelection(&Mesh, VertexSelection, MinVertexCount);
		
		// yikes horrible hack...
		SelectedFaces = MoveTemp( const_cast<TSet<int>&>(FaceSelection.AsSet()) );

		ApplyROIFilters(SelectedFaces, false);
	});

	GS::EMeshSelectionEditMode EditMode = bCtrlToggle ? GS::EMeshSelectionEditMode::Remove : GS::EMeshSelectionEditMode::Replace;
	if ( bShiftToggle )
		EditMode = GS::EMeshSelectionEditMode::Add;

	GS::ApplySelectionEdit(TargetMesh, SelectedFaces, EditMode, LOCTEXT("LassoEdit", "Lasso Selection Edit"));
}



namespace GS
{

// this is very expensive, would be real nice to have an incremental-growing dijkstra
struct FMeshDijkstraCache
{
public:
	TSet<int> BoundaryEdges;
	TSet<int> BoundaryVertices;
	TSet<int> InteriorVertices;
	TArray<FVector3d> TriDistances;
	double DistanceScaleParam;
	typedef UE::Geometry::TMeshDijkstra<FDynamicMesh3> FMeshDijkstra;

	void Reset()
	{
		BoundaryEdges.Reset();
		BoundaryVertices.Reset();
		InteriorVertices.Reset();
		TriDistances.Reset();
	}

	void Initialize(const FDynamicMesh3* Mesh, double DistanceScaleParamIn, const TSet<int>& TriangleROI)
	{
		DistanceScaleParam = DistanceScaleParamIn;
		BoundaryEdges.Reset();
		BoundaryVertices.Reset();
		InteriorVertices.Reset();

		for (int tid : TriangleROI)
		{
			FIndex3i TriNbrEdges = Mesh->GetTriEdges(tid);
			for (int j = 0; j < 3; ++j) {
				FIndex2i EdgeT = Mesh->GetEdgeT(TriNbrEdges[j]);
				if (EdgeT.B == -1)
					BoundaryEdges.Add(TriNbrEdges[j]);
				else if (TriangleROI.Contains(EdgeT.A) != TriangleROI.Contains(EdgeT.B))
					BoundaryEdges.Add(TriNbrEdges[j]);
			}

			FIndex3i TriV = Mesh->GetTriangle(tid);
			InteriorVertices.Add(TriV.A); InteriorVertices.Add(TriV.B); InteriorVertices.Add(TriV.C);
		}
		for (int eid : BoundaryEdges) {
			FIndex2i EdgeV = Mesh->GetEdgeV(eid);
			BoundaryVertices.Add(EdgeV.A); BoundaryVertices.Add(EdgeV.B);
		}

		// TODO meshmixer version seems like maybe it is based on tri centroids? 

		TArray<FMeshDijkstra::FSeedPoint> Seeds;
		Seeds.Reserve(BoundaryVertices.Num());
		for (int vid : BoundaryVertices)
			Seeds.Add({ vid,vid,0 });


		FMeshDijkstra Dijkstra(Mesh);
		Dijkstra.ComputeToMaxDistance(Seeds, TNumericLimits<double>::Max());

		TriDistances.Reset();
		TriDistances.Reserve(Mesh->VertexCount());
		for (int tid : Mesh->TriangleIndicesItr())
		{
			FIndex3i Tri = Mesh->GetTriangle(tid);
			double d0 = Dijkstra.GetDistance(Tri.A) * (InteriorVertices.Contains(Tri.A) ? -1.0 : 1.0);
			double d1 = Dijkstra.GetDistance(Tri.B) * (InteriorVertices.Contains(Tri.B) ? -1.0 : 1.0); 
			double d2 = Dijkstra.GetDistance(Tri.C) * (InteriorVertices.Contains(Tri.C) ? -1.0 : 1.0);
			TriDistances.Add( FVector3d(tid, FMathd::Min3(d0,d1,d2), FMathd::Max3(d0,d1,d2)) );
		}
		TriDistances.Sort([](const FVector3d& A, const FVector3d& B) { return A.Z < B.Z; });
	}

	void ComputeSelection(double DistanceThreshParam, TSet<int>& Result)
	{
		double UseDist = DistanceThreshParam * DistanceScaleParam;

		int Num = TriDistances.Num();
		for (int i = 0; i < Num; ++i) {
			if ( TriDistances[i].Z <= UseDist)
				Result.Add( (int)TriDistances[i].X );
		}
	}
};
}



void UCTMeshSelectionTool::InitializeGeodesicCache()
{
	if (GeodesicCache.IsValid() == false)
		GeodesicCache = MakeShared<GS::FMeshDijkstraCache>();

	TargetMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {

		InitialGrowShrinkSelection.Reset();
		TargetMesh->ProcessSelection([&](const UE::Geometry::FGeometrySelection& MeshSelection) {
			EnumerateSelectionTriangles(MeshSelection, Mesh, [&](int32 TriangleID) {
				InitialGrowShrinkSelection.Add(TriangleID);
				});
			});

		GeodesicCache->Initialize(&Mesh, Settings->BrushSize.WorldSizeRange.Interpolate(0.5f), InitialGrowShrinkSelection);
	});
}
void UCTMeshSelectionTool::ResetGeodesicCache()
{
	GeodesicCache->Reset();
	InitialGrowShrinkSelection.Reset();
	CurGrowShrinkSelection.Reset();
}
void UCTMeshSelectionTool::BeginGeodesicGrowShrink()
{
	//TargetMesh->BeginElementSelectionChange();
	CurGrowShrinkParam = 0;
}
void UCTMeshSelectionTool::EndGeodesicGrowShrink()
{
	// restore initial selection
	TargetMesh->ClearCurrentElementSelection();
	TargetMesh->UpdateElementSelection(InitialGrowShrinkSelection, false);
	// emit change
	GS::ApplySelectionEdit(TargetMesh, CurGrowShrinkSelection, GS::EMeshSelectionEditMode::Replace, LOCTEXT("ExpandSelection", "Expand Selection"));

	//auto ChangeUniquePtr = TargetMesh->EndElementSelectionChange();
	//if (ChangeUniquePtr.IsValid())
	//	GetToolManager()->GetContextTransactionsAPI()->AppendChange(TargetMesh, MoveTemp(ChangeUniquePtr), LOCTEXT("ExpandSelection", "Expand Selection"));
}
void UCTMeshSelectionTool::UpdateGeodesicGrowShrink()
{
	double Distance = CurGrowShrinkParam;
	CurGrowShrinkSelection.Reset();
	GeodesicCache->ComputeSelection(Distance, CurGrowShrinkSelection);
	TargetMesh->ClearCurrentElementSelection();
	TargetMesh->UpdateElementSelection(CurGrowShrinkSelection, false);
}




#undef LOCTEXT_NAMESPACE