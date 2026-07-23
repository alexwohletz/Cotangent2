#include "Tools/CTMeshSegmentTool.h"

#include "InteractiveToolManager.h"
#include "MeshScene/DynamicMeshSO.h"
#include "PreviewMesh.h"

#include "Tools/GSToolUtils.h"
#include "Tools/CTToolUtils.h"
#include "Tools/MeshSelectionEdits.h"
#include "RuntimeToolsFramework/IGSViewportCaptureProvider.h"
#include "GSToolsSystem.h"

#include "InputBehaviors/GSClickOrDragBehavior.h"
#include "BaseBehaviors/MouseHoverBehavior.h"

#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "PixelFormat.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Spatial/MeshAABBTree3.h"
#include "Selections/MeshConnectedComponents.h"
#include "MeshQueries.h"
#include "MeshScene/DynamicMeshSO.h"

#include "GameFramework/Actor.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "UnrealClient.h"

#include "ImageCore.h"
#include "ImageUtils.h"

#include "Async/ParallelFor.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"

#include "Sam3CppSubsystem.h"


using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTMeshSegmentTool"


// Undo/redo record for a SelectedTriangles change. Before/After are sorted triangle-ID
// arrays — undo restores Before, redo restores After. Only Prompt/Bounds mode operations
// emit these; stream-mode propagate updates the selection silently per the user's spec.
class FCTMeshSegment_SelectionChange : public FToolCommandChange
{
public:
	TArray<int> Before;
	TArray<int> After;

	virtual void Apply(UObject* Object) override
	{
		if (UCTMeshSegmentTool* T = Cast<UCTMeshSegmentTool>(Object)) {
			T->RestoreSelectionFromUndo(After);
		}
	}
	virtual void Revert(UObject* Object) override
	{
		if (UCTMeshSegmentTool* T = Cast<UCTMeshSegmentTool>(Object)) {
			T->RestoreSelectionFromUndo(Before);
		}
	}
	virtual FString ToString() const override { return TEXT("FCTMeshSegment_SelectionChange"); }
};


// Flip to true to write the per-frame capture + segmented composites under C:\scratch\
// (AAA_CapturedFrame_<N>.png / AAA_Segmented_<N>.png). Off in shipped builds — the disk
// I/O is only useful when debugging the stream-mode pipeline.
static constexpr bool bCTMeshSegment_WriteDebugFrames = false;


// Stream-mode framing-guide rectangle in viewport-pixel space: a square sized to 80%
// of the viewport HEIGHT, centered. Capped at the viewport width so very narrow viewports
// still produce a valid square. Used both for HUD rendering and as the actual capture
// region — keeping the math in one place ensures the user sees the exact region that gets
// fed to the tracker.
static bool ComputeFramingRect(int ViewportW, int ViewportH, FIntRect& Out)
{
	if (ViewportW <= 0 || ViewportH <= 0) return false;
	int Side = (int)((float)ViewportH * 0.80f);
	Side = FMath::Min(Side, ViewportW);
	const int Half = Side / 2;
	const int CX = ViewportW / 2;
	const int CY = ViewportH / 2;
	Out.Min.X = FMath::Clamp(CX - Half, 0, ViewportW);
	Out.Min.Y = FMath::Clamp(CY - Half, 0, ViewportH);
	Out.Max.X = FMath::Clamp(CX + Half, 0, ViewportW);
	Out.Max.Y = FMath::Clamp(CY + Half, 0, ViewportH);
	return Out.Width() > 0 && Out.Height() > 0;
}


bool UCTMeshSegmentToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return GS::GetSingleTargetMeshSO() != nullptr;
}

UInteractiveTool* UCTMeshSegmentToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTMeshSegmentTool* NewTool = NewObject<UCTMeshSegmentTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->TargetMeshSO = GS::GetSingleTargetMeshSO();
	return NewTool;
}


UCTMeshSegmentTool::UCTMeshSegmentTool()
{
	SetToolDisplayName(LOCTEXT("ToolName", "Mesh Segment"));
}


void UCTMeshSegmentTool::SyncSelectionToSO()
{
	if (!TargetMeshSO) return;
	// Clear the SO's current set without emitting an undo (we manage selection state
	// inside the tool; the SO copy is purely for visualization).
	TArray<int> Existing;
	TargetMeshSO->GetSelectedTriangles(Existing);
	if (Existing.Num() > 0) {
		TargetMeshSO->UpdateElementSelection(Existing, /*bRemove=*/true);
	}
	if (SelectedTriangles.Num() > 0) {
		TargetMeshSO->UpdateElementSelection(SelectedTriangles, /*bRemove=*/false);
	}
}


void UCTMeshSegmentTool::DisableSelectionForCapture()
{
	if (!TargetMeshSO) return;
	// We don't need the FToolCommandChange — selection is restored from SelectedTriangles
	// in EnableSelectionAfterCapture, not via undo.
	TargetMeshSO->DisableElementSelection();
}


void UCTMeshSegmentTool::EnableSelectionAfterCapture()
{
	if (!TargetMeshSO) return;
	TargetMeshSO->EnableElementSelection();
	if (SelectedTriangles.Num() > 0) {
		TargetMeshSO->UpdateElementSelection(SelectedTriangles, /*bRemove=*/false);
	}
}


// Modifier IDs for the click-or-drag behavior. Local to this file — they only need
// to be distinct integers within this tool's behavior set.
namespace
{
	constexpr int CTMeshSegment_ShiftModifier = 1;
	constexpr int CTMeshSegment_CtrlModifier = 2;

	// Project a mesh-local marker through the given ViewInfo to viewport pixels. Returns
	// false if the marker is behind the camera, off-screen, occluded by other mesh
	// geometry, or sitting on a surface that has rotated to nearly edge-on / backfacing
	// (front-facing dot below ~0.15). The pixel returned is in the full viewport (caller
	// applies any trim/downsample affine on top).
	bool ProjectMarkerToPixel(
		const FCTMeshSegmentMarker& Marker,
		const FDynamicMesh3& Mesh,
		const FDynamicMeshAABBTree3& AABBTree,
		const FTransformSRT3d& ActorToWorld,
		const GS::FViewProjectionInfo& ViewInfo,
		FVector2f& OutPx)
	{
		// Front-facing: dot of triangle normal with direction-to-camera, both in mesh-
		// local space. Same threshold for both draw and segment so what the user sees
		// matches what SAM will see.
		constexpr double FrontFacingDotThreshold = 0.15;	// ~81° off direct-facing
		constexpr double Epsilon = 0.01;

		const FVector3d CamWorld((FVector)ViewInfo.ViewMatrices.GetViewOrigin());
		const FVector3d CamLocal = ActorToWorld.InverseTransformPosition(CamWorld);

		const FVector3d ToCam = CamLocal - Marker.LocalPos;
		const double Dist = ToCam.Length();
		if (Dist < Epsilon * 2.0) return false;
		const FVector3d DirToCam = ToCam / Dist;
		if (Marker.LocalNormal.Dot(DirToCam) < FrontFacingDotThreshold) return false;

		// Occlusion: a normal-shift epsilon would also work but using DirToCam matches
		// what ComputeSelectionFromMasks::SampleAt does for its visibility queries.
		IMeshSpatial::FQueryOptions Q;
		Q.MaxDistance = Dist - Epsilon * 2.0;
		const FRay3d OccRay(Marker.LocalPos + Epsilon * DirToCam, DirToCam);
		const int HitTID = AABBTree.FindNearestHitTriangle(OccRay, Q);
		if (Mesh.IsTriangle(HitTID)) return false;

		const FVector3d WorldPos = ActorToWorld.TransformPosition(Marker.LocalPos);
		if (!ViewInfo.IsVisible(WorldPos)) return false;
		const FVector2d Px = ViewInfo.WorldToPixel(FVector(WorldPos));
		OutPx = FVector2f((float)Px.X, (float)Px.Y);
		return true;
	}
}


void UCTMeshSegmentTool::Setup()
{
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	// Shift+click adds a positive point, Ctrl+click adds a negative point in Bounds mode.
	// IsHitByClick consults these flags to redirect a press from drag-rect to point-add.
	DragBehavior->Modifiers.RegisterModifier(CTMeshSegment_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(CTMeshSegment_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	// Hover behavior exists solely to keep modifier state fresh — the click/drag behavior
	// only pushes modifier updates after capture has begun, which is too late for
	// IsHitByClick to route shift/ctrl presses correctly. The hover handler pushes
	// updates on every mouse-move, so by press time bShiftDown/bCtrlDown are current.
	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(CTMeshSegment_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(CTMeshSegment_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTMeshSegmentToolSettings>(this);
	AddToolPropertySource(Settings);
	Settings->RestoreProperties(this);

	// Mode change wipes any in-progress rect and cancels any in-flight segment waiting in
	// its suppression window. A live Stream session is torn down only when leaving the
	// stream family entirely — Auto ↔ Manual transitions keep the session alive so the
	// user can toggle propagation control without redoing the seed-box.
	Settings->WatchProperty(Settings->MainMode, [this](ECTMeshSegmentMode NewMode) {
		bHaveRect = false;
		bIsDrawingRect = false;
		// Markers persist across mode changes — they're owned by the user across the
		// whole tool session, not bound to whichever mode happens to be active.
		AbortPendingCapture();
		if (!IsAnyStreamMode(NewMode) && StreamSessionId != InvalidSam3SessionId) {
			OnStreamDone();
		}
	});

	// Toggle the debug capture-plane visibility immediately when the user flips the
	// setting (no need to re-capture). Only show if we actually have captured data.
	Settings->WatchProperty(Settings->bShowCapturePlane, [this](bool bShow) {
		if (CapturedQuadMesh) {
			CapturedQuadMesh->SetVisible(bShow && CapturedFinalW > 0);
		}
	});

	FSoftObjectPath MatPath(TEXT("/Game/CotanContent/M_MaskedStamp_BaseColor.M_MaskedStamp_BaseColor"));
	CapturedSourceMaterial = Cast<UMaterialInterface>(MatPath.TryLoad());

	// Adopt any pre-existing selection on the SO as the tool's starting state, and make
	// sure the SO is set up to render it. EnableElementSelection is idempotent.
	// InitialSceneSelection is kept for Shutdown, which resets the SO back to this
	// pre-tool state before emitting the final scene-level selection edit.
	if (TargetMeshSO) {
		TargetMeshSO->EnableElementSelection();
		TargetMeshSO->GetSelectedTriangles(InitialSceneSelection);
		SelectedTriangles.Reserve(InitialSceneSelection.Num());
		for (int TID : InitialSceneSelection) SelectedTriangles.Add(TID);

		// Pre-size the per-vertex / per-edge / per-triangle working buffers used by
		// ComputeSelectionFromMasks. This tool doesn't modify the mesh, so MaxID values
		// are fixed for the tool's lifetime and one-time sizing is enough.
		TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
			VertexSamples.SetNumZeroed(Mesh.MaxVertexID());
			EdgeSamples.SetNumZeroed(Mesh.MaxEdgeID());
			SelectFlags.SetNumZeroed(Mesh.MaxTriangleID());
		});
	}
}


void UCTMeshSegmentTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings) {
		Settings->SaveProperties(this);
	}

	if (USam3CppSubsystem* Sub = USam3CppSubsystem::Get()) {
		if (StreamSessionId != InvalidSam3SessionId) {
			Sub->CloseSession(StreamSessionId);
		}
		// Tell the worker to drop the cached model once everything we just
		// queued has drained — frees VRAM when the tool exits.
		Sub->UnloadModel();
	}
	StreamSessionId = InvalidSam3SessionId;
	bStreamSessionActive = false;

	// Propagate the tool's selection back out as a real scene-level selection edit.
	// During the tool we used the SO's element selection as a per-frame visualizer for
	// SelectedTriangles (see SyncSelectionToSO) — those direct mutations never went on
	// the undo stack. Reset the SO to its pre-tool selection state first so the
	// ApplySelectionEdit below records a clean "pre-tool → final" diff. On Cancel we
	// skip the emit; the reset alone leaves the scene in its pre-tool state.
	if (TargetMeshSO) {
		TSet<int> FinalSelection = MoveTemp(SelectedTriangles);
		TargetMeshSO->ClearCurrentElementSelection();
		if (InitialSceneSelection.Num() > 0) {
			TargetMeshSO->UpdateElementSelection(InitialSceneSelection, /*bRemove=*/false);
		}
		// Skip the emit if the selection didn't actually change — ApplySelectionEdit
		// would otherwise record an empty diff (or a noisy clear+re-add for the
		// equal-but-nonempty case) onto the undo stack.
		auto SelectionEqualsInitial = [&]() {
			if (FinalSelection.Num() != InitialSceneSelection.Num()) return false;
			for (int TID : InitialSceneSelection) {
				if (!FinalSelection.Contains(TID)) return false;
			}
			return true;
		};
		const bool bAccept = (ShutdownType == EToolShutdownType::Accept
			|| ShutdownType == EToolShutdownType::Completed);
		if (bAccept && !SelectionEqualsInitial()) {
			GS::ApplySelectionEdit(TargetMeshSO, FinalSelection,
				GS::EMeshSelectionEditMode::Replace,
				LOCTEXT("MeshSegmentSelection", "Mesh Segment Selection"));
		}
	}

	if (CapturedQuadMesh) {
		CapturedQuadMesh->ClearOverrideRenderMaterial();
		CapturedQuadMesh->Disconnect();
		CapturedQuadMesh = nullptr;
	}
	CapturedMID = nullptr;
	CapturedTexture = nullptr;
	CapturedSourceMaterial = nullptr;

	UInteractiveTool::Shutdown(ShutdownType);
}


void UCTMeshSegmentTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	if (RenderAPI) {
		CameraState = RenderAPI->GetCameraState();
		LastViewInfo.Initialize(RenderAPI);
		bHaveCameraState = true;
	}

	// Keep the debug capture plane glued to the camera every frame so it doesn't drift
	// off-screen as the user navigates. Suppressed during a deferred-capture window —
	// the plane is hidden then anyway (BeginSuppressedCapture / EnableAfterCapture), so
	// retargeting it here would just be wasted work.
	if (CapturedQuadMesh && Settings && Settings->bShowCapturePlane
		&& !IsStreamCaptureSuppressingDrawing())
	{
		UpdateCapturedQuadTransform();
	}

	// StreamAuto view-change driver. Every frame, if a session is active and we're not
	// currently waiting on a PropagateFrame result, check the angle between the camera
	// Forward at the last successful capture and the current Forward. >20° → submit the
	// next frame to the tracker. StreamManual skips this entirely — the user drives
	// PropagateFrame submissions explicitly via the "Add Capture" button.
	if (Settings && Settings->MainMode == ECTMeshSegmentMode::StreamAuto
		&& bStreamSessionActive && !bStreamPropagating && bHaveCameraState
		&& StreamSessionId != InvalidSam3SessionId)
	{
		USam3CppSubsystem* Sub = USam3CppSubsystem::Get();
		const FVector Now = CameraState.Forward().GetSafeNormal();
		const FVector Then = StreamLastCaptureForward.GetSafeNormal();
		const double Dot = FMath::Clamp(FVector::DotProduct(Now, Then), -1.0, 1.0);
		const double AngleDeg = FMath::RadiansToDegrees(FMath::Acos(Dot));
		if (AngleDeg > 20.0 && Sub && Sub->IsSessionValid(StreamSessionId)) {
			RequestStreamPropagate();
		}
	}

}


void UCTMeshSegmentTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
	if (!Settings || !Canvas) return;
	const bool bIsStream = IsAnyStreamMode(Settings->MainMode);
	const bool bIsBounds = (Settings->MainMode == ECTMeshSegmentMode::Bounds);
	const bool bHasMarkers = (PositiveMarkers.Num() > 0 || NegativeMarkers.Num() > 0);
	if (!bIsStream && !bIsBounds && !bHasMarkers) return;
	// Suppress all stream-mode HUD overlays while a deferred capture is pending — the
	// captured back buffer must be clean of the framing guide and seed-rect.
	if (IsStreamCaptureSuppressingDrawing()) return;
	FRenderTarget* RT = Canvas->GetRenderTarget();
	if (!RT) return;
	const FIntPoint ViewPx = RT->GetSizeXY();
	if (ViewPx.X <= 0 || ViewPx.Y <= 0) return;

	const float DPI = Canvas->GetDPIScale();
	auto DrawLine = [&](FVector2D A, FVector2D B, const FLinearColor& C, float Thickness) {
		FCanvasLineItem Line(A / (double)DPI, B / (double)DPI);
		Line.SetColor(C);
		Line.LineThickness = Thickness;
		Canvas->DrawItem(Line);
	};

	// Framing-guide square — only in Stream mode, where the cropped region is what
	// actually gets fed to the tracker. Bounds mode segments the full viewport.
	if (bIsStream)
	{
		FIntRect Frame;
		if (ComputeFramingRect(ViewPx.X, ViewPx.Y, Frame))
		{
			const FLinearColor GuideColor(0.3f, 0.7f, 1.0f, 1.0f);
			const FVector2D TL((double)Frame.Min.X, (double)Frame.Min.Y);
			const FVector2D TR((double)Frame.Max.X, (double)Frame.Min.Y);
			const FVector2D BR((double)Frame.Max.X, (double)Frame.Max.Y);
			const FVector2D BL((double)Frame.Min.X, (double)Frame.Max.Y);
			DrawLine(TL, TR, GuideColor, 1.0f);
			DrawLine(TR, BR, GuideColor, 1.0f);
			DrawLine(BR, BL, GuideColor, 1.0f);
			DrawLine(BL, TL, GuideColor, 1.0f);
		}
	}

	// Once a Stream session is live AND the user has rotated, the seed-rect (in viewport
	// coords from the initial capture) no longer points at the tracked object — hide it.
	bool bDrawRect = (bIsDrawingRect || bHaveRect);
	if (bIsStream && bDrawRect && bStreamSessionActive && bHaveCameraState) {
		const FVector Now = CameraState.Forward().GetSafeNormal();
		const FVector Start = StreamSessionStartForward.GetSafeNormal();
		const double Dot = FMath::Clamp(FVector::DotProduct(Now, Start), -1.0, 1.0);
		const double AngleDeg = FMath::RadiansToDegrees(FMath::Acos(Dot));
		if (AngleDeg > 1.0) bDrawRect = false;
	}

	// Positive / negative marker prompts (any mode). Each is anchored to a mesh-local
	// position and projected here through the live ViewInfo with visibility, front-
	// facing, and occlusion checks. Markers that fail any check are skipped this frame
	// but stay in the list — once the camera rotates back they reappear.
	if (TargetMeshSO && bHasMarkers)
	{
		AActor* Actor = TargetMeshSO->GetActor();
		if (Actor)
		{
			const FTransformSRT3d ActorToWorld(Actor->GetActorTransform());
			const float DotRadius = 6.f;
			const FLinearColor OutlineColor(0.f, 0.f, 0.f, 1.f);
			auto DrawDot = [&](const FVector2f& PxPos, const FLinearColor& FillColor) {
				const FVector2D Center((double)PxPos.X / (double)DPI, (double)PxPos.Y / (double)DPI);
				const FVector2D Radius((double)DotRadius / (double)DPI, (double)DotRadius / (double)DPI);
				FCanvasNGonItem Fill(Center, Radius, /*NumSides=*/16, FillColor);
				Canvas->DrawItem(Fill);
				const FVector2D CenterPx((double)PxPos.X, (double)PxPos.Y);
				const float CrossArm = DotRadius * 0.55f;
				DrawLine(CenterPx + FVector2D(-CrossArm, 0), CenterPx + FVector2D(CrossArm, 0), OutlineColor, 1.0f);
				DrawLine(CenterPx + FVector2D(0, -CrossArm), CenterPx + FVector2D(0, CrossArm), OutlineColor, 1.0f);
			};
			TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& AABBTree) {
				FVector2f PxOut;
				for (const FCTMeshSegmentMarker& M : PositiveMarkers) {
					if (ProjectMarkerToPixel(M, Mesh, AABBTree, ActorToWorld, LastViewInfo, PxOut))
						DrawDot(PxOut, FLinearColor(0.1f, 0.85f, 0.1f, 1.f));
				}
				for (const FCTMeshSegmentMarker& M : NegativeMarkers) {
					if (ProjectMarkerToPixel(M, Mesh, AABBTree, ActorToWorld, LastViewInfo, PxOut))
						DrawDot(PxOut, FLinearColor(0.95f, 0.15f, 0.15f, 1.f));
				}
			});
		}
	}

	// User drag-rect, drawn in screenspace pixel coords. Yellow while dragging, orange
	// once a Stream session is live, green when set but not yet acted on.
	if (bDrawRect) {
		const float MinX = FMath::Min(RectStartPx.X, RectEndPx.X);
		const float MaxX = FMath::Max(RectStartPx.X, RectEndPx.X);
		const float MinY = FMath::Min(RectStartPx.Y, RectEndPx.Y);
		const float MaxY = FMath::Max(RectStartPx.Y, RectEndPx.Y);
		FLinearColor RC = FLinearColor::Green;
		if (bIsDrawingRect) RC = FLinearColor::Yellow;
		else if (bIsStream && bStreamSessionActive) RC = FLinearColor(0.95f, 0.55f, 0.10f, 1.0f);
		const FVector2D C00(MinX, MinY), C10(MaxX, MinY), C11(MaxX, MaxY), C01(MinX, MaxY);
		DrawLine(C00, C10, RC, 2.0f);
		DrawLine(C10, C11, RC, 2.0f);
		DrawLine(C11, C01, RC, 2.0f);
		DrawLine(C01, C00, RC, 2.0f);
	}
}


void UCTMeshSegmentTool::OnTick(float DeltaTime)
{
	if (StreamCaptureFrameCounter < 0) return;

	// Execute the actual capture work on the configured tick within the suppression
	// window. By this point, the back buffer has had StreamCaptureExecuteAtFrame frames
	// of clean (tool-suppressed) rendering, so any ReadPixels inside the action runs on
	// a frame free of the rect, framing guide, selection overlay, or debug plane.
	if (StreamCaptureFrameCounter == StreamCaptureExecuteAtFrame && CapturePendingAction)
	{
		auto Action = MoveTemp(CapturePendingAction);
		CapturePendingAction = nullptr;
		Action();
	}

	StreamCaptureFrameCounter++;
	if (StreamCaptureFrameCounter >= StreamCaptureSuppressFrames) {
		StreamCaptureFrameCounter = -1;
		CapturePendingAction = nullptr;
		// Restore selection overlay and plane visibility — the ReadPixels (if any) has
		// already happened earlier in the window. Plane is re-shown only when the user's
		// debug toggle is on AND we actually have a capture to display. Skip the re-enable
		// when selection was deliberately left visible (mask-seed Stream-start path).
		if (!bCaptureKeptSelectionVisible) {
			EnableSelectionAfterCapture();
		}
		bCaptureKeptSelectionVisible = false;
		if (CapturedQuadMesh && Settings) {
			CapturedQuadMesh->SetVisible(Settings->bShowCapturePlane && CapturedFinalW > 0);
		}
	}
}


