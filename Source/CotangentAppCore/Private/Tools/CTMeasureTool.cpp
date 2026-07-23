#include "Tools/CTMeasureTool.h"
#include "InteractiveToolManager.h"
#include "ToolDataVisualizer.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/DynamicMeshSO.h"
#include "Tools/GSToolUtils.h"

#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputBehaviors/GSClickOrDragBehavior.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Util/MeasureUtils.h"

#include "CanvasTypes.h"
#include "CanvasItem.h"
#include "Engine.h"  // for GEngine->GetSmallFont()
#include "SceneView.h"

using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTMeasureTool"

bool UCTMeasureToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return true;
}

UInteractiveTool* UCTMeasureToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	return NewObject<UCTMeasureTool>(SceneState.ToolManager);
}


namespace local
{
	static const int UCTMeasureTool_ShiftModifier = 1;
	static const int UCTMeasureTool_CtrlModifier = 2;
}



void UCTMeasureTool::Setup()
{
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::UCTMeasureTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::UCTMeasureTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	//DragBehavior->SetDragWheelBehavior();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::UCTMeasureTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::UCTMeasureTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTMeasureToolSettings>(this);
	AddToolPropertySource(Settings);
	//Settings->WatchProperty(Settings->bToggle, [this](bool) { });
	//Settings->WatchProperty(Settings->Parameter, [this](float) {});
	Settings->WatchProperty(Settings->MeasureMode, [this](ECTMeasureToolMode) { bHaveCurrentMeasurement = false; });
	Settings->RestoreProperties(this);
}


void UCTMeasureTool::OnTick(float DeltaTime)
{
}

void UCTMeasureTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	FToolDataVisualizer Visualizer;
	Visualizer.BeginFrame(RenderAPI);

	if (bHaveCurrentMeasurement) {
		Draw_Measure(Visualizer, CurrentMeasurement);
	}

	if (Settings->bShowSaved)
	{
		for (const MeasureInfo& SavedMeasurement : SavedMeasurements)
			Draw_Measure(Visualizer, SavedMeasurement);
	}

	Visualizer.EndFrame();
}

void UCTMeasureTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
	float DPIScale = Canvas->GetDPIScale();
	UFont* UseFont = GEngine->GetMediumFont();
	float CharHeight = UseFont->GetMaxCharHeight();
	FViewCameraState CamState = RenderAPI->GetCameraState();
	const FSceneView* SceneView = RenderAPI->GetSceneView();
	const TCHAR* Units = TEXT("mm");

	auto draw = [&](const MeasureInfo& Measurement)
	{
		FString String = GS::MakeMeasurementString(TEXT(""), Measurement.Measurement.X, Settings->NumDecimals, Units, false);
		int Height, Width;
		UseFont->GetStringHeightAndWidth(String, Height, Width);

		FVector3d LabelWorldPos = Measurement.WorldPosA;
		FVector2d PixelOffset(-Width / 2, -1.5 * CharHeight);
		if (Measurement.MeasureType == ECTMeasureToolMode::PointToPoint) {
			LabelWorldPos = (Measurement.WorldPosA + Measurement.WorldPosB) * 0.5;
		}

		FVector2D PixelLocation;
		SceneView->WorldToPixel(LabelWorldPos, PixelLocation);
		PixelLocation += PixelOffset;

		Canvas->DrawShadowedString(PixelLocation.X / (double)DPIScale, PixelLocation.Y / (double)DPIScale, *String, UseFont, FLinearColor::White);
	};

	if (bHaveCurrentMeasurement)
		draw(CurrentMeasurement);
	if (Settings->bShowSaved) {
		for (const MeasureInfo& SavedMeasurement : SavedMeasurements)
			draw(SavedMeasurement);
	}

}



void UCTMeasureTool::Shutdown(EToolShutdownType ShutdownType)
{
	Settings->SaveProperties(this);

	UInteractiveTool::Shutdown(ShutdownType);
}

void UCTMeasureTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	//ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
	//	TEXT("SuperQ"), LOCTEXT("SuperQ", "SuperQ"),
	//	LOCTEXT("SuperQTooltip", "SuperQ Command for this Tool"),
	//	EModifierKey::None, EKeys::Q, [this]() { });
}

void UCTMeasureTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}


FInputRayHit UCTMeasureTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	return FInputRayHit();
}
void UCTMeasureTool::OnClicked(const FInputDeviceRay& ClickPos)
{
}


FInputRayHit UCTMeasureTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	return TryBegin_Measure(PressPos.WorldRay);
}

void UCTMeasureTool::OnClickPress(const FInputDeviceRay& PressPos)
{
	TryBegin_Measure(PressPos.WorldRay);

	CurrentStats.Min = FVector3d(999999.0);
	CurrentStats.Max = FVector3d::Zero();
	CurrentStats.Accum = FVector3d::Zero();
	CurrentStats.Count = FIntVector3::ZeroValue;

	Update_Measure(PressPos.WorldRay);
	LastUpdatePos = PressPos;
}

void UCTMeasureTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
	if (Distance(DragPos.ScreenPosition, LastUpdatePos.ScreenPosition) < 0.1)
		return;

	Update_Measure(DragPos.WorldRay);
	LastUpdatePos = DragPos;
}

void UCTMeasureTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
}

void UCTMeasureTool::OnTerminateDragSequence()
{
}


FInputRayHit UCTMeasureTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTMeasureTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
}

bool UCTMeasureTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	return false;
}

void UCTMeasureTool::OnEndHover()
{
}



void UCTMeasureTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::UCTMeasureTool_ShiftModifier) {
		bShiftToggle = bIsOn;
	} else if (ModifierID == local::UCTMeasureTool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}


FString UCTMeasureTool::GetCurrentMeasurementString() const
{
	const TCHAR* Units = TEXT("mm");
	if (bHaveCurrentMeasurement) 
		return GS::MakeMeasurementString(TEXT("Cur: "), CurrentMeasurement.Measurement.X, Settings->NumDecimals, Units, false);
	return FString("--");
}
FString UCTMeasureTool::GetCurrentMinMaxString(bool bWantMax) const
{
	const TCHAR* Units = TEXT("mm");
	if (bHaveCurrentMeasurement) {
		FVector3d val = (bWantMax) ? CurrentStats.Max : CurrentStats.Min;
		const TCHAR* label = (bWantMax) ? TEXT("Max: ") : TEXT("Min: ");
		return GS::MakeMeasurementString(label, val.X, Settings->NumDecimals, Units, false);
	}
	return FString("--");
	
}
FString UCTMeasureTool::GetCurrentAvgString() const
{
	const TCHAR* Units = TEXT("mm");
	if (bHaveCurrentMeasurement)
		return GS::MakeMeasurementString(TEXT("Avg: "), CurrentStats.Accum.X/(double)CurrentStats.Count.X, Settings->NumDecimals, Units, false);
	return FString("--");
}



void UCTMeasureTool::SaveCurrentMeasurement(FString Name)
{
	if (bHaveCurrentMeasurement) {
		MeasureInfo NewMeasure = CurrentMeasurement;
		NewMeasure.Stats = CurrentStats;

		FString UseName = Name;
		if (Name.IsEmpty()) {
			switch (NewMeasure.MeasureType) {
				case ECTMeasureToolMode::PointToPoint: UseName = TEXT("Distance"); break;
				case ECTMeasureToolMode::MinThickness: UseName = TEXT("Thickness"); break;
				case ECTMeasureToolMode::EnclosingCircle: UseName = TEXT("Diameter"); break;
			}
		}

		int MaxNumber = -1;
		for (const MeasureInfo& Existing : SavedMeasurements) {
			if (Existing.Name.Compare(UseName) == 0)
				MaxNumber = FMath::Max(Existing.Number, MaxNumber);
		}

		NewMeasure.Name = UseName;
		NewMeasure.Number = MaxNumber + 1;

		SavedMeasurements.Add(NewMeasure);
	}
}
void UCTMeasureTool::ClearMeasurements()
{
	SavedMeasurements.Reset();
}

