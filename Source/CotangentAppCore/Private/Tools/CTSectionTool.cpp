#include "Tools/CTSectionTool.h"
#include "InteractiveToolManager.h"
#include "ToolDataVisualizer.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/DynamicMeshSO.h"
#include "Mechanics/ConstructionPlaneMechanic.h"
#include "Tools/GSToolUtils.h"
#include "Tools/CTToolUtils.h"
#include "GSToolsSystem.h"
#include "PreviewMesh.h"
#include "Util/ColorConstants.h"
#include "BaseGizmos/CombinedTransformGizmo.h"

#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputBehaviors/GSClickOrDragBehavior.h"

#include "Util/MeshSectionAnalysis.h"
#include "Util/MeasureUtils.h"

#include "CanvasTypes.h"
#include "CanvasItem.h"
#include "Engine.h"  // for GEngine->GetSmallFont()
#include "SceneView.h"


using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTSectionTool"

bool UCTSectionToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return (GS::GetSingleTargetMeshSO() != nullptr);
}

UInteractiveTool* UCTSectionToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTSectionTool* NewTool = NewObject<UCTSectionTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->TargetMeshSO = GS::GetSingleTargetMeshSO();
	return NewTool;
}


namespace local
{
	static const int UCTSectionTool_ShiftModifier = 1;
	static const int UCTSectionTool_CtrlModifier = 2;
}



void UCTSectionTool::Setup()
{
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::UCTSectionTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::UCTSectionTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	//DragBehavior->SetDragWheelBehavior();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::UCTSectionTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::UCTSectionTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTSectionToolSettings>(this);
	AddToolPropertySource(Settings);
	Settings->WatchProperty(Settings->NumDecimals, [this](int) {});
	Settings->WatchProperty(Settings->bShowGizmo, [this](bool) {});
	Settings->RestoreProperties(this);

	FAxisAlignedBox3d WorldBounds = TargetMeshSO->GetBounds();

	PlaneMechanic = NewObject<UConstructionPlaneMechanic>(this);
	PlaneMechanic->Setup(this);
	PlaneMechanic->Initialize(this->TargetWorld, FFrame3d(WorldBounds.Center()));
	PlaneMechanic->bShowGrid = false;
	PlaneMechanic->OnPlaneChanged.AddUObject(this, &UCTSectionTool::OnSectionPlaneChanged);
	PlaneMechanic->CanUpdatePlaneFunc = [this]() { return Settings->bShowGizmo; };
	OnSectionPlaneChanged();

	PreviewMesh = NewObject<UPreviewMesh>(this);
	PreviewMesh->CreateInWorld(this->TargetWorld, TargetMeshSO->GetTransform());
	GS::ConfigurePreviewMeshForToolSystem(PreviewMesh, false);
	TArray<UMaterialInterface*> Materials = { GS::GetDefaultMeshMaterial(), GS::GetStandardSectionPlaneMaterial() };
	PreviewMesh->SetMaterials(Materials);
	PreviewMesh->bBuildSpatialDataStructure = true;

	TargetMeshSO->SetVisible(false);
}


void UCTSectionTool::OnTick(float DeltaTime)
{
	if (PlaneMechanic)
		PlaneMechanic->Tick(DeltaTime);

	if (bPlaneUpdatePending) {
		RecomputeSectionMeshes();
		bPlaneUpdatePending = false;
	}
}

void UCTSectionTool::OnSectionPlaneChanged()
{
	SectionPlaneWorld = PlaneMechanic->Plane;
	bPlaneUpdatePending = true;
}





void UCTSectionTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	FViewCameraState CamState = RenderAPI->GetCameraState();
	FVector RightVec = CamState.Right();

	FToolDataVisualizer Visualizer;
	Visualizer.BeginFrame(RenderAPI);

	FLinearColor OuterPerimColor = LinearColors::VideoRed3f();
	FLinearColor OuterCircleColor = LinearColors::VideoGreen3f();
	FLinearColor HoleCircleColor = LinearColors::VideoBlue3f();

	if (SectionInfo.IsValid() && SectionInfo->Regions.Num() > 0) 
	{
		for (int si = 0; si < SectionInfo->Regions.Num(); si++) {

			const FSectionRegion& Region = *SectionInfo->Regions[si];

			for (const FSegment3d& Segment : Region.WorldLoopSegments) {
				Visualizer.DrawLine(Segment.StartPoint(), Segment.EndPoint(), OuterPerimColor, 1.0f, false);
			}
			for (const FSegment3d& Segment : Region.WorldLoopSegments) {
				Visualizer.DrawLine(Segment.StartPoint(), Segment.EndPoint(), OuterPerimColor, 4.0f, true);
			}

			Visualizer.PushTransform(Region.WorldPlane.ToFTransform());

			FVector3d CircleCenter(Region.MinContCircle.Center.X, Region.MinContCircle.Center.Y, 0);
			Visualizer.DrawCircle(CircleCenter, FVector3d::UnitZ(), Region.MinContCircle.Radius, 128, OuterCircleColor, 1.0f, false);
			Visualizer.DrawCircle(CircleCenter, FVector3d::UnitZ(), Region.MinContCircle.Radius, 128, OuterCircleColor, 4.0f, true);

			if (CurrentSectionHitIndex.X == si) {
				const FCircle2d& MedialCircle = Region.MedialCircles[CurrentSectionHitIndex.Y];
				FVector3d MedialCenter(MedialCircle.Center.X, MedialCircle.Center.Y, 0.0f);		// ugh do better tolerance here...
				Visualizer.DrawCircle(MedialCenter, FVector3d::UnitZ(), MedialCircle.Radius, 64, FLinearColor::Black, 2.0f, false);
			}

			if (Settings->bShowHoles) 
			{
				for (const FSectionHole& Hole : Region.Holes)
				{
					FVector3d HoleCenter(Hole.MaxInnerCircle.Center.X, Hole.MaxInnerCircle.Center.Y, 0);
					double HoleMaxInnerRad = Hole.MaxInnerCircle.Radius;
					Visualizer.DrawCircle(HoleCenter, FVector3d::UnitZ(), Hole.MaxInnerCircle.Radius, 128, HoleCircleColor, 4.0f, false);

					FVector3d HoleLeftPos = HoleCenter - HoleMaxInnerRad * RightVec;
					FVector3d HoleRightPos = HoleCenter + HoleMaxInnerRad * RightVec;
					Visualizer.DrawLine(HoleLeftPos, HoleRightPos, HoleCircleColor, 1.0f, true);
				}
			}

			Visualizer.PopTransform();
		}
	}
	Visualizer.EndFrame();

	if (PlaneMechanic)
		PlaneMechanic->Render(RenderAPI);
}


void UCTSectionTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
	if (SectionInfo.IsValid() == false || SectionInfo->Regions.Num() == 0)
		return;

	FViewCameraState CamState = RenderAPI->GetCameraState();
	FVector RightVec = CamState.Right();

	float DPIScale = Canvas->GetDPIScale();
	UFont* UseFont = GEngine->GetMediumFont();
	float CharHeight = UseFont->GetMaxCharHeight();
	const FSceneView* SceneView = RenderAPI->GetSceneView();

	// todo somehow make this configurable at app/scene level...
	FString CurrentUnits = TEXT("mm");

	for (int si = 0; si < SectionInfo->Regions.Num(); si++) {
		const FSectionRegion& Region = *SectionInfo->Regions[si];

		FVector3d CircleCenterWorld = Region.WorldPlane.FromPlaneUV(Region.MinContCircle.Center);
		double RadiusWorld = Region.MinContCircle.Radius;	/// WRONG!
		FVector3d RightPos = CircleCenterWorld + RadiusWorld * RightVec;

		FString ContRadiusString = GS::MakeMeasurementString(TEXT("Diam:"), 2 * RadiusWorld, Settings->NumDecimals, CurrentUnits);
		int Height, Width;
		UseFont->GetStringHeightAndWidth(ContRadiusString, Height, Width);

		FVector2D PixelLocation;
		SceneView->WorldToPixel(RightPos, PixelLocation);
		PixelLocation.X += 1.0 * CharHeight;
		PixelLocation.Y -= 0.5 * CharHeight;
		Canvas->DrawShadowedString(PixelLocation.X / (double)DPIScale, PixelLocation.Y / (double)DPIScale, *ContRadiusString, UseFont, FLinearColor::White);

		FString AreaString = GS::MakeMeasurementString(TEXT("Area:"), Region.WorldArea, Settings->NumDecimals, *CurrentUnits, true);
		UseFont->GetStringHeightAndWidth(AreaString, Height, Width);
		PixelLocation.Y += 1.1 * CharHeight;
		Canvas->DrawShadowedString(PixelLocation.X / (double)DPIScale, PixelLocation.Y / (double)DPIScale, *AreaString, UseFont, FLinearColor::White);

		FString PerimString = GS::MakeMeasurementString(TEXT("Perim:"), Region.WorldPerimeter, Settings->NumDecimals, *CurrentUnits);
		UseFont->GetStringHeightAndWidth(PerimString, Height, Width);
		PixelLocation.Y += 1.1 * CharHeight;
		Canvas->DrawShadowedString(PixelLocation.X / (double)DPIScale, PixelLocation.Y / (double)DPIScale, *PerimString, UseFont, FLinearColor::White);

		if (CurrentSectionHitIndex.X == si) {
			const FCircle2d& MedialCircle = Region.MedialCircles[CurrentSectionHitIndex.Y];
			FVector3d MedialCenterWorld = Region.WorldPlane.FromPlaneUV(MedialCircle.Center);
			FString MedialDiamString = GS::MakeMeasurementString(TEXT("D:"), 2 * MedialCircle.Radius, Settings->NumDecimals, *CurrentUnits);
			UseFont->GetStringHeightAndWidth(MedialDiamString, Height, Width);
			SceneView->WorldToPixel(MedialCenterWorld, PixelLocation);
			PixelLocation.X -= Width * 0.5;
			PixelLocation.Y -= 0.5 * CharHeight;
			Canvas->DrawShadowedString(PixelLocation.X / (double)DPIScale, PixelLocation.Y / (double)DPIScale, *MedialDiamString, UseFont, FLinearColor::White);
		}


		if (Settings->bShowHoles)
		{
			for (const FSectionHole& Hole : Region.Holes)
			{
				FVector3d HoleCenter = Region.WorldPlane.FromPlaneUV(Hole.MaxInnerCircle.Center);
				double HoleRadius = Hole.MaxInnerCircle.Radius;

				FString MaxHoleRadString = GS::MakeMeasurementString(TEXT("D:"), 2 * HoleRadius, Settings->NumDecimals, *CurrentUnits);
				UseFont->GetStringHeightAndWidth(MaxHoleRadString, Height, Width);

				SceneView->WorldToPixel(HoleCenter, PixelLocation);
				PixelLocation.X -= Width * 0.5;
				PixelLocation.Y -= 0.5 * CharHeight;
				Canvas->DrawShadowedString(PixelLocation.X / (double)DPIScale, PixelLocation.Y / (double)DPIScale, *MaxHoleRadString, UseFont, FLinearColor::White);

				FString HoleAreaString = GS::MakeMeasurementString(TEXT("A:"), Hole.WorldArea, Settings->NumDecimals, *CurrentUnits, true);
				UseFont->GetStringHeightAndWidth(HoleAreaString, Height, Width);
				PixelLocation.Y += 1.1 * CharHeight;
				Canvas->DrawShadowedString(PixelLocation.X / (double)DPIScale, PixelLocation.Y / (double)DPIScale, *HoleAreaString, UseFont, FLinearColor::White);

			}
		}

	};


}