void UCTMeshSegmentTool::BeginSuppressedCapture(TFunction<void()> OnExecute, bool bKeepSelectionVisible)
{
	StreamCaptureFrameCounter = 0;
	CapturePendingAction = MoveTemp(OnExecute);
	bCaptureKeptSelectionVisible = bKeepSelectionVisible;
	// Hide selection overlay AND the debug capture plane across the suppression window.
	// The plane (if visible) sits in front of the camera at fixed distance and would
	// otherwise be what ReadPixels reads instead of the scene. Selection overlay is
	// left visible for the mask-seed Stream-start path — that path needs the orange
	// selection tint in the captured back buffer to derive an InitialMask.
	if (!bKeepSelectionVisible) {
		DisableSelectionForCapture();
	}
	if (CapturedQuadMesh) {
		CapturedQuadMesh->SetVisible(false);
	}
}


void UCTMeshSegmentTool::AbortPendingCapture()
{
	if (StreamCaptureFrameCounter < 0) return;
	StreamCaptureFrameCounter = -1;
	CapturePendingAction = nullptr;
	if (!bCaptureKeptSelectionVisible) {
		EnableSelectionAfterCapture();
	}
	bCaptureKeptSelectionVisible = false;
	if (CapturedQuadMesh && Settings) {
		CapturedQuadMesh->SetVisible(Settings->bShowCapturePlane && CapturedFinalW > 0);
	}
	// Anyone watching bSegmenting (the UI) would otherwise see "Computing…" forever.
	bSegmenting = false;
}


void UCTMeshSegmentTool::RequestStreamCapture(TFunction<void(const FImage&, const FCTStreamCaptureContext&)> OnComplete,
	bool bKeepSelectionVisible)
{
	TWeakObjectPtr<UCTMeshSegmentTool> WeakThis(this);
	BeginSuppressedCapture([WeakThis, Cb = MoveTemp(OnComplete)]() mutable {
		UCTMeshSegmentTool* T = WeakThis.Get();
		if (!T) return;
		// In game builds FViewport::ReadPixels must run inside UGameViewportClient::Draw.
		// Route through the active viewport client (implements IGSViewportCaptureProvider)
		// and chain CaptureStreamFrame into the callback — the callback fires from Draw,
		// in the same frame, with a clean back buffer (overlays have been suppressed for
		// several frames at this point).
		IGSViewportCaptureProvider* Provider = (GEngine && GEngine->GameViewport)
			? Cast<IGSViewportCaptureProvider>(GEngine->GameViewport) : nullptr;
		if (!Provider) return;

		// Restrict the GPU readback to the framing-guide square. Full-viewport ReadPixels
		// at 4K dominates per-orbit lag in stream mode; the framing rect is the only region
		// CaptureStreamFrame actually consumes, so we read just that. ComputeFramingRect
		// matches what DrawHUD draws and what CaptureStreamFrame would have re-derived.
		FViewport* Vp = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->Viewport : nullptr;
		FIntRect FramingRect;
		if (Vp) {
			const FIntPoint VPSize = Vp->GetSizeXY();
			ComputeFramingRect(VPSize.X, VPSize.Y, FramingRect);
		}

		Provider->RequestViewportCapture(
			[WeakThis, Cb = MoveTemp(Cb)]
			(const TArray<FColor>& Pixels, FIntRect ReadRect, FIntPoint ViewportSize) mutable {
				UCTMeshSegmentTool* T2 = WeakThis.Get();
				if (!T2) return;
				FImage Frame;
				FCTStreamCaptureContext Ctx;
				Ctx.ViewInfo = T2->LastViewInfo;
				const bool bOK = T2->CaptureStreamFrame(Pixels, ReadRect, ViewportSize, Frame, Ctx);
				if (bOK) Cb(Frame, Ctx);
			},
			FramingRect);
	}, bKeepSelectionVisible);
}


void UCTMeshSegmentTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}


FInputRayHit UCTMeshSegmentTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	// Claim the press as a click (vs a drag-rect) whenever a modifier is held. Markers
	// are mode-independent now — they can be added in any mode and only get consumed by
	// Bounds and Stream-init. A no-modifier press falls through to drag-rect handling.
	if (!bShiftDown && !bCtrlDown) return FInputRayHit();

	FInputRayHit Hit;
	Hit.bHit = true;
	Hit.HitDepth = 0.0;
	return Hit;
}

void UCTMeshSegmentTool::OnClicked(const FInputDeviceRay& ClickPos)
{
	if (!TargetMeshSO) return;
	AActor* Actor = TargetMeshSO->GetActor();
	if (!Actor) return;

	const FTransformSRT3d ActorToWorld(Actor->GetActorTransform());
	const FRay WorldRay = ClickPos.WorldRay;
	const FVector3d LocalOrigin = ActorToWorld.InverseTransformPosition(FVector3d(WorldRay.Origin));
	const FVector3d LocalDir = ActorToWorld.InverseTransformVector(FVector3d(WorldRay.Direction)).GetSafeNormal();
	if (LocalDir.IsNearlyZero()) return;
	const FRay3d LocalRay(LocalOrigin, LocalDir);

	FCTMeshSegmentMarker NewMarker;
	bool bHit = false;
	TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& AABBTree) {
		const int HitTID = AABBTree.FindNearestHitTriangle(LocalRay);
		if (!Mesh.IsTriangle(HitTID)) return;
		const FIntrRay3Triangle3d Intersection =
			TMeshQueries<FDynamicMesh3>::RayTriangleIntersection(Mesh, HitTID, LocalRay);
		NewMarker.LocalPos = LocalRay.PointAt(Intersection.RayParameter);
		NewMarker.LocalNormal = Mesh.GetTriNormal(HitTID);
		bHit = true;
	});
	if (!bHit) return;

	// Shift takes precedence over Ctrl if both are held — a deliberate but arbitrary
	// pick to give the user a single-bucket outcome.
	if (bShiftDown) {
		PositiveMarkers.Add(NewMarker);
	} else if (bCtrlDown) {
		NegativeMarkers.Add(NewMarker);
	}
}


FInputRayHit UCTMeshSegmentTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	if (!Settings) return FInputRayHit();
	const bool bBounds = (Settings->MainMode == ECTMeshSegmentMode::Bounds);
	const bool bStream = IsAnyStreamMode(Settings->MainMode);
	if (!bBounds && !bStream) return FInputRayHit();
	// Both modes drag directly on the viewport — no capture required up front.
	// Stream additionally locks the rect once a session is active.
	if (bStream && bStreamSessionActive) return FInputRayHit();
	if (!PressPos.bHas2D) return FInputRayHit();
	// Shift/Ctrl is always a marker-add click. IsHitByClick will already have claimed
	// the press, but the input system can still consult this path — refuse it here so
	// a stray modifier-press never starts a rect drag in either Bounds or Stream mode.
	if (bShiftDown || bCtrlDown) return FInputRayHit();

	FInputRayHit Hit;
	Hit.bHit = true;
	Hit.HitDepth = 0.0;
	return Hit;
}

void UCTMeshSegmentTool::OnClickPress(const FInputDeviceRay& PressPos)
{
	if (!Settings) return;
	const bool bBounds = (Settings->MainMode == ECTMeshSegmentMode::Bounds);
	const bool bStream = IsAnyStreamMode(Settings->MainMode);
	if (!bBounds && !bStream) return;
	if (bStream && bStreamSessionActive) return;
	if (!PressPos.bHas2D) return;
	const FVector2f Px((float)PressPos.ScreenPosition.X, (float)PressPos.ScreenPosition.Y);
	RectStartPx = Px;
	RectEndPx = Px;
	bIsDrawingRect = true;
	bHaveRect = false;
}

void UCTMeshSegmentTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
	if (!bIsDrawingRect || !Settings) return;
	if (DragPos.bHas2D) {
		RectEndPx = FVector2f((float)DragPos.ScreenPosition.X, (float)DragPos.ScreenPosition.Y);
	}
}

void UCTMeshSegmentTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
	if (!bIsDrawingRect || !Settings) return;
	if (ReleasePos.bHas2D) {
		RectEndPx = FVector2f((float)ReleasePos.ScreenPosition.X, (float)ReleasePos.ScreenPosition.Y);
	}
	bIsDrawingRect = false;
	// A near-zero-area drag is treated as not having drawn anything (the user click-released
	// without moving). 1 pixel is an arbitrary threshold but matches the click vs. drag
	// behavior that GSClickOrDragInputBehavior already uses upstream.
	const float DX = FMath::Abs(RectEndPx.X - RectStartPx.X);
	const float DY = FMath::Abs(RectEndPx.Y - RectStartPx.Y);
	bHaveRect = (DX >= 1.0f && DY >= 1.0f);
}

void UCTMeshSegmentTool::OnTerminateDragSequence()
{
	bIsDrawingRect = false;
}

void UCTMeshSegmentTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == CTMeshSegment_ShiftModifier) {
		bShiftDown = bIsOn;
	} else if (ModifierID == CTMeshSegment_CtrlModifier) {
		bCtrlDown = bIsOn;
	}
}


bool UCTMeshSegmentTool::ComputeMeshCropRect(int FullW, int FullH,
	int& OutMinX, int& OutMinY, int& OutMaxX, int& OutMaxY) const
{
	if (!TargetMeshSO || !bHaveCameraState) return false;
	AActor* Actor = TargetMeshSO->GetActor();
	if (!Actor) return false;

	const FTransformSRT3d ActorToWorld(Actor->GetActorTransform());
	const FVector CamPos = CameraState.Position;
	const FVector CamFwd = CameraState.Forward().GetSafeNormal();

	double MinX = +DBL_MAX, MinY = +DBL_MAX;
	double MaxX = -DBL_MAX, MaxY = -DBL_MAX;
	int NumProjected = 0;

	TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		for (int VID : Mesh.VertexIndicesItr()) {
			const FVector3d WorldPos = ActorToWorld.TransformPosition(Mesh.GetVertex(VID));
			// Skip points at or behind the camera plane — WorldToPixel returns garbage
			// (sign-flipped) for negative-W projections, which would corrupt the AABB.
			if (FVector::DotProduct((FVector)WorldPos - CamPos, CamFwd) <= 0.0) continue;
			const FVector2d Px = LastViewInfo.WorldToPixel((FVector)WorldPos);
			MinX = FMath::Min(MinX, Px.X);
			MinY = FMath::Min(MinY, Px.Y);
			MaxX = FMath::Max(MaxX, Px.X);
			MaxY = FMath::Max(MaxY, Px.Y);
			++NumProjected;
		}
	});

	if (NumProjected == 0) return false;

	// Bounds mode: union with the user's drag-rect so the SAM seed box always lives
	// inside the captured image after the same affine maps it into capture-space.
	if (Settings && Settings->MainMode == ECTMeshSegmentMode::Bounds && bHaveRect) {
		const double UMinX = FMath::Min((double)RectStartPx.X, (double)RectEndPx.X);
		const double UMinY = FMath::Min((double)RectStartPx.Y, (double)RectEndPx.Y);
		const double UMaxX = FMath::Max((double)RectStartPx.X, (double)RectEndPx.X);
		const double UMaxY = FMath::Max((double)RectStartPx.Y, (double)RectEndPx.Y);
		MinX = FMath::Min(MinX, UMinX);
		MinY = FMath::Min(MinY, UMinY);
		MaxX = FMath::Max(MaxX, UMaxX);
		MaxY = FMath::Max(MaxY, UMaxY);
	}

	// Expand by 10% of the bbox size in each axis, with a 32-pixel floor — gives SAM
	// some context around the silhouette and absorbs marker-projection slop.
	const double ExpandX = FMath::Max(32.0, 0.10 * (MaxX - MinX));
	const double ExpandY = FMath::Max(32.0, 0.10 * (MaxY - MinY));
	MinX -= ExpandX; MaxX += ExpandX;
	MinY -= ExpandY; MaxY += ExpandY;

	// Clamp to the full viewport rect, integer-snap outward.
	OutMinX = FMath::Clamp((int)FMath::FloorToInt(MinX), 0, FullW);
	OutMinY = FMath::Clamp((int)FMath::FloorToInt(MinY), 0, FullH);
	OutMaxX = FMath::Clamp((int)FMath::CeilToInt(MaxX),  0, FullW);
	OutMaxY = FMath::Clamp((int)FMath::CeilToInt(MaxY),  0, FullH);

	// Reject degenerate rects (too small to be a useful capture). Caller falls back.
	if (OutMaxX - OutMinX < 4 || OutMaxY - OutMinY < 4) return false;
	return true;
}