void UCTMeasureTool::EnumerateSavedMeasurements(
	TFunctionRef<void(ECTMeasureToolMode Type, FString Name, FVector3d Measurement)> Callback) const
{
	for (const MeasureInfo& Existing : SavedMeasurements)
	{
		FString UniqueName = (Existing.Number > 0) ? FString::Printf(TEXT("%s_%d"), *Existing.Name, Existing.Number) : Existing.Name;
		Callback(Existing.MeasureType, UniqueName, Existing.Measurement);
	}
}


FInputRayHit UCTMeasureTool::TryBegin_Measure(const FRay3d& WorldRay)
{
	switch (Settings->MeasureMode) {
	case ECTMeasureToolMode::MinThickness:
		return TryBegin_MinThickness(WorldRay);
	case ECTMeasureToolMode::PointToPoint:
		return TryBegin_PointToPoint(WorldRay);
	case ECTMeasureToolMode::EnclosingCircle:
		return TryBegin_MaxCircle(WorldRay);
	}
	return FInputRayHit();
}

void UCTMeasureTool::Update_Measure(const FRay3d& WorldRay)
{
	

	switch (Settings->MeasureMode) {
	case ECTMeasureToolMode::MinThickness:
		Update_MinThickness(WorldRay);
		break;
	case ECTMeasureToolMode::PointToPoint:
		Update_PointToPoint(WorldRay);
		break;
	case ECTMeasureToolMode::EnclosingCircle:
		Update_MaxCircle(WorldRay);
		break;
	}

	CurrentStats.Min.X = FMath::Min(CurrentMeasurement.Measurement.X, CurrentStats.Min.X);
	CurrentStats.Max.X = FMath::Max(CurrentMeasurement.Measurement.X, CurrentStats.Max.X);
	CurrentStats.Accum += CurrentMeasurement.Measurement;
	CurrentStats.Count += FIntVector3(1, 1, 1);
}


void UCTMeasureTool::Draw_Measure(FToolDataVisualizer& Render, const MeasureInfo& Info)
{
	switch (Info.MeasureType) {
	case ECTMeasureToolMode::MinThickness:
		Draw_MinThickness(Render, Info);
		break;
	case ECTMeasureToolMode::PointToPoint:
		Draw_PointToPoint(Render, Info);
		break;
	case ECTMeasureToolMode::EnclosingCircle:
		Draw_MaxCircle(Render, Info);
		break;
	}
}


FInputRayHit UCTMeasureTool::TryBegin_MinThickness(const FRay3d& WorldRay)
{
	FGSHitResult HitResult;
	UGSSceneObject* NearestHitSO = UGSSceneSubsystem::Get()->FindNearestHitObject(WorldRay, HitResult);
	if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(NearestHitSO)) {
		LastHitTargetSO = MeshSO;
		LastHitResult = HitResult;
		return FInputRayHit(HitResult.HitDistance, HitResult.HitNormal);
	}
	return FInputRayHit();
}