void UCTSectionTool::Shutdown(EToolShutdownType ShutdownType)
{
	Settings->SaveProperties(this);

	if (PlaneMechanic) {
		PlaneMechanic->Shutdown();
		PlaneMechanic = nullptr;
	}

	if (PreviewMesh != nullptr) {
		PreviewMesh->Disconnect();
		PreviewMesh = nullptr;
	}

	TargetMeshSO->SetVisible(true);

	UInteractiveTool::Shutdown(ShutdownType);
}

void UCTSectionTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	//ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
	//	TEXT("SuperQ"), LOCTEXT("SuperQ", "SuperQ"),
	//	LOCTEXT("SuperQTooltip", "SuperQ Command for this Tool"),
	//	EModifierKey::None, EKeys::Q, [this]() { });
}

void UCTSectionTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}

FInputRayHit UCTSectionTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	return FInputRayHit();
}
void UCTSectionTool::OnClicked(const FInputDeviceRay& ClickPos)
{
}


FInputRayHit UCTSectionTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	FHitResult HitResult;
	if (PreviewMesh->FindRayIntersection(PressPos.WorldRay, HitResult)) {
		int HitGroupID = -1;
		PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) { HitGroupID = Mesh.GetTriangleGroup(HitResult.FaceIndex); });
		if (HitGroupID > 0)
			return FInputRayHit(HitResult.Distance);
	}
	return FInputRayHit();
}

void UCTSectionTool::OnClickPress(const FInputDeviceRay& PressPos)
{
	UpdateSectionHit(PressPos.WorldRay);
}

void UCTSectionTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
	UpdateSectionHit(DragPos.WorldRay);
}

void UCTSectionTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
}

void UCTSectionTool::OnTerminateDragSequence()
{
}


FInputRayHit UCTSectionTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTSectionTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
}

bool UCTSectionTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	return false;
}

void UCTSectionTool::OnEndHover()
{
}

void UCTSectionTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::UCTSectionTool_ShiftModifier) {
		bShiftToggle = bIsOn;
	} else if (ModifierID == local::UCTSectionTool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}


void UCTSectionTool::UpdateSectionHit(const FRay3d& WorldRay)
{
	FHitResult HitResult;
	if (PreviewMesh->FindRayIntersection(WorldRay, HitResult)) {
		int HitGroupID = -1;
		PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) { HitGroupID = Mesh.GetTriangleGroup(HitResult.FaceIndex); });
		if (HitGroupID > 0) 
		{
			int RegionIndex = HitGroupID - 1;
			FSectionRegion& Region = *SectionInfo->Regions[RegionIndex];
			FVector2d LocalPos = Region.WorldPlane.ToPlaneUV(HitResult.ImpactPoint);
			int N = Region.MedialCircles.Num();
			double MaxRadius = 0; int MaxIndex = -1;
			for (int i = 0; i < N; ++i) {
				if (Region.MedialCircles[i].Radius > MaxRadius && Region.MedialCircles[i].IsInsideOrOn(LocalPos) ) {
					MaxRadius = Region.MedialCircles[i].Radius;
					MaxIndex = i;
				}
			}
			if (MaxIndex >= 0) {
				CurrentSectionHitIndex = FIntVector(RegionIndex, MaxIndex, 0);
			}
		}
	}
}


void UCTSectionTool::RecomputeSectionMeshes()
{
	FDynamicMesh3 MeshCopy;
	TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		MeshCopy = Mesh;
	});

	SectionInfo = MakeShared<GS::FMeshSectionAnalysis>();
	GS::ComputeSectionAnalysis(MeshCopy, TargetMeshSO->GetTransform(),
		SectionPlaneWorld, *SectionInfo);

	CurrentSectionHitIndex = FIntVector(-1, -1, -1);
	PreviewMesh->UpdatePreview(MoveTemp(MeshCopy));
}


#undef LOCTEXT_NAMESPACE