bool UCTMeshSegmentTool::OnCapture(const TArray<FColor>& Pixels, FIntPoint ViewportSize)
{
	if (!bHaveCameraState) return false;
	const int W = ViewportSize.X;
	const int H = ViewportSize.Y;
	if (W <= 0 || H <= 0) return false;

	// Caller (BeginSuppressedCapture → IGSViewportCaptureProvider::RequestViewportCapture)
	// has already hidden the selection overlay and any debug plane several frames ago, so
	// the back buffer that produced these pixels is clean.
	if (Pixels.Num() < W * H) return false;

	// Crop to (mesh projected bounds + margin), intersected with the viewport, so SAM
	// only sees the region of the screen the target mesh actually occupies. Cuts the
	// captured-image area (and thus model input cost) significantly when the mesh
	// covers a small portion of the viewport. Falls back to a full-viewport capture
	// if projection fails (mesh missing, behind camera, etc.).
	int CropMinX = 0, CropMinY = 0, CropMaxX = W, CropMaxY = H;
	if (!ComputeMeshCropRect(W, H, CropMinX, CropMinY, CropMaxX, CropMaxY)) {
		CropMinX = 0; CropMinY = 0; CropMaxX = W; CropMaxY = H;
	}

	const int K = (Settings) ? (int)Settings->Downsample : 1;
	// Shrink the crop to make each dimension divisible by 4 (and by K for downsampling).
	// Round toward the top-left corner — preserves CropMinX/Y, trims off the bottom-right
	// edge as needed. 4 covers both the existing "divisible by 4" constraint (for the
	// K=4 downsample path) and the K=1,2 paths (which are also divisors of 4).
	int W_crop = CropMaxX - CropMinX;
	int H_crop = CropMaxY - CropMinY;
	W_crop -= (W_crop % 4);
	H_crop -= (H_crop % 4);
	CropMaxX = CropMinX + W_crop;
	CropMaxY = CropMinY + H_crop;

	const int LeftTrim = CropMinX;
	const int TopTrim = CropMinY;
	const int RightTrim = W - CropMaxX;
	const int BottomTrim = H - CropMaxY;
	const int W_trim = W_crop;
	const int H_trim = H_crop;

	const int W_final = W_trim / K;
	const int H_final = H_trim / K;
	if (W_final <= 0 || H_final <= 0) return false;

	CapturedFullW = W;
	CapturedFullH = H;
	CapturedFinalW = W_final;
	CapturedFinalH = H_final;
	CapturedLeftTrim = LeftTrim;
	CapturedTopTrim = TopTrim;
	CapturedDownsampleK = K;
	CapturedViewInfo = LastViewInfo;

	// Store on the tool (BGRA8 / sRGB matches FViewport::ReadPixels). OnSegment mutates this in-place.
	CapturedImage.Init(W_final, H_final, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	FColor* DstPx = (FColor*)CapturedImage.RawData.GetData();
	const FColor* SrcPx = Pixels.GetData();

	if (K == 1) {
		for (int y = 0; y < H_final; ++y) {
			const FColor* SrcRow = SrcPx + (y + TopTrim) * W + LeftTrim;
			FMemory::Memcpy(DstPx + y * W_final, SrcRow, (int64)W_final * sizeof(FColor));
		}
	} else {
		// Box-average each K×K source block. Cheap and good enough for a debug viewer;
		// not gamma-aware, but our backbuffer copy is already display-encoded sRGB.
		const int Sq = K * K;
		for (int y = 0; y < H_final; ++y) {
			for (int x = 0; x < W_final; ++x) {
				int R = 0, G = 0, B = 0;
				for (int dy = 0; dy < K; ++dy) {
					const FColor* SrcRow = SrcPx + (TopTrim + y * K + dy) * W + (LeftTrim + x * K);
					for (int dx = 0; dx < K; ++dx) {
						R += SrcRow[dx].R;
						G += SrcRow[dx].G;
						B += SrcRow[dx].B;
					}
				}
				DstPx[y * W_final + x] = FColor((uint8)(R / Sq), (uint8)(G / Sq), (uint8)(B / Sq), 255);
			}
		}
	}

	// captured alpha is always 0 from ReadPixels — force it to opaque.
	if (K == 1) {
		const int Count = W_final * H_final;
		for (int i = 0; i < Count; ++i)
			DstPx[i].A = 255;
	}

	// Keep an untinted copy so successive Segment runs reset from a clean image.
	OriginalCapturedImage = CapturedImage;

	// Upload to a fresh transient texture (sized to the final, post-downsample dims).
	UTexture2D* NewTexture = UTexture2D::CreateTransient(W_final, H_final, PF_B8G8R8A8);
	if (!NewTexture) return false;
	NewTexture->SRGB = 1;
	NewTexture->Filter = TF_Bilinear;
	NewTexture->AddressX = TA_Clamp;
	NewTexture->AddressY = TA_Clamp;
	NewTexture->NeverStream = true;

	FTexture2DMipMap& Mip = NewTexture->GetPlatformData()->Mips[0];
	if (FColor* Dst = (FColor*)Mip.BulkData.Lock(LOCK_READ_WRITE)) {
		FMemory::Memcpy(Dst, CapturedImage.RawData.GetData(), (int64)W_final * (int64)H_final * sizeof(FColor));
	}
	Mip.BulkData.Unlock();
	NewTexture->UpdateResource();
	CapturedTexture = NewTexture;

	// (Re)build MID and bind the new texture.
	if (CapturedSourceMaterial) {
		CapturedMID = UMaterialInstanceDynamic::Create(CapturedSourceMaterial, this);
		if (CapturedMID) {
			CapturedMID->SetTextureParameterValue(TEXT("BaseColor"), CapturedTexture);
		}
	}

	// Build the quad sized so it exactly covers the camera frustum at CapturedQuadDistance
	// (a small constant near the near clip plane — see UpdateCapturedQuadTransform). The
	// quad's apparent screen size is invariant under this distance, but the mesh's local
	// extents are baked relative to it, so the same constant must be used when placing
	// the transform each frame.
	const double Distance = CapturedQuadDistance;
	const double FOVDeg = (CameraState.HorizontalFOVDegrees > 0.0)
		? CameraState.HorizontalFOVDegrees : 90.0;
	const double AspectRatio = (double)W / (double)H;
	const double HalfWidthFull = Distance * FMath::Tan(FMath::DegreesToRadians(FOVDeg * 0.5));
	const double HalfHeightFull = HalfWidthFull / AspectRatio;

	// Trimmed region maps to a sub-rect of the full frustum. Half-extents scale by
	// the trim ratio; center shifts when the trim is asymmetric (odd remainder).
	const double HalfWidth = HalfWidthFull * (double)W_trim / (double)W;
	const double HalfHeight = HalfHeightFull * (double)H_trim / (double)H;
	// Pixel +Y is downward; local +Y is up — hence the sign flip on the Y shift.
	const double ShiftX = (double)(LeftTrim - RightTrim) * HalfWidthFull / (double)W;
	const double ShiftY = -(double)(TopTrim - BottomTrim) * HalfHeightFull / (double)H;

	// Local-space quad lying in the XY plane (Z=0). Local +Z is the front-facing normal;
	// the world transform below rotates that to face the camera.
	const FVector3d V_TL(ShiftX - HalfWidth, ShiftY + HalfHeight, 0.0);
	const FVector3d V_TR(ShiftX + HalfWidth, ShiftY + HalfHeight, 0.0);
	const FVector3d V_BR(ShiftX + HalfWidth, ShiftY - HalfHeight, 0.0);
	const FVector3d V_BL(ShiftX - HalfWidth, ShiftY - HalfHeight, 0.0);

	FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	const int VID_TL = Mesh.AppendVertex(V_TL);
	const int VID_TR = Mesh.AppendVertex(V_TR);
	const int VID_BR = Mesh.AppendVertex(V_BR);
	const int VID_BL = Mesh.AppendVertex(V_BL);
	// Winding chosen so the face normal is local +Z.
	const int TID0 = Mesh.AppendTriangle(VID_TL, VID_BL, VID_BR);
	const int TID1 = Mesh.AppendTriangle(VID_TL, VID_BR, VID_TR);

	if (FDynamicMeshUVOverlay* UVOverlay = Mesh.Attributes()->PrimaryUV()) {
		const int UV_TL = UVOverlay->AppendElement(FVector2f(0.f, 0.f));
		const int UV_TR = UVOverlay->AppendElement(FVector2f(1.f, 0.f));
		const int UV_BR = UVOverlay->AppendElement(FVector2f(1.f, 1.f));
		const int UV_BL = UVOverlay->AppendElement(FVector2f(0.f, 1.f));
		UVOverlay->SetTriangle(TID0, FIndex3i(UV_TL, UV_BL, UV_BR));
		UVOverlay->SetTriangle(TID1, FIndex3i(UV_TL, UV_BR, UV_TR));
	}

	if (FDynamicMeshNormalOverlay* NormalOverlay = Mesh.Attributes()->PrimaryNormals()) {
		const FVector3f N(0.f, 0.f, 1.f);
		const int N_TL = NormalOverlay->AppendElement(N);
		const int N_TR = NormalOverlay->AppendElement(N);
		const int N_BR = NormalOverlay->AppendElement(N);
		const int N_BL = NormalOverlay->AppendElement(N);
		NormalOverlay->SetTriangle(TID0, FIndex3i(N_TL, N_BL, N_BR));
		NormalOverlay->SetTriangle(TID1, FIndex3i(N_TL, N_BR, N_TR));
	}

	if (!CapturedQuadMesh) {
		CapturedQuadMesh = NewObject<UPreviewMesh>(this);
		CapturedQuadMesh->CreateInWorld(TargetWorld, FTransform::Identity);
		GS::ConfigurePreviewMeshForToolSystem(CapturedQuadMesh, false);
	}
	CapturedQuadMesh->UpdatePreview(MoveTemp(Mesh));
	if (CapturedMID) {
		CapturedQuadMesh->SetOverrideRenderMaterial(CapturedMID);
	}
	UpdateCapturedQuadTransform();
	// Plane is debug-only — visible only when the user opts in via the setting. (The
	// suppress-window end will re-set this too; both calls are idempotent.)
	CapturedQuadMesh->SetVisible(Settings && Settings->bShowCapturePlane);

	return true;
}


// Small constant Distance for placing the debug capture plane in front of the camera.
// Just past UE's default near clip plane (GNearClippingPlane ~10) so the quad isn't
// clipped. The quad's apparent screen size is invariant under this value — what
// matters is that OnCapture's mesh-extent computation and UpdateCapturedQuadTransform
// agree on it.
const double UCTMeshSegmentTool::CapturedQuadDistance = 20.0;


void UCTMeshSegmentTool::UpdateCapturedQuadTransform()
{
	if (!CapturedQuadMesh || !bHaveCameraState) return;

	// Orient local X→camera Right, local Y→camera Up, local Z→camera Forward — matches
	// the quad's local-space construction in OnCapture (face normal is local +Z, which
	// the camera looks along, so the textured side faces the camera).
	const FVector Forward = CameraState.Forward();
	const FVector Right = CameraState.Right();
	const FVector Up = CameraState.Up();
	const FVector Position = CameraState.Position;
	const FMatrix RotMat(Right, Up, Forward, FVector::ZeroVector);
	const FTransform Xform(RotMat.ToQuat(), Position + CapturedQuadDistance * Forward);
	CapturedQuadMesh->SetTransform(Xform);
}


void UCTMeshSegmentTool::OnSegment()        { BeginSegmentRequest(ECTSegmentEditMode::Replace); }
void UCTMeshSegmentTool::OnSegmentAdd()      { BeginSegmentRequest(ECTSegmentEditMode::Add); }
void UCTMeshSegmentTool::OnSegmentSubtract() { BeginSegmentRequest(ECTSegmentEditMode::Subtract); }


void UCTMeshSegmentTool::BeginSegmentRequest(ECTSegmentEditMode Mode)
{
	if (Settings == nullptr) return;
	if (bSegmenting) return;

	// Add / Subtract require an existing selection to modify. Replace doesn't (it overwrites).
	if (Mode != ECTSegmentEditMode::Replace && SelectedTriangles.Num() == 0) return;

	PendingEditMode = Mode;

	USam3CppSubsystem* Sub = USam3CppSubsystem::Get();
	if (!Sub || Sub->IsBusy()) return;

	// Validate mode-specific prerequisites against the user's current input BEFORE
	// starting the suppression window. Bounds needs a drag-rect; Prompt needs text.
	if (Settings->MainMode == ECTMeshSegmentMode::Bounds && !bHaveRect) return;
	if (Settings->MainMode == ECTMeshSegmentMode::Prompt && Settings->Prompt.IsEmpty()) return;

	// Snapshot the viewport-space rect — frozen at click time so the user's pointer
	// movement during the suppression window can't drag the box out from under us.
	const float RectMinX_vp = FMath::Min(RectStartPx.X, RectEndPx.X);
	const float RectMaxX_vp = FMath::Max(RectStartPx.X, RectEndPx.X);
	const float RectMinY_vp = FMath::Min(RectStartPx.Y, RectEndPx.Y);
	const float RectMaxY_vp = FMath::Max(RectStartPx.Y, RectEndPx.Y);

	// Snapshot the markers at the same instant for the same reason — the user could
	// shift+click again during the suppression window.
	const TArray<FCTMeshSegmentMarker> PositiveSnapshot = PositiveMarkers;
	const TArray<FCTMeshSegmentMarker> NegativeSnapshot = NegativeMarkers;

	// Mark the tool busy immediately so the UI shows "Computing…" through the
	// suppression window (~5 frames) and the button can't be re-clicked.
	bSegmenting = true;

	TWeakObjectPtr<UCTMeshSegmentTool> WeakThis(this);
	BeginSuppressedCapture([WeakThis, RectMinX_vp, RectMaxX_vp, RectMinY_vp, RectMaxY_vp,
		PositiveSnapshot, NegativeSnapshot]() {
		UCTMeshSegmentTool* T = WeakThis.Get();
		if (!T) return;
		if (!T->Settings) { T->bSegmenting = false; return; }
		USam3CppSubsystem* SubLocal = USam3CppSubsystem::Get();
		if (!SubLocal) { T->bSegmenting = false; return; }

		// In game builds FViewport::ReadPixels must run inside UGameViewportClient::Draw.
		// Queue the capture through the active viewport client (implements
		// IGSViewportCaptureProvider) — the callback fires from Draw on the same frame,
		// with a clean back buffer (selection overlay + debug plane have been hidden for
		// several frames at this point).
		IGSViewportCaptureProvider* Provider = (GEngine && GEngine->GameViewport)
			? Cast<IGSViewportCaptureProvider>(GEngine->GameViewport) : nullptr;
		if (!Provider) { T->bSegmenting = false; return; }

		// Segment path reads the full viewport (OnCapture computes its own mesh-projected
		// crop after the fact). Default empty ReadRect → no sub-rect restriction.
		Provider->RequestViewportCapture(
			[WeakThis, RectMinX_vp, RectMaxX_vp, RectMinY_vp, RectMaxY_vp,
			 PositiveSnapshot, NegativeSnapshot]
			(const TArray<FColor>& Pixels, FIntRect /*ReadRect*/, FIntPoint ViewportSize) {
			UCTMeshSegmentTool* T = WeakThis.Get();
			if (!T) return;
			if (!T->Settings) { T->bSegmenting = false; return; }
			USam3CppSubsystem* SubLocal = USam3CppSubsystem::Get();
			if (!SubLocal) { T->bSegmenting = false; return; }

			if (!T->OnCapture(Pixels, ViewportSize)) { T->bSegmenting = false; return; }
		if (T->OriginalCapturedImage.SizeX <= 0 || T->OriginalCapturedImage.SizeY <= 0) {
			T->bSegmenting = false;
			return;
		}

		FSam3SegmentOptions Options;
		if (T->Settings->MainMode == ECTMeshSegmentMode::Bounds) {
			// Map viewport-pixel rect → captured-image pixel coords using the trim/down-
			// sample affine that OnCapture just recorded. Clamp into image bounds so a
			// drag that ran past the captured edge still gives SAM a valid box.
			const float InvK = 1.0f / (float)T->CapturedDownsampleK;
			const float CapMinX = FMath::Clamp((RectMinX_vp - (float)T->CapturedLeftTrim) * InvK,
				0.f, (float)T->CapturedFinalW);
			const float CapMaxX = FMath::Clamp((RectMaxX_vp - (float)T->CapturedLeftTrim) * InvK,
				0.f, (float)T->CapturedFinalW);
			const float CapMinY = FMath::Clamp((RectMinY_vp - (float)T->CapturedTopTrim) * InvK,
				0.f, (float)T->CapturedFinalH);
			const float CapMaxY = FMath::Clamp((RectMaxY_vp - (float)T->CapturedTopTrim) * InvK,
				0.f, (float)T->CapturedFinalH);
			if ((CapMaxX - CapMinX) < 2.f || (CapMaxY - CapMinY) < 2.f) {
				T->bSegmenting = false;
				return;
			}
			Options.Model = ESam3Model::SAM3_Visual;
			Options.PromptMode = ESam3PromptMode::PVS;
			Options.bUseBox = true;
			Options.Box = FBox2f(FVector2f(CapMinX, CapMinY), FVector2f(CapMaxX, CapMaxY));
			Options.bMultimask = false;

			// Project each mesh-anchored marker through the captured-frame ViewInfo with
			// visibility/front-facing/occlusion checks, then run the resulting viewport
			// pixel through the same trim/downsample affine the box uses. Markers that
			// fail visibility (e.g. on the back side of the model from this view) are
			// silently dropped — SAM only sees the ones that would actually be visible
			// in the captured image.
			AActor* Actor = T->TargetMeshSO ? T->TargetMeshSO->GetActor() : nullptr;
			if (Actor)
			{
				const FTransformSRT3d ActorToWorld(Actor->GetActorTransform());
				auto MapMarker = [&](const FCTMeshSegmentMarker& M, FVector2f& Out) -> bool
				{
					FVector2f PxVp;
					bool bVisible = false;
					T->TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& AABBTree) {
						bVisible = ProjectMarkerToPixel(M, Mesh, AABBTree, ActorToWorld,
							T->CapturedViewInfo, PxVp);
					});
					if (!bVisible) return false;
					const float CapX = ((float)PxVp.X - (float)T->CapturedLeftTrim) * InvK;
					const float CapY = ((float)PxVp.Y - (float)T->CapturedTopTrim) * InvK;
					if (CapX < 0.f || CapY < 0.f
						|| CapX >= (float)T->CapturedFinalW || CapY >= (float)T->CapturedFinalH)
						return false;
					Out = FVector2f(CapX, CapY);
					return true;
				};
				Options.PositivePoints.Reserve(PositiveSnapshot.Num());
				for (const FCTMeshSegmentMarker& M : PositiveSnapshot) {
					FVector2f Mapped;
					if (MapMarker(M, Mapped)) Options.PositivePoints.Add(Mapped);
				}
				Options.NegativePoints.Reserve(NegativeSnapshot.Num());
				for (const FCTMeshSegmentMarker& M : NegativeSnapshot) {
					FVector2f Mapped;
					if (MapMarker(M, Mapped)) Options.NegativePoints.Add(Mapped);
				}
			}
		} else {
			Options.Model = ESam3Model::SAM3_Full;
			Options.PromptMode = ESam3PromptMode::PCS;
			Options.TextPrompt = T->Settings->Prompt;
			Options.bMultimask = true;
			Options.ScoreThreshold = T->Settings->MinConfidence;
		}

		SubLocal->RequestSegment(T->OriginalCapturedImage, Options,
			[WeakThis](bool bSuccess, const FSam3SegmentResult& Result) {
				UCTMeshSegmentTool* T2 = WeakThis.Get();
				if (!T2) return;
				T2->bSegmenting = false;
				T2->Masks.Reset();
				// Record counts for ToolUI display before the early-out so the UI can show
				// e.g. "0 masks (3 filtered)" — informative when low-confidence detections
				// existed but were dropped by the user's MinConfidence threshold.
				if (bSuccess) {
					T2->LastSegmentKeptMaskCount = Result.Masks.Num();
					T2->LastSegmentFilteredMaskCount = Result.NumFilteredByScore;
				}
				if (!bSuccess || Result.Masks.Num() == 0) return;

				// Reset to the untinted original before tinting so successive runs don't stack.
				T2->CapturedImage = T2->OriginalCapturedImage;
				FColor* Px = (FColor*)T2->CapturedImage.RawData.GetData();
				const int FullW = T2->OriginalCapturedImage.SizeX;
				const int FullH = T2->OriginalCapturedImage.SizeY;

				for (const FSam3Mask& Mask : Result.Masks) {
					if (Mask.Width != FullW || Mask.Height != FullH) continue;

					FCTMeshSegmentMask& Stored = T2->Masks.AddDefaulted_GetRef();
					Stored.Image = Mask.ToImage();
					Stored.Score = Mask.DetectionScore;

					const uint8* M = Mask.MaskBytes.GetData();
					const int Count = Mask.Width * Mask.Height;
					for (int i = 0; i < Count; ++i) {
						if (M[i] != 0) {
							// 50% lerp toward solid red. Repeated application on overlapping
							// masks pushes pixels further toward saturated red — fine for now.
							Px[i].R = (uint8)((int)Px[i].R / 2 + 128);
							Px[i].G = (uint8)((int)Px[i].G / 2);
							Px[i].B = (uint8)((int)Px[i].B / 2);
						}
					}
				}

				if (T2->CapturedTexture) {
					FTexture2DMipMap& Mip = T2->CapturedTexture->GetPlatformData()->Mips[0];
					if (FColor* Dst = (FColor*)Mip.BulkData.Lock(LOCK_READ_WRITE)) {
						FMemory::Memcpy(Dst, T2->CapturedImage.RawData.GetData(),
							(int64)FullW * (int64)FullH * sizeof(FColor));
					}
					Mip.BulkData.Unlock();
					T2->CapturedTexture->UpdateResource();
				}

				// Selection updates as part of Segment — there's no separate Select step.
				T2->OnSelectFromMask();
			});
		});
	});
}