void UCTMeasureTool::Update_MinThickness(const FRay3d& WorldRay)
{
	if (!LastHitTargetSO) return;

	FTransformSRT3d XForm = LastHitTargetSO->GetTransform();
	FRay3d LocalRay = XForm.InverseTransformRay(WorldRay);

	FFrame3d LocalMeasureFrame = FFrame3d();
	if (Settings->bWorldFrame)
		LocalMeasureFrame.Transform(XForm.InverseUnsafe());

	LastHitTargetSO->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& AABBTree)
	{
		FIntrRay3Triangle3d Intr(LocalRay, FTriangle3d());
		int HitTID = GS::NearestHit(Mesh, AABBTree, LocalRay, Intr);
		if (Mesh.IsTriangle(HitTID)) {
			FVector3d LocalHitPoint = LocalRay.PointAt(Intr.RayParameter);
			SnapHitPoint(Mesh, LocalHitPoint, HitTID);

			LocalMeasureFrame.Origin = LocalHitPoint;
			FMeasureResult Result = GS::MeasurePartWidth(Mesh, AABBTree,
				LocalRay.PointAt(Intr.RayParameter), HitTID, (GS::EMeasureDirection)Settings->Direction, LocalMeasureFrame);
			if (Result.IsValid())
			{
				CurrentMeasurement.MeasureType = ECTMeasureToolMode::MinThickness;
				CurrentMeasurement.WorldPosA = XForm.TransformPosition(Result.StartPoint);
				CurrentMeasurement.WorldPosB = XForm.TransformPosition(Result.EndPoint);
				CurrentMeasurement.SurfaceHitPos = CurrentMeasurement.WorldPosA;
				CurrentMeasurement.Measurement.X = FVector::Distance(CurrentMeasurement.WorldPosA, CurrentMeasurement.WorldPosB);
				bHaveCurrentMeasurement = true;
			}
		}
	});
}

void UCTMeasureTool::Draw_MinThickness(FToolDataVisualizer& Render, const MeasureInfo& Info)
{
	Render.DrawPoint(Info.WorldPosA, FLinearColor::Red, 12.0f, false);
	Render.DrawLine(Info.WorldPosA, Info.WorldPosB, FLinearColor::Yellow, 4.0f, false);
	Render.DrawPoint(Info.WorldPosB, FLinearColor::Red, 8.0f, false);
}



FInputRayHit UCTMeasureTool::TryBegin_PointToPoint(const FRay3d& WorldRay)
{
	FGSHitResult HitResult;
	UGSSceneObject* NearestHitSO = UGSSceneSubsystem::Get()->FindNearestHitObject(WorldRay, HitResult);
	if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(NearestHitSO)) {
		LastHitTargetSO = MeshSO;
		LastHitResult = HitResult;
		return FInputRayHit(HitResult.HitDistance, HitResult.HitNormal);
	}
	return FInputRayHit();
}

void UCTMeasureTool::Update_PointToPoint(const FRay3d& WorldRay)
{
	if (!LastHitTargetSO) return;

	FTransformSRT3d XForm = LastHitTargetSO->GetTransform();
	FRay3d LocalRay = XForm.InverseTransformRay(WorldRay);

	FFrame3d WorldMeasureFrame = FFrame3d();
	if (!Settings->bWorldFrame)
		WorldMeasureFrame.Transform(XForm);

	LastHitTargetSO->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& AABBTree)
	{
		FIntrRay3Triangle3d Intr(LocalRay, FTriangle3d());
		int HitTID = GS::NearestHit(Mesh, AABBTree, LocalRay, Intr);
		if (Mesh.IsTriangle(HitTID)) 
		{
			FVector3d LocalHitPoint = LocalRay.PointAt(Intr.RayParameter);
			SnapHitPoint(Mesh, LocalHitPoint, HitTID);

			if (bHaveCurrentMeasurement == false) {
				CurrentMeasurement.WorldPosA = CurrentMeasurement.WorldPosB = XForm.TransformPosition(LocalHitPoint);
			} else {
				if (bShiftToggle)
					CurrentMeasurement.WorldPosB = XForm.TransformPosition(LocalHitPoint);
				else
					CurrentMeasurement.WorldPosA = XForm.TransformPosition(LocalHitPoint);
			}

			// save pre-project position
			CurrentMeasurement.SurfaceHitPos = CurrentMeasurement.WorldPosB;

			if (Settings->Direction != ECTMeasureToolDirection::Normal)
			{
				FVector3d AxisDir = WorldMeasureFrame.GetAxis((int)Settings->Direction);
				FLine3d AxisLine(CurrentMeasurement.WorldPosA, AxisDir);
				CurrentMeasurement.WorldPosB = AxisLine.PointAt( AxisLine.Project(CurrentMeasurement.WorldPosB) );
			}

			CurrentMeasurement.MeasureType = ECTMeasureToolMode::PointToPoint;
			CurrentMeasurement.Measurement.X = FVector::Distance(CurrentMeasurement.WorldPosA, CurrentMeasurement.WorldPosB);
			bHaveCurrentMeasurement = true;
		}
	});
}