// Bilinear sample of a Gray8 mask at sub-pixel position (PxX, PxY) where integer pixel
// centers sit at (0.5, 1.5, ...). Returns a value in [0, 1]. Out-of-bounds returns 0.
static float SampleMaskBilinear(const FImage& Mask, float PxX, float PxY)
{
	if (Mask.SizeX <= 0 || Mask.SizeY <= 0) return 0.f;
	if (Mask.RawData.Num() < Mask.SizeX * Mask.SizeY) return 0.f;
	const float Fx = FMath::Clamp(PxX - 0.5f, 0.f, (float)(Mask.SizeX - 1));
	const float Fy = FMath::Clamp(PxY - 0.5f, 0.f, (float)(Mask.SizeY - 1));
	const int X0 = (int)Fx;
	const int Y0 = (int)Fy;
	const int X1 = FMath::Min(X0 + 1, Mask.SizeX - 1);
	const int Y1 = FMath::Min(Y0 + 1, Mask.SizeY - 1);
	const float Tx = Fx - (float)X0;
	const float Ty = Fy - (float)Y0;
	const uint8* P = Mask.RawData.GetData();
	const int W = Mask.SizeX;
	const float V00 = (float)P[Y0 * W + X0] * (1.f / 255.f);
	const float V10 = (float)P[Y0 * W + X1] * (1.f / 255.f);
	const float V01 = (float)P[Y1 * W + X0] * (1.f / 255.f);
	const float V11 = (float)P[Y1 * W + X1] * (1.f / 255.f);
	return FMath::Lerp(FMath::Lerp(V00, V10, Tx), FMath::Lerp(V01, V11, Tx), Ty);
}


void UCTMeshSegmentTool::ComputeSelectionFromMasks(
	TArrayView<const FImage* const> SampleMasks,
	const GS::FViewProjectionInfo& ViewInfo,
	int LeftTrim, int TopTrim, int DownsampleK,
	int FrameW, int FrameH,
	TSet<int>& InOutSelection)
{
	// Uses member working buffers (VertexSamples/EdgeSamples/SelectFlags) without
	// synchronization — assumes the function runs on the game thread and isn't
	// re-entered. If we ever move this onto a worker, the assumption breaks and the
	// buffers need to be per-task or guarded.
	check(IsInGameThread());

	if (!TargetMeshSO) return;
	if (SampleMasks.Num() == 0) return;
	if (FrameW <= 0 || FrameH <= 0 || DownsampleK <= 0) return;

	AActor* Actor = TargetMeshSO->GetActor();
	if (!Actor) return;
	const FTransformSRT3d ActorToWorld(Actor->GetActorTransform());

	const FVector3d CamPosWorld((FVector)ViewInfo.ViewMatrices.GetViewOrigin());
	const FVector3d CamPosLocal = ActorToWorld.InverseTransformPosition(CamPosWorld);

	const double Epsilon = 0.01;	// shift along ray to escape the source triangle's plane
	const float InvK = 1.f / (float)DownsampleK;

	TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& AABBTree) {
		// SampleAt: occlusion-test a single mesh-local point against the camera, project
		// to capture-pixel coords, and return the max mask sample. Returns 0 when occluded,
		// off-frame, or behind/at the camera. Read-only against Mesh + AABBTree, so safe
		// from any worker thread inside ParallelFor.
		auto SampleAt = [&](const FVector3d& P) -> float
		{
			const FVector3d ToCam = CamPosLocal - P;
			const double Dist = ToCam.Length();
			if (Dist < Epsilon * 2.0) return 0.f;

			// Frame-bounds clip first — it's an O(1) projection + compare. The AABB
			// raycast below is orders of magnitude more expensive, so any point that
			// won't sample inside the capture frame should bail before we get there.
			const FVector3d PWorld = ActorToWorld.TransformPosition(P);
			const FVector2d FullPx = ViewInfo.WorldToPixel(FVector(PWorld));
			const float CapX = ((float)FullPx.X - (float)LeftTrim) * InvK;
			const float CapY = ((float)FullPx.Y - (float)TopTrim) * InvK;
			if (CapX < 0.f || CapY < 0.f
				|| CapX >= (float)FrameW || CapY >= (float)FrameH)
				return 0.f;

			// Mask sample before the raycast — if every mask is 0 at this pixel, no
			// occlusion check can change the outcome, so we skip the expensive AABB query.
			// Max across masks treats the segmentation as a union (PCS path) and is
			// identical to the single-mask case for Bounds / Stream modes.
			float Sample = 0.f;
			for (const FImage* M : SampleMasks)
				Sample = FMath::Max(Sample, SampleMaskBilinear(*M, CapX, CapY));
			if (Sample <= 0.f) return 0.f;

			const FVector3d Dir = ToCam / Dist;
			const FVector3d Shifted = P + Epsilon * Dir;

			IMeshSpatial::FQueryOptions Q;
			Q.MaxDistance = Dist - Epsilon * 2.0;	// stop just short of the camera

			const FRay3d LocalRay(Shifted, Dir);
			const int HitTID = AABBTree.FindNearestHitTriangle(LocalRay, Q);
			if (Mesh.IsTriangle(HitTID)) return 0.f;	// occluded

			return Sample;
		};

		// Pre-sample shared geometry once per vertex / edge. Triangles share verts (~6×)
		// and edges (2×), so the naive per-triangle 7-sample loop redoes each query many
		// times. The buffers are pre-sized in Setup() — invalid slots stay at whatever
		// they were (the per-triangle pass only reads via valid TV/TE indices, which all
		// refer to live verts/edges). No need to zero VertexSamples / EdgeSamples between
		// calls; every live index is overwritten.
		const int32 MaxVID = Mesh.MaxVertexID();
		const int32 MaxEID = Mesh.MaxEdgeID();
		const int32 MaxTID = Mesh.MaxTriangleID();

		ParallelFor(MaxVID, [&](int32 VID)
		{
			if (!Mesh.IsVertex(VID)) return;
			VertexSamples[VID] = SampleAt(Mesh.GetVertex(VID));
		});

		ParallelFor(MaxEID, [&](int32 EID)
		{
			if (!Mesh.IsEdge(EID)) return;
			const FIndex2i EV = Mesh.GetEdgeV(EID);
			const FVector3d Mid = (Mesh.GetVertex(EV.A) + Mesh.GetVertex(EV.B)) * 0.5;
			EdgeSamples[EID] = SampleAt(Mid);
		});

		// SelectFlags accumulates per-call results (one bit per triangle, set if it
		// passes the threshold). Zero before reuse — Setup sized it but didn't promise
		// the contents are clean across calls.
		FMemory::Memzero(SelectFlags.GetData(), SelectFlags.Num() * sizeof(uint8));

		ParallelFor(MaxTID, [&](int32 TID)
		{
			if (!Mesh.IsTriangle(TID)) return;

			const FIndex3i TV = Mesh.GetTriangle(TID);
			const FIndex3i TE = Mesh.GetTriEdges(TID);

			FVector3d V0, V1, V2;
			Mesh.GetTriVertices(TID, V0, V1, V2);
			const FVector3d Centroid = (V0 + V1 + V2) * (1.0 / 3.0);

			// Centroid is unique per triangle, so it's the only sample we still pay for
			// per-TID. The vert/edge contributions are O(1) array lookups now.
			const float Sum =
				VertexSamples[TV.A] + VertexSamples[TV.B] + VertexSamples[TV.C]
				+ EdgeSamples[TE.A] + EdgeSamples[TE.B] + EdgeSamples[TE.C]
				+ SampleAt(Centroid);

			if (Sum >= MaskSelectionThreshold) {
				SelectFlags[TID] = 1;
			}
		});

		// Serial fold into the (game-thread) selection set. Reserve generously since
		// most stream-mode masks select thousands of tris.
		int32 NumNew = 0;
		for (int32 TID = 0; TID < MaxTID; ++TID) NumNew += SelectFlags[TID];
		InOutSelection.Reserve(InOutSelection.Num() + NumNew);
		for (int32 TID = 0; TID < MaxTID; ++TID) {
			if (SelectFlags[TID]) InOutSelection.Add(TID);
		}
	});
}


void UCTMeshSegmentTool::OnSelectFromMask()
{
	if (Masks.Num() == 0) return;
	if (CapturedFinalW <= 0 || CapturedFinalH <= 0) return;

	// Only masks matching the captured-image dimensions are valid samplers (others come
	// from a stale capture and would project incorrectly).
	TArray<const FImage*> UsableMasks;
	UsableMasks.Reserve(Masks.Num());
	for (const FCTMeshSegmentMask& M : Masks) {
		if (M.Image.SizeX == CapturedFinalW && M.Image.SizeY == CapturedFinalH)
			UsableMasks.Add(&M.Image);
	}
	if (UsableMasks.Num() == 0) return;

	TSet<int> MaskSelection;
	ComputeSelectionFromMasks(
		MakeArrayView(UsableMasks),
		CapturedViewInfo,
		CapturedLeftTrim, CapturedTopTrim, CapturedDownsampleK,
		CapturedFinalW, CapturedFinalH,
		MaskSelection);

	if (MaskSelection.Num() == 0) {
		UE_LOG(LogTemp, Display,
			TEXT("Mask did not include any triangles - try adding a positive marker point"));
	}

	TArray<int> Before = SnapshotSelection();
	switch (PendingEditMode)
	{
		case ECTSegmentEditMode::Add:
			SelectedTriangles.Append(MaskSelection);
			break;
		case ECTSegmentEditMode::Subtract:
			for (int TID : MaskSelection) SelectedTriangles.Remove(TID);
			break;
		case ECTSegmentEditMode::Replace:
		default:
			SelectedTriangles = MoveTemp(MaskSelection);
			break;
	}
	SyncSelectionToSO();
	FText Desc;
	switch (PendingEditMode) {
		case ECTSegmentEditMode::Add:      Desc = LOCTEXT("SegmentAdd",      "Segment (Add)"); break;
		case ECTSegmentEditMode::Subtract: Desc = LOCTEXT("SegmentSubtract", "Segment (Subtract)"); break;
		case ECTSegmentEditMode::Replace:
		default:                           Desc = LOCTEXT("Segment",         "Segment"); break;
	}
	EmitSelectionChange(MoveTemp(Before), SnapshotSelection(), Desc);
}


void UCTMeshSegmentTool::ApplyStreamMaskToSelection(const FSam3Mask& Mask, const FCTStreamCaptureContext& Ctx)
{
	if (Mask.Width <= 0 || Mask.Height <= 0) return;
	// SAM's mask should be sized to the frame it was given; if it isn't we'd project to
	// the wrong pixel space, so bail rather than guess.
	if (Mask.Width != Ctx.FrameW || Mask.Height != Ctx.FrameH) return;

	const double T0 = FPlatformTime::Seconds();

	const FImage MaskImg = Mask.ToImage();
	const FImage* MaskPtr = &MaskImg;
	TArrayView<const FImage* const> Masks1(&MaskPtr, 1);

	// Append: start from the existing set so triangles selected by prior frames are
	// preserved as the camera rotates and the tracker grows the union.
	ComputeSelectionFromMasks(
		Masks1,
		Ctx.ViewInfo,
		Ctx.LeftTrim, Ctx.TopTrim, Ctx.DownsampleK,
		Ctx.FrameW, Ctx.FrameH,
		SelectedTriangles);
	const double T_Compute = FPlatformTime::Seconds();

	SyncSelectionToSO();
	const double T_Sync = FPlatformTime::Seconds();

	UE_LOG(LogTemp, Display,
		TEXT("CTMeshSegment Stream: ApplyStreamMaskToSelection total=%.3fs compute=%.3fs sync=%.3fs (%d tris selected)"),
		T_Sync - T0, T_Compute - T0, T_Sync - T_Compute, SelectedTriangles.Num());
}


void UCTMeshSegmentTool::OnClear()
{
	if (CapturedQuadMesh) {
		CapturedQuadMesh->SetVisible(false);
	}
	LastSegmentKeptMaskCount = -1;
	LastSegmentFilteredMaskCount = -1;
	// Clear wipes the *result* (selection + cached mask counts) but leaves the user's
	// inputs in place — markers, drag-rect, and prompt all persist so a second Segment
	// run is one click away. Markers/rect/prompt have their own dedicated reset paths
	// (Clear Markers button, re-dragging, editing the prompt text).
	TArray<int> Before = SnapshotSelection();
	SelectedTriangles.Reset();
	SyncSelectionToSO();
	EmitSelectionChange(MoveTemp(Before), SnapshotSelection(),
		LOCTEXT("ClearSelection", "Clear Selection"));
}


void UCTMeshSegmentTool::OnClearMarkers()
{
	PositiveMarkers.Reset();
	NegativeMarkers.Reset();
}