void UCTMeasureTool::Draw_PointToPoint(FToolDataVisualizer& Render, const MeasureInfo& Info)
{
	if (Settings->Direction != ECTMeasureToolDirection::Normal)
	{
		Render.DrawLine(Info.SurfaceHitPos, Info.WorldPosB, FLinearColor(0.2f, 0.2f, 0.2f), 2.0f, false);
		Render.DrawPoint(Info.SurfaceHitPos, FLinearColor(0.2f, 0.2f, 0.2f), 8.0f, false);
	}

	Render.DrawPoint(Info.WorldPosA, FLinearColor::Red, 12.0f, false);
	Render.DrawLine(Info.WorldPosA, Info.WorldPosB, FLinearColor::Yellow, 4.0f, false);

	Render.DrawPoint(Info.WorldPosB, FLinearColor::Red, 8.0f, false);
}



FInputRayHit UCTMeasureTool::TryBegin_MaxCircle(const FRay3d& WorldRay)
{
	FGSHitResult HitResult;
	UGSSceneObject* NearestHitSO = UGSSceneSubsystem::Get()->FindNearestHitObject(WorldRay, HitResult);
	if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(NearestHitSO)) {
		LastHitTargetSO = MeshSO;
		LastHitResult = HitResult;
		return FInputRayHit(HitResult.HitDistance, HitResult.HitNormal);
	}
	return FInputRayHit();
}
void UCTMeasureTool::Update_MaxCircle(const FRay3d& WorldRay)
{
	if (!LastHitTargetSO) return;

	FTransformSRT3d XForm = LastHitTargetSO->GetTransform();
	FRay3d LocalRay = XForm.InverseTransformRay(WorldRay);

	FFrame3d LocalMeasureFrame = FFrame3d();
	if (Settings->bWorldFrame)
		LocalMeasureFrame.Transform(XForm.InverseUnsafe());

	LastHitTargetSO->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& AABBTree)
	{
		FIntrRay3Triangle3d Intr(LocalRay, FTriangle3d());
		int HitTID = GS::NearestHit(Mesh, AABBTree, LocalRay, Intr);
		if (Mesh.IsTriangle(HitTID)) {
			FVector3d LocalHitPoint = LocalRay.PointAt(Intr.RayParameter);
			SnapHitPoint(Mesh, LocalHitPoint, HitTID);

			LocalMeasureFrame.Origin = LocalHitPoint;

			TArray<FSegment3d> CutSegments;
			TempBuffers.Reset();
			FMeasureResult Result = GS::MeasurePartRadiusConnectedToTri(Mesh, AABBTree,
				LocalHitPoint, HitTID, (GS::EMeasureDirection)Settings->Direction, LocalMeasureFrame,
				&CutSegments, &TempBuffers);

			if (Result.IsValid())
			{
				CurrentMeasurement.MeasureType = ECTMeasureToolMode::EnclosingCircle;
				CurrentMeasurement.SurfaceHitPos = XForm.TransformPosition(LocalHitPoint);
				CurrentMeasurement.WorldPosA = XForm.TransformPosition(Result.StartPoint);
				CurrentMeasurement.WorldPosB = XForm.TransformPosition(Result.EndPoint);
				CurrentMeasurement.Frame = Result.Frame;
				CurrentMeasurement.Measurement.X = FVector::Distance(CurrentMeasurement.WorldPosA, CurrentMeasurement.WorldPosB);
				CurrentMeasurement.Measurement.Y = Result.Parameters.X;		// radius
				CurrentMeasurement.Segments = MoveTemp(CutSegments);
				bHaveCurrentMeasurement = true;
			}
		}
	});
}
void UCTMeasureTool::Draw_MaxCircle(FToolDataVisualizer& Render, const MeasureInfo& Info)
{
	Render.DrawPoint(Info.WorldPosA, FLinearColor::Red, 8.0f, false);
	Render.DrawLine(Info.WorldPosA, Info.WorldPosB, FLinearColor::Yellow, 1.0f, false);
	Render.DrawPoint(Info.WorldPosB, FLinearColor::Red, 8.0f, false);
	Render.DrawPoint(Info.SurfaceHitPos, FLinearColor::Red, 12.0f, false);
	

	FVector3d LocalCenter = Info.Frame.Origin;
	FVector3d LocalZ = Info.Frame.Z();

	FTransformSRT3d XForm = LastHitTargetSO->GetTransform();
	Render.PushTransform(XForm);
	Render.DrawPoint(LocalCenter, FLinearColor::Green, 12.0f, false);

	double MeasuredRadius = Info.Measurement.Y;
	Render.DrawCircle(LocalCenter, LocalZ, MeasuredRadius, 128, FLinearColor::Green, 1.0f, false);
	Render.DrawCircle(LocalCenter, LocalZ, MeasuredRadius, 128, FLinearColor::Green, 4.0f, true);

	for (const FSegment3d& Segment : Info.Segments) {
		Render.DrawLine(Segment.StartPoint(), Segment.EndPoint(), FLinearColor::Red, 1.0f, false);
	}
	for (const FSegment3d& Segment : Info.Segments) {
		Render.DrawLine(Segment.StartPoint(), Segment.EndPoint(), FLinearColor::Red, 3.0f, true);
	}

	Render.PopTransform();
}