void UCTMeshSegmentTool::RestoreSelectionFromUndo(const TArray<int>& NewSelection)
{
	SelectedTriangles.Reset();
	SelectedTriangles.Reserve(NewSelection.Num());
	for (int TID : NewSelection) SelectedTriangles.Add(TID);
	SyncSelectionToSO();
}


TArray<int> UCTMeshSegmentTool::SnapshotSelection() const
{
	TArray<int> Out = SelectedTriangles.Array();
	Out.Sort();
	return Out;
}


void UCTMeshSegmentTool::EmitSelectionChange(TArray<int>&& Before, TArray<int>&& After, const FText& Description)
{
	if (!Settings) return;
	// Stream mode produces continuous selection deltas via PropagateFrame — wrapping each
	// in an undo record would flood the stack and isn't what the user asked for. Only
	// the discrete Prompt / Bounds operations push to undo.
	if (Settings->MainMode != ECTMeshSegmentMode::Prompt
		&& Settings->MainMode != ECTMeshSegmentMode::Bounds) return;
	if (Before == After) return;
	TUniquePtr<FCTMeshSegment_SelectionChange> Change = MakeUnique<FCTMeshSegment_SelectionChange>();
	Change->Before = MoveTemp(Before);
	Change->After = MoveTemp(After);
	GetToolManager()->EmitObjectChange(this, MoveTemp(Change), Description);
}


void UCTMeshSegmentTool::OnFilterToLargestComponent()
{
	if (!TargetMeshSO) return;
	if (SelectedTriangles.Num() == 0) return;

	const TArray<int> Selected = SelectedTriangles.Array();

	TSet<int> KeepSet;
	bool bHaveLargestFilter = false;
	TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		FMeshConnectedComponents Components(&Mesh);
		Components.FindConnectedTriangles(Selected);
		if (Components.Num() <= 1) return;	// already a single component — skip filter step
		const int Largest = Components.GetLargestIndexByCount();
		if (Largest < 0) return;
		KeepSet.Reserve(Components[Largest].Indices.Num());
		for (int TID : Components[Largest].Indices) KeepSet.Add(TID);
		bHaveLargestFilter = true;
	});

	TArray<int> Before = SnapshotSelection();

	// Step 1: keep only the largest connected component (when there's more than one).
	if (bHaveLargestFilter && KeepSet.Num() > 0) {
		SelectedTriangles = MoveTemp(KeepSet);
	}
	// Push our state to the SO so OptimizeSelection sees the right starting selection.
	SyncSelectionToSO();

	// Step 2: ear/fin cleanup on the boundary. Suppress its own change emit — we wrap
	// the combined Before → After in a single undo record below.
	GS::OptimizeSelection(TargetMeshSO, /*bSuppressChange=*/true);

	// Read the optimized selection back from the SO; it's now the source of truth.
	TArray<int> Optimized;
	TargetMeshSO->GetSelectedTriangles(Optimized);
	SelectedTriangles.Reset();
	SelectedTriangles.Reserve(Optimized.Num());
	for (int TID : Optimized) SelectedTriangles.Add(TID);

	EmitSelectionChange(MoveTemp(Before), SnapshotSelection(),
		LOCTEXT("FilterSelection", "Filter Selection"));
}


void UCTMeshSegmentTool::OnFillSmallHoles()
{
	if (!TargetMeshSO) return;
	if (SelectedTriangles.Num() == 0) return;

	const int SelectionCount = SelectedTriangles.Num();

	TSet<int> ToAdd;
	TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		TArray<int> NonSelected;
		NonSelected.Reserve(FMath::Max(0, Mesh.TriangleCount() - SelectionCount));
		for (int TID : Mesh.TriangleIndicesItr()) {
			if (!SelectedTriangles.Contains(TID)) NonSelected.Add(TID);
		}
		if (NonSelected.Num() == 0) return;

		FMeshConnectedComponents Components(&Mesh);
		Components.FindConnectedTriangles(NonSelected);

		for (FMeshConnectedComponents::FComponent& Comp : Components) {
			// Size gate: strictly less than 25% of selection. Multiply-form avoids floats
			// and the off-by-one ambiguity of integer division.
			if (Comp.Indices.Num() * 4 >= SelectionCount) continue;

			bool bTouchesSelection = false;
			for (int TID : Comp.Indices) {
				const FIndex3i Nbrs = Mesh.GetTriNeighbourTris(TID);
				for (int j = 0; j < 3; ++j) {
					if (Nbrs[j] >= 0 && SelectedTriangles.Contains(Nbrs[j])) {
						bTouchesSelection = true;
						break;
					}
				}
				if (bTouchesSelection) break;
			}
			if (!bTouchesSelection) continue;

			for (int TID : Comp.Indices) ToAdd.Add(TID);
		}
	});

	if (ToAdd.Num() == 0) return;
	TArray<int> Before = SnapshotSelection();
	SelectedTriangles.Append(ToAdd);
	SyncSelectionToSO();
	EmitSelectionChange(MoveTemp(Before), SnapshotSelection(),
		LOCTEXT("FillSmallHoles", "Fill Small Holes"));
}