void UCTMeasureTool::SnapHitPoint(const FDynamicMesh3& Mesh, FVector3d& LocalPos, int HitTriID) const
{
	if (Settings->SnapMode == ECTMeasureToolSnapMode::None)
		return;

	FVector3d TriV[3];
	Mesh.GetTriVertices(HitTriID, TriV[0], TriV[1], TriV[2]);

	double MinDistSqr = FMathd::MaxReal;
	FVector3d NearestSnapPos = LocalPos;
	for (int j = 0; j < 3; ++j) {
		FVector3d SnapPos = TriV[j];
		
		if (Settings->SnapMode == ECTMeasureToolSnapMode::Edges) {
			FSegment3d Edge(TriV[j], TriV[(j + 1) % 3]);
			SnapPos = Edge.NearestPoint(LocalPos);
		}
		else if (Settings->SnapMode == ECTMeasureToolSnapMode::Centroids)
		{
			SnapPos = 0.5 * (TriV[j] + TriV[(j + 1) % 3]);
		}

		double DistSqr = DistanceSquared(SnapPos, LocalPos);
		if (DistSqr < MinDistSqr) {
			MinDistSqr = DistSqr;
			NearestSnapPos = SnapPos;
		}
	}
	
	if (Settings->SnapMode == ECTMeasureToolSnapMode::Centroids) {
		FVector3d TriCentroid = (TriV[0] + TriV[1] + TriV[2]) / 3.0;
		double DistSqr = DistanceSquared(TriCentroid, LocalPos);
		if (DistSqr < MinDistSqr) {
			MinDistSqr = DistSqr;
			NearestSnapPos = TriCentroid;
		}
	}

	LocalPos = NearestSnapPos;
	// normal??
}


#undef LOCTEXT_NAMESPACE