bool UCTMeshSegmentTool::CaptureStreamFrame(const TArray<FColor>& Pixels, FIntRect ReadRect,
	FIntPoint ViewportSize, FImage& OutFrame, FCTStreamCaptureContext& OutCtx) const
{
	if (!Settings) return false;

	// Pixels buffer is exactly ReadRect-sized (the caller passed ReadRect to ReadPixels as
	// the GPU readback sub-rect, so the buffer is already cropped). ReadRect is expected
	// to be the framing-guide square in viewport coords — we don't re-derive it here, the
	// caller is responsible for matching it to ComputeFramingRect.
	const int CropW = ReadRect.Width();
	const int CropH = ReadRect.Height();
	if (CropW <= 2 || CropH <= 2) return false;
	if (Pixels.Num() < CropW * CropH) return false;
	const int X0 = ReadRect.Min.X, Y0 = ReadRect.Min.Y;	// viewport-space origin of the crop

	// Two-stage downsample:
	//   1) shrink longest dim to <= 1024 by an integer box filter
	//   2) further downsample by Settings->Downsample (1 / 2 / 4)
	// We collapse the two into a single integer factor K (longest-dim cap × user factor)
	// so each output pixel is the box average of one K×K source block.
	const int K_cap = FMath::Max(1, FMath::DivideAndRoundUp(FMath::Max(CropW, CropH), 1024));
	const int K_user = (int)Settings->Downsample;
	const int K = FMath::Max(1, K_cap * K_user);

	const int OutW = CropW / K;
	const int OutH = CropH / K;
	if (OutW <= 0 || OutH <= 0) return false;

	OutCtx.LeftTrim    = X0;	// viewport-space; ApplyStreamMaskToSelection projects through this
	OutCtx.TopTrim     = Y0;
	OutCtx.DownsampleK = K;
	OutCtx.FrameW      = OutW;
	OutCtx.FrameH      = OutH;

	OutFrame.Init(OutW, OutH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	FColor* DstPx = (FColor*)OutFrame.RawData.GetData();
	const FColor* SrcPx = Pixels.GetData();

	if (K == 1) {
		for (int y = 0; y < OutH; ++y) {
			const FColor* SrcRow = SrcPx + y * CropW;
			FColor* DstRow = DstPx + y * OutW;
			FMemory::Memcpy(DstRow, SrcRow, (int64)OutW * sizeof(FColor));
			for (int x = 0; x < OutW; ++x) DstRow[x].A = 255;
		}
	} else {
		const int Sq = K * K;
		for (int y = 0; y < OutH; ++y) {
			for (int x = 0; x < OutW; ++x) {
				int R = 0, G = 0, B = 0;
				for (int dy = 0; dy < K; ++dy) {
					const FColor* SrcRow = SrcPx + (y * K + dy) * CropW + (x * K);
					for (int dx = 0; dx < K; ++dx) {
						R += SrcRow[dx].R;
						G += SrcRow[dx].G;
						B += SrcRow[dx].B;
					}
				}
				DstPx[y * OutW + x] = FColor((uint8)(R / Sq), (uint8)(G / Sq), (uint8)(B / Sq), 255);
			}
		}
	}
	return true;
}


void UCTMeshSegmentTool::SaveStreamDebugCapture(const FImage& Capture, int32 Index) const
{
	if (!bCTMeshSegment_WriteDebugFrames) return;
	if (Capture.SizeX <= 0 || Capture.SizeY <= 0) return;
	const FString Filename = FString::Printf(TEXT("C:/scratch/AAA_CapturedFrame_%d.png"), Index);
	FImageUtils::SaveImageAutoFormat(*Filename, Capture);
}


void UCTMeshSegmentTool::SaveStreamDebugComposite(const FImage& Capture, const FSam3Mask* Mask, int32 Index) const
{
	if (!bCTMeshSegment_WriteDebugFrames) return;
	if (Capture.SizeX <= 0 || Capture.SizeY <= 0) return;

	FImage Out = Capture;
	if (Mask && Mask->Width == Capture.SizeX && Mask->Height == Capture.SizeY
		&& Mask->MaskBytes.Num() == Mask->Width * Mask->Height)
	{
		FColor* Px = (FColor*)Out.RawData.GetData();
		const uint8* M = Mask->MaskBytes.GetData();
		const int Count = Capture.SizeX * Capture.SizeY;
		for (int i = 0; i < Count; ++i) {
			if (M[i] != 0) {
				Px[i].R = (uint8)((int)Px[i].R / 2 + 128);
				Px[i].G = (uint8)((int)Px[i].G / 2);
				Px[i].B = (uint8)((int)Px[i].B / 2);
			}
		}
	}

	const FString Filename = FString::Printf(TEXT("C:/scratch/AAA_Segmented_%d.png"), Index);
	FImageUtils::SaveImageAutoFormat(*Filename, Out);
}


// First-cut orange-pixel detector for the mask-seed Stream-start path. Selection
// renders as a strong orange tint via the secondary triangle buffer; we look for
// pixels where red dominates and blue is low. The thresholds are intentionally
// loose — we'll iterate (HSV, neighbour vote, learn the actual selection-material
// RGB) as needed. Returns the number of foreground pixels written, so the caller
// can bail when the selection is entirely off-screen / hidden from this view.
static int32 ExtractOrangeMaskFromCapture(const FImage& Frame, TArray<uint8>& OutMask)
{
	OutMask.Reset();
	if (Frame.SizeX <= 0 || Frame.SizeY <= 0) return 0;
	const int32 N = Frame.SizeX * Frame.SizeY;
	OutMask.SetNumZeroed(N);
	const FColor* Px = (const FColor*)Frame.RawData.GetData();
	int32 NumSet = 0;
	for (int32 i = 0; i < N; ++i) {
		const FColor& C = Px[i];
		const bool bOrange =
			(C.R >= 180) &&
			(C.B <= 100) &&
			((int)C.R > (int)C.G + 30) &&
			((int)C.G > (int)C.B + 20);
		if (bOrange) { OutMask[i] = 255; ++NumSet; }
	}
	return NumSet;
}


void UCTMeshSegmentTool::OnStreamBegin()
{
	if (!Settings || !IsAnyStreamMode(Settings->MainMode)) return;
	if (bStreamSessionActive || bStreamPropagating) return;
	// Either a drag-rect (SAM2 box seed) or a non-empty selection (mask seed) is
	// enough to start the session; the rect path takes priority when both exist.
	const bool bUseMaskSeed = (!bHaveRect && SelectedTriangles.Num() > 0);
	if (!bHaveRect && !bUseMaskSeed) return;
	if (!bHaveCameraState) return;
	if (!USam3CppSubsystem::Get()) return;

	StreamFrameIndex = 0;
	StreamSessionStartForward = CameraState.Forward().GetSafeNormal();
	StreamLastCaptureForward = StreamSessionStartForward;
	// Block any view-change-driven re-entry while the deferred capture is pending. This
	// also signals "session start in flight" to the UI gating in the ToolUI.
	bStreamPropagating = true;

	TWeakObjectPtr<UCTMeshSegmentTool> WeakThis(this);
	// For the mask-seed path we need the orange selection tint visible in the captured
	// back buffer, so don't suppress the selection overlay during the suppression window.
	RequestStreamCapture([WeakThis, bUseMaskSeed](const FImage& Frame, const FCTStreamCaptureContext& Ctx) {
		UCTMeshSegmentTool* T = WeakThis.Get();
		if (!T) return;
		USam3CppSubsystem* Sub = USam3CppSubsystem::Get();
		if (!Sub || !GEngine || !GEngine->GameViewport) {
			T->bStreamPropagating = false;
			return;
		}

		FBox2f InitialBox(ForceInit);
		FSam3SessionOptions Opts;
		switch (T->Settings->StreamModel) {
			case ECTStreamModel::SAM3:           Opts.Model = ESam3Model::SAM3_Visual;    break;
			case ECTStreamModel::EdgeTAM:        Opts.Model = ESam3Model::EdgeTAM;        break;
			case ECTStreamModel::SAM21_HieraTiny:
			default:                             Opts.Model = ESam3Model::SAM21_HieraTiny; break;
		}

		if (bUseMaskSeed)
		{
			// Selection-seeded path. The captured frame contains the orange selection
			// overlay; turn that into a binary mask in Frame pixel space and forward it
			// as Options.InitialMask. SAM3 ignores InitialBox and point prompts in this
			// path, so we don't bother populating them. ObjScore stays at the default
			// (1.0 = fully trust the seed mask).
			const int32 NumSet = ExtractOrangeMaskFromCapture(Frame, Opts.InitialMask);
			if (NumSet < 4) {
				// Selection wasn't visible (rotated away, occluded, off-screen, or just
				// too small to survive downsampling). Abort cleanly — no session opened.
				UE_LOG(LogTemp, Warning,
					TEXT("CTMeshSegment Stream: mask-seed path produced %d foreground pixels; aborting"), NumSet);
				T->bStreamPropagating = false;
				return;
			}
			Opts.InitialMaskSize = FIntPoint(Frame.SizeX, Frame.SizeY);
			UE_LOG(LogTemp, Display,
				TEXT("CTMeshSegment Stream: mask-seed BeginSession (%dx%d, %d fg px)"),
				Frame.SizeX, Frame.SizeY, NumSet);
		}
		else
		{
			// Map the user's viewport-space drag-rect into captured-image coords. The capture
			// is a downsample of the framing-guide square, so: subtract the framing origin,
			// then scale by (Frame.Size / framing.Size). Clamp into the image — a drag that
			// extends past the framing guide just gets cropped.
			const FIntPoint VPSize = GEngine->GameViewport->Viewport->GetSizeXY();
			FIntRect Framing;
			if (!ComputeFramingRect(VPSize.X, VPSize.Y, Framing)) { T->bStreamPropagating = false; return; }
			const float Scale = (float)Frame.SizeX / (float)Framing.Width();	// uniform — framing is square
			const float rx0 = (FMath::Min(T->RectStartPx.X, T->RectEndPx.X) - (float)Framing.Min.X) * Scale;
			const float ry0 = (FMath::Min(T->RectStartPx.Y, T->RectEndPx.Y) - (float)Framing.Min.Y) * Scale;
			const float rx1 = (FMath::Max(T->RectStartPx.X, T->RectEndPx.X) - (float)Framing.Min.X) * Scale;
			const float ry1 = (FMath::Max(T->RectStartPx.Y, T->RectEndPx.Y) - (float)Framing.Min.Y) * Scale;
			InitialBox = FBox2f(
				FVector2f(FMath::Clamp(rx0, 0.f, (float)Frame.SizeX), FMath::Clamp(ry0, 0.f, (float)Frame.SizeY)),
				FVector2f(FMath::Clamp(rx1, 0.f, (float)Frame.SizeX), FMath::Clamp(ry1, 0.f, (float)Frame.SizeY)));
			if (InitialBox.GetSize().X < 2.f || InitialBox.GetSize().Y < 2.f) {
				T->bStreamPropagating = false;	// drag was entirely outside the framing rect
				return;
			}

			// Project markers through the captured ViewInfo and feed any that land inside
			// the framing-rect crop (the "stream start region") to BeginSession as point
			// prompts. Markers outside the framing rect, or that fail visibility/front-
			// facing/occlusion checks, are silently dropped — only markers SAM would actually
			// see in the frame-0 image are useful as seed prompts.
			AActor* MarkerActor = T->TargetMeshSO ? T->TargetMeshSO->GetActor() : nullptr;
			if (MarkerActor && (T->PositiveMarkers.Num() > 0 || T->NegativeMarkers.Num() > 0))
			{
				const FTransformSRT3d ActorToWorld(MarkerActor->GetActorTransform());
				const float InvK = 1.0f / (float)Ctx.DownsampleK;
				auto MapMarker = [&](const FCTMeshSegmentMarker& M, FVector2f& Out) -> bool {
					FVector2f PxVp;
					bool bVisible = false;
					T->TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& AABBTree) {
						bVisible = ProjectMarkerToPixel(M, Mesh, AABBTree, ActorToWorld, Ctx.ViewInfo, PxVp);
					});
					if (!bVisible) return false;
					const float FrameX = ((float)PxVp.X - (float)Ctx.LeftTrim) * InvK;
					const float FrameY = ((float)PxVp.Y - (float)Ctx.TopTrim) * InvK;
					if (FrameX < 0.f || FrameY < 0.f
						|| FrameX >= (float)Ctx.FrameW || FrameY >= (float)Ctx.FrameH)
						return false;
					Out = FVector2f(FrameX, FrameY);
					return true;
				};
				Opts.InitialPositivePoints.Reserve(T->PositiveMarkers.Num());
				for (const FCTMeshSegmentMarker& M : T->PositiveMarkers) {
					FVector2f Mapped;
					if (MapMarker(M, Mapped)) Opts.InitialPositivePoints.Add(Mapped);
				}
				Opts.InitialNegativePoints.Reserve(T->NegativeMarkers.Num());
				for (const FCTMeshSegmentMarker& M : T->NegativeMarkers) {
					FVector2f Mapped;
					if (MapMarker(M, Mapped)) Opts.InitialNegativePoints.Add(Mapped);
				}
			}
		}

		T->SaveStreamDebugCapture(Frame, 0);

		const double SubmitTime = FPlatformTime::Seconds();
		UE_LOG(LogTemp, Display, TEXT("CTMeshSegment Stream: submitting frame 0 (%dx%d) to BeginSession"),
			Frame.SizeX, Frame.SizeY);

		const FVector InitialForward = T->StreamSessionStartForward;
		T->StreamSessionId = Sub->BeginSession(Frame, InitialBox, Opts,
			[WeakThis, InitialForward, Frame, Ctx, SubmitTime](bool bSuccess, int32 InstanceId, const FSam3PropagateResult& Result) {
				const double Delta = FPlatformTime::Seconds() - SubmitTime;
				UE_LOG(LogTemp, Display, TEXT("CTMeshSegment Stream: frame 0 returned (success=%d) in %.3fs"),
					bSuccess ? 1 : 0, Delta);
				UCTMeshSegmentTool* T2 = WeakThis.Get();
				if (!T2) return;
				T2->bStreamPropagating = false;
				if (!bSuccess) {
					T2->StreamSessionId = InvalidSam3SessionId;
					T2->bStreamSessionActive = false;
					return;
				}
				T2->bStreamSessionActive = true;
				T2->StreamLastCaptureForward = InitialForward;
				const FSam3Mask* M = (Result.Masks.Num() > 0) ? &Result.Masks[0] : nullptr;
				T2->SaveStreamDebugComposite(Frame, M, 0);
				if (M) T2->ApplyStreamMaskToSelection(*M, Ctx);
			});
	}, /*bKeepSelectionVisible=*/bUseMaskSeed);
}


void UCTMeshSegmentTool::OnStreamDone()
{
	USam3CppSubsystem* Sub = USam3CppSubsystem::Get();
	if (Sub && StreamSessionId != InvalidSam3SessionId) {
		Sub->CloseSession(StreamSessionId);
	}
	StreamSessionId = InvalidSam3SessionId;
	bStreamSessionActive = false;
	bStreamPropagating = false;
	StreamFrameIndex = 0;
	// If Done is hit mid-suppression-window, the OnTick window-end won't run — cancel
	// the pending capture and restore selection / plane visibility now.
	AbortPendingCapture();
	// The seed rect was anchored to the original camera view — after Done it would just
	// reappear at a random spot relative to the now-rotated viewport, so clear it.
	bHaveRect = false;
	bIsDrawingRect = false;
}


void UCTMeshSegmentTool::RequestStreamPropagate()
{
	if (!bStreamSessionActive || bStreamPropagating) return;
	if (StreamSessionId == InvalidSam3SessionId) return;
	USam3CppSubsystem* Sub = USam3CppSubsystem::Get();
	if (!Sub || !Sub->IsSessionValid(StreamSessionId)) return;

	// Block re-entry immediately; the actual ReadPixels is deferred a few frames so the
	// seed-rect / framing-guide can be cleared from the back buffer first.
	bStreamPropagating = true;
	const int32 ThisIndex = ++StreamFrameIndex;
	const int32 LocalSessionId = StreamSessionId;
	TWeakObjectPtr<UCTMeshSegmentTool> WeakThis(this);
	RequestStreamCapture([WeakThis, ThisIndex, LocalSessionId](const FImage& NextFrame, const FCTStreamCaptureContext& Ctx) {
		UCTMeshSegmentTool* T = WeakThis.Get();
		if (!T) return;
		USam3CppSubsystem* Sub2 = USam3CppSubsystem::Get();
		if (!Sub2 || !Sub2->IsSessionValid(LocalSessionId)) {
			T->bStreamPropagating = false;
			return;
		}
		// Camera Forward is whatever it is at actual-capture time (the user may have kept
		// rotating during the suppression window).
		const FVector CapturedForward = T->CameraState.Forward().GetSafeNormal();
		T->SaveStreamDebugCapture(NextFrame, ThisIndex);
		const double SubmitTime = FPlatformTime::Seconds();
		UE_LOG(LogTemp, Display, TEXT("CTMeshSegment Stream: submitting frame %d (%dx%d) to PropagateFrame"),
			ThisIndex, NextFrame.SizeX, NextFrame.SizeY);
		Sub2->PropagateFrame(LocalSessionId, NextFrame,
			[WeakThis, ThisIndex, CapturedForward, NextFrame, Ctx, SubmitTime](bool bSuccess, const FSam3PropagateResult& Result) {
				const double Delta = FPlatformTime::Seconds() - SubmitTime;
				UE_LOG(LogTemp, Display, TEXT("CTMeshSegment Stream: frame %d returned (success=%d) in %.3fs"),
					ThisIndex, bSuccess ? 1 : 0, Delta);
				UCTMeshSegmentTool* T2 = WeakThis.Get();
				if (!T2) return;
				T2->bStreamPropagating = false;
				if (!bSuccess) return;
				T2->StreamLastCaptureForward = CapturedForward;
				const FSam3Mask* M = (Result.Masks.Num() > 0) ? &Result.Masks[0] : nullptr;
				T2->SaveStreamDebugComposite(NextFrame, M, ThisIndex);
				if (M) T2->ApplyStreamMaskToSelection(*M, Ctx);
			});
	});
}


void UCTMeshSegmentTool::OnStreamAddCapture()
{
	// Identical mechanism to the StreamAuto angle trigger — gating is the same too,
	// just driven by a UI button instead of a view-direction delta.
	RequestStreamPropagate();
}


#undef LOCTEXT_NAMESPACE
