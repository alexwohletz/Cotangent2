#include "Tools/CTProjectionBasedTexEditTool.h"

#include "InteractiveToolManager.h"
#include "ToolDataVisualizer.h"

#include "PreviewMesh.h"
#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"

#include "Tools/GSToolUtils.h"
#include "Tools/CTToolUtils.h"

#include "InputBehaviors/GSClickOrDragBehavior.h"
#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputState.h"

#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "PixelFormat.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"

#include "Sampling/SurfaceTexelSampling.h"
#include "Grid/GSSubGridMask2.h"
#include "Utility/GSUETextureUtil.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"

#include "Async/ParallelFor.h"

#include "ImageCore.h"
#include "ImageUtils.h"
#include "Util/ImageUtils.h"

#include "StableDiffusionCppSubsystem.h"
#include "FalAISubsystem.h"
#include "ONNXProcessingCppSubsystem.h"

#include "GSToolsSystem.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "InputCoreTypes.h"
#include "InteractiveTool.h"


using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UCTProjectionBasedTexEditTool"


// These two helpers are deliberately written as world-scoped free functions (no tool state)
// so they can be lifted to a shared utility module later — the camera Get/Set pattern is
// useful to other view-snapshot tools. Match AToolsContextActor's GetCameraFrame/Update
// convention: actor location is the camera position, control rotation is the camera
// orientation, ResetPhysics teleport on Set.
namespace
{

//! Read the active runtime camera from the given world into (OutPos, OutRot). Looks up
//! player-controller 0 and its pawn. Returns true on success.
bool GetActiveCamera(UWorld* World, FVector& OutPos, FRotator& OutRot)
{
	if (!World) return false;
	APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0);
	if (!PC) return false;
	APawn* Pawn = PC->GetPawn();
	if (!Pawn) return false;
	OutPos = Pawn->GetActorLocation();
	OutRot = PC->GetControlRotation();
	return true;
}

//! Move the active runtime camera to (Pos, Rot). Mirror of GetActiveCamera.
//! Returns true on success.
bool SetActiveCamera(UWorld* World, const FVector& Pos, const FRotator& Rot)
{
	if (!World) return false;
	APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0);
	if (!PC) return false;
	APawn* Pawn = PC->GetPawn();
	if (!Pawn) return false;
	Pawn->SetActorLocation(Pos, false, nullptr, ETeleportType::ResetPhysics);
	PC->SetControlRotation(Rot);
	return true;
}

// ID used on both UGSClickOrDragInputBehavior and UMouseHoverBehavior so shift is
// reported through OnUpdateModifierState by either path (depending on whether the
// user is hovering or already dragging).
static constexpr int CTProjPaint_ShiftModifier = 1;

} // anonymous namespace


// Per-stroke undo entry. Holds first-touch (PreColor, PreAlpha) and end-of-stroke
// (PostColor, PostAlpha) per affected PointID. Apply replays the post-state (redo);
// Revert restores the pre-state (undo). Color half goes into ColorCache +
// TextureColorBuffer4b; alpha half goes into PaintCache.Alpha (skipped if the
// cache has been Reset between the stroke and the undo).
struct FProjPaintStrokeChange final : public FToolCommandChange
{
	struct Entry
	{
		int32 PointID = -1;
		FLinearColor PreColor = FLinearColor::Black;
		FLinearColor PostColor = FLinearColor::Black;
		float PreAlpha = 0.0f;
		float PostAlpha = 0.0f;
	};
	TArray<Entry> Entries;

	virtual void Apply(UObject* Object) override
	{
		if (UCTProjectionBasedTexEditTool* Tool = Cast<UCTProjectionBasedTexEditTool>(Object))
			Tool->UndoRedoStroke(*this, /*bRevert=*/false);
	}
	virtual void Revert(UObject* Object) override
	{
		if (UCTProjectionBasedTexEditTool* Tool = Cast<UCTProjectionBasedTexEditTool>(Object))
			Tool->UndoRedoStroke(*this, /*bRevert=*/true);
	}
	virtual FString ToString() const override { return TEXT("FProjPaintStrokeChange"); }
};


UCTProjectionBasedTexEditToolBuilder::UCTProjectionBasedTexEditToolBuilder()
{
	SourceMaterialPath = FSoftObjectPath(TEXT("/Game/CotanContent/M_PixelPaint_BaseColor.M_PixelPaint_BaseColor"));
	InitialTextureSize = 2048;
}

bool UCTProjectionBasedTexEditToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return GS::GetSingleTargetMeshSO() != nullptr;
}

UInteractiveTool* UCTProjectionBasedTexEditToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTProjectionBasedTexEditTool* NewTool = NewObject<UCTProjectionBasedTexEditTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->TargetMesh = GS::GetSingleTargetMeshSO();

	if (NewTool->TargetMesh) {
		if (UGSMaterialSet* MatSet = NewTool->TargetMesh->GetMaterialSet()) {
			NewTool->SourceGSMaterials.Reserve(MatSet->Materials.Num());
			for (UGSMaterial* Mat : MatSet->Materials) {
				NewTool->SourceGSMaterials.Add(Mat);
			}
		}
	}

	UMaterialInterface* SrcMaterial = nullptr;
	if (SourceMaterialPath.IsValid()) {
		SrcMaterial = Cast<UMaterialInterface>(SourceMaterialPath.TryLoad());
	}
	NewTool->SourceMaterial = SrcMaterial;

	NewTool->InitialTextureWidth = InitialTextureSize;
	NewTool->InitialTextureHeight = InitialTextureSize;

	return NewTool;
}


UCTProjectionBasedTexEditTool::UCTProjectionBasedTexEditTool()
{
	SetToolDisplayName(LOCTEXT("ToolName", "Projection Based Tex Edit"));
	// EditSource has an inline default of SD_FluxKlein4B in the header; it's the only
	// fully commercial-friendly local option of the catalog the UI exposes.
}


void UCTProjectionBasedTexEditTool::Setup()
{
	UCTRuntimeBaseTextureEditTool::Setup();

	// Click-or-drag handles both modes (rect-drag pre-capture, brush-stroke post-capture).
	// Shift is registered so OnClickPress can latch erase mode at stroke start.
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(CTProjPaint_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	// Hover behavior drives the brush-cursor circle outside of a drag. Same shift
	// modifier registered here so the brush color can preview paint-vs-erase tint
	// even before the press happens.
	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(CTProjPaint_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTProjectionBasedTexEditToolSettings>(this);
	Settings->RestoreProperties(this);
	AddToolPropertySource(Settings);
}


void UCTProjectionBasedTexEditTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings) {
		Settings->SaveProperties(this);
	}

	// Each stroke committed immediately during the session — nothing to bake on Accept.
	// On Cancel the per-stroke undo entries the user emitted will be rolled back by the
	// containing change-history scope (base-class behavior). Drop transient state.
	if (bIsStroking) {
		// Active stroke being torn down. Emit what we have so undo isn't truncated.
		EndBrushStroke();
	}

	PaintCache.Empty();
	PointIDToCacheIndex.Empty();
	StrokeOriginals.Empty();

	TextureEditCache.Reset();
	StampPreviewTexture = nullptr;

	UCTRuntimeBaseTextureEditTool::Shutdown(ShutdownType);
}


void UCTProjectionBasedTexEditTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	UCTRuntimeBaseTextureEditTool::Render(RenderAPI);
}


void UCTProjectionBasedTexEditTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
	if (!Canvas) return;
	const bool bDrawLive = (bIsDrawingRect || bHaveRect);
	const bool bDrawCaptured = (bHaveCapture && Settings && Settings->bShowCapturedRect);
	const bool bDrawPreview = (bHaveCapture && Settings && Settings->bShowPreview
		&& StampPreviewTexture && StampPreviewTexture->GetResource()
		&& CapturedActiveW > 0 && CapturedActiveH > 0);
	if (!bDrawLive && !bDrawCaptured && !bDrawPreview) return;

	const float DPI = Canvas->GetDPIScale();

	// Preview tile first, so rect outlines (drawn next) remain visible on top of it. UVs
	// map onto the centered active band of StampPreviewTexture, which is exactly the band
	// ApplyCapture wrote the rect content into — so the band lands 1:1 over the on-screen
	// captured rect (no scale distortion, even though the texture itself is square+padded).
	if (bDrawPreview) {
		const float StampW = (float)StampPreviewTexture->GetSizeX();
		const float StampH = (float)StampPreviewTexture->GetSizeY();
		const FVector2D Pos((double)CapturedRectMinPx.X / (double)DPI,
		                    (double)CapturedRectMinPx.Y / (double)DPI);
		const FVector2D Size(
			(double)(CapturedRectMaxPx.X - CapturedRectMinPx.X) / (double)DPI,
			(double)(CapturedRectMaxPx.Y - CapturedRectMinPx.Y) / (double)DPI);
		const FVector2D UV0((double)CapturedActiveOffsetX / (double)StampW,
		                    (double)CapturedActiveOffsetY / (double)StampH);
		const FVector2D UV1((double)(CapturedActiveOffsetX + CapturedActiveW) / (double)StampW,
		                    (double)(CapturedActiveOffsetY + CapturedActiveH) / (double)StampH);
		const float Opacity = FMath::Clamp(Settings->PreviewOpacity, 0.0f, 1.0f);
		FCanvasTileItem Tile(Pos, StampPreviewTexture->GetResource(), Size, UV0, UV1,
		                     FLinearColor(1.0f, 1.0f, 1.0f, Opacity));
		Tile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Tile);
	}

	auto DrawRect = [&](FVector2f MinPx, FVector2f MaxPx, const FLinearColor& Color, float Thickness) {
		const FVector2D C00((double)MinPx.X / (double)DPI, (double)MinPx.Y / (double)DPI);
		const FVector2D C10((double)MaxPx.X / (double)DPI, (double)MinPx.Y / (double)DPI);
		const FVector2D C11((double)MaxPx.X / (double)DPI, (double)MaxPx.Y / (double)DPI);
		const FVector2D C01((double)MinPx.X / (double)DPI, (double)MaxPx.Y / (double)DPI);
		auto Line = [&](FVector2D A, FVector2D B) {
			FCanvasLineItem L(A, B);
			L.SetColor(Color);
			L.LineThickness = Thickness;
			Canvas->DrawItem(L);
		};
		Line(C00, C10); Line(C10, C11); Line(C11, C01); Line(C01, C00);
	};

	// Captured rect (frozen at Capture time) — drawn under the live rect in blue so the
	// user can see where the locked Apply projection is even after redrawing.
	if (bDrawCaptured) {
		DrawRect(CapturedRectMinPx, CapturedRectMaxPx, FLinearColor(0.3f, 0.7f, 1.0f, 1.0f), 1.5f);
	}

	// Live drag-rect — yellow while dragging, green once set. Only meaningful in
	// rect-drag mode (pre-capture); once we have a capture, the rect is locked.
	if (bDrawLive && !bHaveCapture) {
		FVector2f MinPx, MaxPx;
		GetSortedRectPx(MinPx, MaxPx);
		const FLinearColor Color = bIsDrawingRect ? FLinearColor::Yellow : FLinearColor::Green;
		DrawRect(MinPx, MaxPx, Color, 2.0f);
	}

	// Brush cursor circle — only when paint mode is actually available (have a Generate
	// result on top of the capture) and we have a hover position. Inner ring shows the
	// hard-core boundary (1 - Falloff). Slight red tint when shift is held (erase
	// preview) so the mode is still readable.
	const bool bHaveGenerateResult = (GeneratedImage.SizeX > 0 && GeneratedImage.SizeY > 0);
	if (bHaveCapture && bHaveGenerateResult && bHasHover && Settings) {
		const float RadiusPx = (float)FMath::Max(1, Settings->BrushRadiusPx);
		const float InnerPx = RadiusPx * FMath::Clamp(1.0f - Settings->BrushFalloff, 0.0f, 1.0f);
		const FLinearColor CursorColor = bShiftDown
			? FLinearColor(0.75f, 0.55f, 0.55f, 0.5f)
			: FLinearColor(0.7f, 0.7f, 0.7f, 0.5f);

		auto DrawCircle = [&](float R, float Thickness) {
			constexpr int Segments = 36;
			FVector2D Prev(0, 0);
			for (int i = 0; i <= Segments; ++i) {
				const float t = (float)i / (float)Segments * 2.0f * PI;
				const FVector2D P(
					((double)HoverPx.X + (double)R * (double)FMath::Cos(t)) / (double)DPI,
					((double)HoverPx.Y + (double)R * (double)FMath::Sin(t)) / (double)DPI);
				if (i > 0) {
					FCanvasLineItem L(Prev, P);
					L.SetColor(CursorColor);
					L.BlendMode = SE_BLEND_Translucent;
					L.LineThickness = Thickness;
					Canvas->DrawItem(L);
				}
				Prev = P;
			}
		};

		DrawCircle(RadiusPx, 1.5f);
		if (InnerPx >= 2.0f && InnerPx < RadiusPx - 1.0f) {
			DrawCircle(InnerPx, 1.0f);
		}
	}
}


void UCTProjectionBasedTexEditTool::ResetToDefaults()
{
	if (Settings) {
		Settings->PromptText = TEXT("(image-edit prompt goes here)");
		Settings->CaptureResolution = 512;
		Settings->bShowCapturedRect = true;
		Settings->bShowPreview = true;
		Settings->PreviewOpacity = 0.6f;
		Settings->BrushRadiusPx = 50;
		Settings->BrushFalloff = 0.25f;
		Settings->BrushOpacity = 1.0f;
	}
}


FInputRayHit UCTProjectionBasedTexEditTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	// Accept any press. UGSClickOrDragInputBehavior only forwards to the drag target
	// when the click target also accepts the press, so we need a positive return here
	// for the rect-draw / brush-stroke drag to engage at all.
	return FInputRayHit(0.0f);
}

FInputRayHit UCTProjectionBasedTexEditTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	// Always accept — both rect-drag and brush-stroke are in screen space.
	return FInputRayHit(0.0f);
}

void UCTProjectionBasedTexEditTool::OnClickPress(const FInputDeviceRay& PressPos)
{
	const FVector2f Px((float)PressPos.ScreenPosition.X, (float)PressPos.ScreenPosition.Y);

	// Brush mode is only available once a Generate result exists; with capture but no
	// generate, fall through to rect-drag so the user can re-draw a fresh capture rect.
	const bool bHaveGenerateResult = (GeneratedImage.SizeX > 0 && GeneratedImage.SizeY > 0);
	if (bHaveCapture && bHaveGenerateResult) {
		// Brush mode — deposit stamps until release.
		BeginBrushStroke(Px, bShiftDown);
	} else if (!bHaveCapture) {
		// Rect-drag mode — record screen-rect endpoints.
		RectStartPx = Px;
		RectEndPx = Px;
		bIsDrawingRect = true;
		bHaveRect = false;
	}
	// (bHaveCapture && !bHaveGenerateResult) → no-op: capture is locked in, but the user
	// hasn't generated yet, so neither rect-drag nor brush should fire.
}

void UCTProjectionBasedTexEditTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
	const FVector2f Px((float)DragPos.ScreenPosition.X, (float)DragPos.ScreenPosition.Y);

	if (bIsStroking) {
		// Pixel-distance spacing: emit a stamp once the cursor has moved at least
		// SpacingPx (a fraction of the brush radius) since the last stamp. Keeps the
		// number of stamps bounded regardless of cursor speed and keeps Alpha growth
		// rate consistent.
		const float Dx = Px.X - LastStampPx.X;
		const float Dy = Px.Y - LastStampPx.Y;
		const float StepDistPx = FMath::Sqrt(Dx * Dx + Dy * Dy);
		AccumStrokeDistancePx += StepDistPx;
		const float RadiusPx = Settings ? (float)FMath::Max(1, Settings->BrushRadiusPx) : 50.0f;
		const float SpacingPx = FMath::Max(2.0f, RadiusPx * 0.25f);
		if (AccumStrokeDistancePx >= SpacingPx) {
			StampBrushAt(Px);
			LastStampPx = Px;
			AccumStrokeDistancePx = 0.0f;
		}
		// Mirror hover position so the cursor circle follows the drag.
		HoverPx = Px;
		bHasHover = true;
		return;
	}

	if (bIsDrawingRect) {
		RectEndPx = Px;
	}
}

void UCTProjectionBasedTexEditTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
	const FVector2f Px((float)ReleasePos.ScreenPosition.X, (float)ReleasePos.ScreenPosition.Y);

	if (bIsStroking) {
		// One last stamp at the release point so a tap-no-drag still paints, and a
		// long sub-spacing slide still leaves a mark at its endpoint.
		StampBrushAt(Px);
		EndBrushStroke();
		return;
	}

	if (bIsDrawingRect) {
		RectEndPx = Px;
		bIsDrawingRect = false;
		const float DX = FMath::Abs(RectEndPx.X - RectStartPx.X);
		const float DY = FMath::Abs(RectEndPx.Y - RectStartPx.Y);
		bHaveRect = (DX >= 1.0f && DY >= 1.0f);
	}
}

void UCTProjectionBasedTexEditTool::OnTerminateDragSequence()
{
	if (bIsStroking) {
		EndBrushStroke();
	}
	bIsDrawingRect = false;
}

void UCTProjectionBasedTexEditTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == CTProjPaint_ShiftModifier) {
		bShiftDown = bIsOn;
	}
}


FInputRayHit UCTProjectionBasedTexEditTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	// Accept everywhere so the brush cursor follows the mouse off-mesh too — the rect
	// is the spatial constraint, not a per-pixel hit test.
	return FInputRayHit(0.0f);
}

void UCTProjectionBasedTexEditTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
	OnUpdateHover(DevicePos);
}

bool UCTProjectionBasedTexEditTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	HoverPx = FVector2f((float)DevicePos.ScreenPosition.X, (float)DevicePos.ScreenPosition.Y);
	bHasHover = true;
	return true;
}

void UCTProjectionBasedTexEditTool::OnEndHover()
{
	bHasHover = false;
}


void UCTProjectionBasedTexEditTool::GetSortedRectPx(FVector2f& OutMin, FVector2f& OutMax) const
{
	OutMin.X = FMath::Min(RectStartPx.X, RectEndPx.X);
	OutMin.Y = FMath::Min(RectStartPx.Y, RectEndPx.Y);
	OutMax.X = FMath::Max(RectStartPx.X, RectEndPx.X);
	OutMax.Y = FMath::Max(RectStartPx.Y, RectEndPx.Y);
}


void UCTProjectionBasedTexEditTool::OnActiveTargetTextureInitialized()
{
	const int FilterMaterialID = (GetNumSourceGSMaterials() > 1) ? GetActiveSourceMaterialIndex() : -1;
	const FVector2i ImageDimensions(PaintTextureWidth, PaintTextureHeight);
	int RetCode = TextureEditCache.Initialize(
		PreviewMesh->GetMesh(), ImageDimensions, TextureColorBuffer4b, bIsSRGB, FilterMaterialID);
	if (RetCode < 0) {
		GetToolManager()->DisplayMessage(LOCTEXT("MissingUVs",
			"Could not build SurfaceCache for input mesh, so it is not paintable. Possibly no valid UVs?"),
			EToolMessageLevel::UserWarning);
	}
}


void UCTProjectionBasedTexEditTool::OnPreActiveSourceMaterialChanging()
{
	TextureEditCache.Reset();
	bHaveCapture = false;
	CapturedImage = FImage();
	GeneratedImage = FImage();
	StampImage = FImage();
	StampPreviewTexture = nullptr;
	PaintCache.Empty();
	PointIDToCacheIndex.Empty();
	StrokeOriginals.Empty();
	bIsStroking = false;
}


void UCTProjectionBasedTexEditTool::RecomposeStampImage()
{
	if (CapturedImage.SizeX <= 0 || CapturedImage.SizeY <= 0) return;

	const int W = CapturedImage.SizeX;
	const int H = CapturedImage.SizeY;
	if (StampImage.SizeX != W || StampImage.SizeY != H) {
		StampImage.Init(W, H, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	}

	const bool bHaveGenerated = (GeneratedImage.SizeX == W && GeneratedImage.SizeY == H);
	const void* Src = bHaveGenerated ? GeneratedImage.RawData.GetData() : CapturedImage.RawData.GetData();
	FMemory::Memcpy(StampImage.RawData.GetData(), Src, (int64)W * (int64)H * sizeof(FColor));

	UpdateStampPreviewTextureFromImage();
}


void UCTProjectionBasedTexEditTool::ApplyCapture()
{
	if (!IsActivePaintTextureValid() || !PreviewMesh) return;
	if (!bHaveRect) {
		GetToolManager()->DisplayMessage(
			LOCTEXT("NoRect", "Drag a rectangle on the viewport first."),
			EToolMessageLevel::UserWarning);
		return;
	}
	if (!Settings) return;

	FVector2f MinPx, MaxPx;
	GetSortedRectPx(MinPx, MaxPx);
	const float RectW = MaxPx.X - MinPx.X;
	const float RectH = MaxPx.Y - MinPx.Y;
	if (RectW < 1.0f || RectH < 1.0f) return;

	// Square stamp: the SD round-trip then never sees a non-square aspect, which prevents
	// the model's internal preprocessing from stretching the captured rectangle. The rect
	// content lives in a centered band of the square whose aspect matches the screen-rect;
	// padding pixels are solid black. Apply maps the captured rect only onto this band.
	const int LongEdge = FMath::Clamp(Settings->CaptureResolution, 64, 2048);
	const int StampW = LongEdge;
	const int StampH = LongEdge;
	int ActiveW, ActiveH;
	if (RectW >= RectH) {
		ActiveW = LongEdge;
		ActiveH = FMath::Max(1, FMath::RoundToInt((float)LongEdge * RectH / RectW));
	} else {
		ActiveH = LongEdge;
		ActiveW = FMath::Max(1, FMath::RoundToInt((float)LongEdge * RectW / RectH));
	}
	const int ActiveOffsetX = (StampW - ActiveW) / 2;
	const int ActiveOffsetY = (StampH - ActiveH) / 2;

	CapturedImage.Init(StampW, StampH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	FColor* CapturedPx = (FColor*)CapturedImage.RawData.GetData();
	// Solid black (RGB=0, A=255) so SD sees opaque letterboxing rather than transparent
	// pixels — predictable input regardless of the subsystem's premultiply choices.
	{
		const int64 PixelCount = (int64)StampW * (int64)StampH;
		for (int64 i = 0; i < PixelCount; ++i) CapturedPx[i] = FColor::Black;
	}

	const GS::FViewProjectionInfo ViewInfo = LastViewInfo;
	UPreviewMesh* MeshPtr = PreviewMesh;
	const TArray<FColor>& SrcBuf = TextureColorBuffer4b;
	const int TexW = PaintTextureWidth;
	const int TexH = PaintTextureHeight;
	const bool bSrcSized = (SrcBuf.Num() >= (int64)TexW * (int64)TexH);

	// Raycast one ray per ACTIVE-BAND pixel. Padding rows/columns stay opaque-black from
	// the fill above. In-band raycast misses are written as transparent (alpha=0) so the
	// brush's StampColor.A gate skips them (the cached texel stays at OriginalColor for
	// any stroke under that region — until a Generate fills the misses in with opaque
	// SD output, at which point those same texels become paintable). Rows are independent
	// → ParallelFor.
	ParallelFor(ActiveH, [&](int Y)
	{
		const float V = ((float)Y + 0.5f) / (float)ActiveH;
		const float PxY = MinPx.Y + V * RectH;
		FColor* Row = CapturedPx + (int64)(ActiveOffsetY + Y) * StampW + ActiveOffsetX;
		const FColor TransparentMiss(0, 0, 0, 0);
		for (int X = 0; X < ActiveW; ++X)
		{
			const float U = ((float)X + 0.5f) / (float)ActiveW;
			const float PxX = MinPx.X + U * RectW;

			const FRay WorldRay = ViewInfo.GetRayAtPixel(FVector2d((double)PxX, (double)PxY));

			FHitResult HitResult;
			if (!MeshPtr->FindRayIntersection(WorldRay, HitResult)) {
				Row[X] = TransparentMiss;
				continue;
			}

			FVector3d LocalPoint, LocalNormal;
			int HitTID;
			FVector2f HitUV;
			FVector2i HitPixel;
			if (!ComputeHitPixel(WorldRay, HitResult, LocalPoint, LocalNormal, HitTID, HitUV, HitPixel)) {
				Row[X] = TransparentMiss;
				continue;
			}
			if (!bSrcSized) {
				Row[X] = TransparentMiss;
				continue;
			}

			// Bilinear sample the mesh's current texture at the hit UV (gamma-correct),
			// so the captured stamp doesn't go blocky when the rect is small on screen.
			FColor Sampled = GS::SampleTextureBilinearSRGB(
				SrcBuf.GetData(), TexW, TexH, HitUV.X, HitUV.Y);
			Sampled.A = 255;
			Row[X] = Sampled;
		}
	});

	// Freeze the projection state Apply will use. The captured rect + active-band geometry
	// are what Apply maps texel projections onto — bHaveRect / RectStartPx may change before
	// Apply runs, and Settings->CaptureResolution may too.
	CapturedRectMinPx = MinPx;
	CapturedRectMaxPx = MaxPx;
	CapturedActiveOffsetX = ActiveOffsetX;
	CapturedActiveOffsetY = ActiveOffsetY;
	CapturedActiveW = ActiveW;
	CapturedActiveH = ActiveH;
	CapturedViewInfo = ViewInfo;
	CapturedCameraPosition = CameraState.Position;
	CapturedCameraForward = CameraState.Forward().GetSafeNormal();
	// Pull the controller-side rotation so RecallCapturedCamera() can drive the player
	// controller back to the same orientation we baked into CapturedViewInfo. The
	// FViewCameraState basis is render-only (no FRotator), so we'd lose roll without this.
	{
		FVector RecallPos = CapturedCameraPosition;
		FRotator RecallRot = FRotator::ZeroRotator;
		if (GetActiveCamera(GS::GetToolsWorld(), RecallPos, RecallRot)) {
			CapturedCameraRotation = RecallRot;
		}
	}

	// Explicit Capture starts the blend with no edit on top.
	GeneratedImage = FImage();
	bHaveCapture = true;
	RecomposeStampImage();

	// Build the per-texel paint cache against the frozen view. This is the data structure
	// brush strokes will read/write — its existence is the implicit signal that we're in
	// paint mode (bHaveCapture).
	BuildPaintCache();
}


void UCTProjectionBasedTexEditTool::ApplyEdit()
{
	if (bEditInFlight) return;
	if (!bHaveCapture || CapturedImage.SizeX <= 0 || CapturedImage.SizeY <= 0) return;
	if (!Settings || Settings->PromptText.IsEmpty()) {
		GetToolManager()->DisplayMessage(
			LOCTEXT("EmptyPrompt", "Enter a prompt before clicking Generate."),
			EToolMessageLevel::UserWarning);
		return;
	}

	// Feed CapturedImage (BGRA8/sRGB) so successive Generate calls don't compound prior edits.
	FImage InputImage = CapturedImage;

	// Debug: dump the exact pixels we're sending to the backend. Temporary — remove when
	// the projection-capture pipeline has been validated end-to-end.
	//FImageUtils::SaveImageAutoFormat(TEXT("C:/scratch/AAA_CAPTURE.png"), InputImage);

	TWeakObjectPtr<UCTProjectionBasedTexEditTool> SelfWeak(this);

	if (EditSource == ECTImgEditSource::Fal_NanoBananaProEdit
		|| EditSource == ECTImgEditSource::Fal_NanoBanana2Edit)
	{
		UFalAISubsystem* Fal = UFalAISubsystem::Get();
		if (!Fal) {
			UE_LOG(LogTemp, Error, TEXT("UCTProjectionBasedTexEditTool: FalAI subsystem unavailable"));
			return;
		}
		if (!Fal->HasAPIKey()) {
			// The subsystem would surface this as a failed callback shortly anyway, but
			// surfacing here as a user-facing message keeps the diagnostic immediate.
			GetToolManager()->DisplayMessage(
				LOCTEXT("FalNoKey", "Fal.ai API key not configured. Set it in app settings before running this source."),
				EToolMessageLevel::UserWarning);
			return;
		}

		FFalAIImgEditOptions Options;
		Options.Model = (EditSource == ECTImgEditSource::Fal_NanoBanana2Edit)
			? EFalAIModel::NanoBanana2Edit
			: EFalAIModel::NanoBananaProEdit;
		// CapturedImage is square (LongEdge × LongEdge), so the derived aspect collapses to
		// "1:1" — matches the model's natural aspect for our square stamp pipeline.

		bEditInFlight = true;
		Fal->RequestImgEdit(Settings->PromptText, InputImage, Options,
			[SelfWeak](bool bSuccess, const FImage& Result)
			{
				UCTProjectionBasedTexEditTool* Self = SelfWeak.Get();
				if (!Self) return;
				Self->bEditInFlight = false;
				if (!bSuccess) {
					UE_LOG(LogTemp, Error, TEXT("UCTProjectionBasedTexEditTool: Fal image edit failed"));
					return;
				}
				Self->OnEditResultReceived(Result);
			});
		return;
	}

	// Default branch: local StableDiffusionCpp backend.
	UStableDiffusionCppSubsystem* SD = UStableDiffusionCppSubsystem::Get();
	if (!SD) {
		UE_LOG(LogTemp, Error, TEXT("UCTProjectionBasedTexEditTool: StableDiffusionCpp subsystem unavailable"));
		return;
	}

	FSDImgEditOptions Options;
	Options.Model = (EditSource == ECTImgEditSource::SD_FluxKontextDev)
		? ESDModel::FluxKontextDev
		: ESDModel::FluxKlein4B;
	Options.bLowVRAM = UStableDiffusionCppSubsystem::RecommendLowVRAMFor(Options.Model);

	bEditInFlight = true;
	SD->RequestImgEdit(Settings->PromptText, InputImage, Options,
		[SelfWeak](bool bSuccess, const FImage& Result)
		{
			UCTProjectionBasedTexEditTool* Self = SelfWeak.Get();
			if (!Self) return;
			Self->bEditInFlight = false;
			if (!bSuccess) {
				UE_LOG(LogTemp, Error, TEXT("UCTProjectionBasedTexEditTool: SD image edit failed"));
				return;
			}
			Self->OnEditResultReceived(Result);
		});
}


void UCTProjectionBasedTexEditTool::OnEditResultReceived(const FImage& Result)
{
	const int DstW = CapturedImage.SizeX;
	const int DstH = CapturedImage.SizeY;
	if (DstW <= 0 || DstH <= 0) return;
	if (Result.GetWidth() <= 0 || Result.GetHeight() <= 0) return;

	// Debug: dump the raw backend output (pre-resize) for comparison against
	// AAA_CAPTURE.png. Temporary — remove with the capture-side dump.
	//FImageUtils::SaveImageAutoFormat(TEXT("C:/scratch/AAA_RESULT.png"), Result);

	// Backends return at the model's native output size; resize down to the captured
	// stamp's grid in BGRA8/sRGB so RecomposeStampImage can memcpy it through.
	FImage Resized;
	FImageCore::ResizeImageAllocDest(Result, Resized,
		DstW, DstH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);

	GeneratedImage = MoveTemp(Resized);
	RecomposeStampImage();
	// Re-sample StampColor for every cached point and re-blend against the existing
	// per-point Alpha. Prior strokes survive the regeneration — their alpha pattern
	// is reapplied to the new stamp content.
	RecomputeStampColorsAndReblend();
}


void UCTProjectionBasedTexEditTool::RemoveGeneratedBackground()
{
	if (bEditInFlight || bRemoveBgInFlight) return;
	if (GeneratedImage.SizeX <= 0 || GeneratedImage.SizeY <= 0) {
		GetToolManager()->DisplayMessage(
			LOCTEXT("NoGenerated", "Run Generate before removing the background."),
			EToolMessageLevel::UserWarning);
		return;
	}

	UONNXProcessingCppSubsystem* ONNX = UONNXProcessingCppSubsystem::Get();
	if (!ONNX) {
		UE_LOG(LogTemp, Error, TEXT("UCTProjectionBasedTexEditTool: ONNX subsystem unavailable"));
		return;
	}

	// RMBG returns BGRA8 at the input dimensions with RGB preserved and the predicted
	// foreground mask in alpha. Feeding it through OnEditResultReceived replaces
	// GeneratedImage and reblends; the now-zero-alpha background texels are excluded
	// from subsequent brush strokes by the StampColor.A gate in StampBrushAt.
	TWeakObjectPtr<UCTProjectionBasedTexEditTool> SelfWeak(this);
	bRemoveBgInFlight = true;
	ONNX->RemoveBackground(GeneratedImage,
		[SelfWeak](bool bSuccess, const FImage& MaskedImage)
		{
			UCTProjectionBasedTexEditTool* Self = SelfWeak.Get();
			if (!Self) return;
			Self->bRemoveBgInFlight = false;
			if (!bSuccess) {
				UE_LOG(LogTemp, Error, TEXT("UCTProjectionBasedTexEditTool: background removal failed"));
				return;
			}
			Self->OnEditResultReceived(MaskedImage);
		});
}


void UCTProjectionBasedTexEditTool::Reset()
{
	// If an erratic Reset arrives mid-stroke, emit what we have so prior stamps stay
	// undoable. The stroke ends before we clear the cache (which UndoRedoStroke checks).
	if (bIsStroking) {
		EndBrushStroke();
	}

	CapturedImage = FImage();
	GeneratedImage = FImage();
	StampImage = FImage();
	StampPreviewTexture = nullptr;
	bHaveCapture = false;
	CapturedRectMinPx = FVector2f(0, 0);
	CapturedRectMaxPx = FVector2f(0, 0);
	CapturedActiveOffsetX = 0;
	CapturedActiveOffsetY = 0;
	CapturedActiveW = 0;
	CapturedActiveH = 0;
	CapturedCameraRotation = FRotator::ZeroRotator;
	PaintCache.Empty();
	PointIDToCacheIndex.Empty();
	StrokeOriginals.Empty();
}


void UCTProjectionBasedTexEditTool::ApplyTextureEditDelta(const FTextureEditDelta& Delta, bool bRevert)
{
	if (!IsActivePaintTextureValid()) return;
	Delta.Apply(TextureEditCache, TextureColorBuffer4b, PaintTextureWidth, bIsSRGB, bRevert);
	PushFullImageUpdate();
}


// Bilinear sample of the captured active band of StampImage. (U,V) are normalized band
// coordinates in [0,1]; the band occupies [OffsetX, OffsetX+ActiveW) x [OffsetY, ...) of
// the square+padded StampImage. Taps are decoded sRGB->linear and interpolated in linear
// space (gamma-correct), and neighbor indices are clamped to the band so the padding that
// surrounds it never bleeds in. Replaces nearest sampling so the projected paint preview
// stays smooth when mesh texel density exceeds the captured/generated image resolution.
static FLinearColor SampleStampBandBilinear(
	const FColor* StampPixels, int StampW,
	int OffsetX, int OffsetY, int ActiveW, int ActiveH,
	float U, float V)
{
	// Texel-center convention: pixel center i sits at (i + 0.5) / N in normalized space.
	const float cx = U * (float)ActiveW - 0.5f;
	const float cy = V * (float)ActiveH - 0.5f;
	const int x0i = FMath::FloorToInt(cx);
	const int y0i = FMath::FloorToInt(cy);
	const float tx = cx - (float)x0i;
	const float ty = cy - (float)y0i;

	const int x0 = FMath::Clamp(x0i,     0, ActiveW - 1);
	const int x1 = FMath::Clamp(x0i + 1, 0, ActiveW - 1);
	const int y0 = FMath::Clamp(y0i,     0, ActiveH - 1);
	const int y1 = FMath::Clamp(y0i + 1, 0, ActiveH - 1);

	auto Fetch = [&](int lx, int ly) -> FLinearColor {
		return FLinearColor::FromSRGBColor(
			StampPixels[(int64)(OffsetY + ly) * StampW + (OffsetX + lx)]);
	};
	const FLinearColor C00 = Fetch(x0, y0);
	const FLinearColor C10 = Fetch(x1, y0);
	const FLinearColor C01 = Fetch(x0, y1);
	const FLinearColor C11 = Fetch(x1, y1);
	const FLinearColor Top = C00 + (C10 - C00) * tx;
	const FLinearColor Bot = C01 + (C11 - C01) * tx;
	return Top + (Bot - Top) * ty;
}


void UCTProjectionBasedTexEditTool::BuildPaintCache()
{
	PaintCache.Empty();
	PointIDToCacheIndex.Empty();
	StrokeOriginals.Empty();

	if (!bHaveCapture || !TextureEditCache.SurfaceCache || !TextureEditCache.ColorCache || !PreviewMesh) return;
	if (StampImage.SizeX <= 0 || StampImage.SizeY <= 0) return;
	if (CapturedActiveW <= 0 || CapturedActiveH <= 0) return;

	const int StampW = StampImage.SizeX;
	const FColor* StampPixels = (const FColor*)StampImage.RawData.GetData();

	const float RectMinX = CapturedRectMinPx.X;
	const float RectMinY = CapturedRectMinPx.Y;
	const float RectW = CapturedRectMaxPx.X - CapturedRectMinPx.X;
	const float RectH = CapturedRectMaxPx.Y - CapturedRectMinPx.Y;
	if (RectW < 1.0f || RectH < 1.0f) return;

	const GS::SurfaceTexelSampling& Sampling = TextureEditCache.SurfaceCache->Sampling;
	const FDynamicMesh3* SrcMesh = TextureEditCache.SurfaceCache->Mesh;
	if (SrcMesh == nullptr) return;
	const int NumTexels = Sampling.NumSamples();

	// Per-PointID acceptance flags + projected positions. ParallelFor writes to
	// disjoint slots so no synchronization is needed; the coalesce pass below walks
	// flags in PointID order to build PaintCache deterministically.
	TArray<uint8> Visible;
	Visible.SetNumZeroed(NumTexels);
	TArray<FVector2f> ProjPxs;
	ProjPxs.SetNumZeroed(NumTexels);

	UPreviewMesh* MeshPtr = PreviewMesh;
	const FVector CamPos = CapturedCameraPosition;
	const FVector CamFwd = CapturedCameraForward;
	const GS::FViewProjectionInfo ViewInfo = CapturedViewInfo;

	ParallelFor(NumTexels, [&](int PointID)
	{
		const GS::TexelPoint3d& Texel = Sampling[PointID];
		const FVector3d LocalPos = (FVector3d)Texel.SurfacePos;
		const FVector3d WorldPos = TargetTransform.TransformPosition(LocalPos);

		// Behind-camera cull (cheap, rejects ~half the mesh in a typical view).
		const FVector ToPointWS = (FVector)WorldPos - CamPos;
		const double FwdDot = FVector::DotProduct(ToPointWS, CamFwd);
		if (FwdDot <= 0.0) return;

		// Front-face cull on the source triangle's normal.
		if (SrcMesh->IsTriangle(Texel.TriangleID)) {
			const FVector3d LocalNormal = SrcMesh->GetTriNormal(Texel.TriangleID);
			const FVector3d WorldNormal = TargetTransform.TransformNormal(LocalNormal);
			if (FVector::DotProduct((FVector)WorldNormal, CamFwd) >= 0.0) return;
		}

		// Inside captured rect on the image plane?
		const FVector2d ProjPx2d = ViewInfo.WorldToPixel((FVector)WorldPos);
		const float PX = (float)ProjPx2d.X;
		const float PY = (float)ProjPx2d.Y;
		if (PX < RectMinX || PX > CapturedRectMaxPx.X) return;
		if (PY < RectMinY || PY > CapturedRectMaxPx.Y) return;

		// Visibility raycast: cast from the captured camera toward the world point.
		// If the closest hit lies inside the (point distance - 0.5%) zone, something
		// in front is occluding. Tolerance is relative so it scales with scene size
		// and lets near-coplanar adjacency through without leaking through the mesh.
		const FVector RayDir = ToPointWS.GetSafeNormal();
		const double PointDist = ToPointWS.Length();
		const FRay VisRay(CamPos, RayDir);
		FHitResult HitResult;
		if (!MeshPtr->FindRayIntersection(VisRay, HitResult)) return;
		if ((double)HitResult.Distance < PointDist * 0.995) return;

		Visible[PointID] = 1;
		ProjPxs[PointID] = FVector2f(PX, PY);
	});

	// Coalesce flags into a flat PaintCache + lookup map. Single-threaded so cache
	// insertion order is deterministic (matters for the index-stored undo entries).
	PaintCache.Reserve(1024);
	for (int PointID = 0; PointID < NumTexels; ++PointID) {
		if (Visible[PointID] == 0) continue;

		const FVector2f PPx = ProjPxs[PointID];
		const float U = (PPx.X - RectMinX) / RectW;
		const float V = (PPx.Y - RectMinY) / RectH;

		const FLinearColor StampLinear = SampleStampBandBilinear(
			StampPixels, StampW, CapturedActiveOffsetX, CapturedActiveOffsetY,
			CapturedActiveW, CapturedActiveH, U, V);

		const GS::Vector4f OrigGS = TextureEditCache.ColorCache->GetColor(PointID);
		const FLinearColor OriginalColor(OrigGS.X, OrigGS.Y, OrigGS.Z, OrigGS.W);

		FProjPaintPoint Entry;
		Entry.PointID = PointID;
		Entry.ProjPx = PPx;
		Entry.StampU = U;
		Entry.StampV = V;
		Entry.OriginalColor = OriginalColor;
		Entry.StampColor = StampLinear;
		Entry.Alpha = 0.0f;

		const int Index = PaintCache.Add(MoveTemp(Entry));
		PointIDToCacheIndex.Add(PointID, Index);
	}
}


void UCTProjectionBasedTexEditTool::RecomputeStampColorsAndReblend()
{
	if (PaintCache.Num() == 0) return;
	if (!IsActivePaintTextureValid()) return;
	if (!TextureEditCache.SurfaceCache || !TextureEditCache.ColorCache || !TextureEditCache.UpdateTracker) return;
	if (StampImage.SizeX <= 0 || StampImage.SizeY <= 0) return;

	const int StampW = StampImage.SizeX;
	const FColor* StampPixels = (const FColor*)StampImage.RawData.GetData();
	const GS::SurfaceTexelSampling& Sampling = TextureEditCache.SurfaceCache->Sampling;

	bool bImageModified = false;
	for (FProjPaintPoint& E : PaintCache) {
		const FLinearColor NewStamp = SampleStampBandBilinear(
			StampPixels, StampW, CapturedActiveOffsetX, CapturedActiveOffsetY,
			CapturedActiveW, CapturedActiveH, E.StampU, E.StampV);
		E.StampColor = NewStamp;

		const FLinearColor Blended = E.OriginalColor + (E.StampColor - E.OriginalColor) * E.Alpha;
		TextureEditCache.ColorCache->SetColor(E.PointID,
			GS::Vector4f(Blended.R, Blended.G, Blended.B, Blended.A));

		const FColor NewByte = ConvertToFColor(Blended);
		const GS::TexelPoint3d& Texel = Sampling[E.PointID];
		const int ImageIndex = Texel.PixelPos.Y * PaintTextureWidth + Texel.PixelPos.X;
		if (TextureColorBuffer4b.IsValidIndex(ImageIndex)
			&& TextureColorBuffer4b[ImageIndex] != NewByte)
		{
			TextureColorBuffer4b[ImageIndex] = NewByte;
			bImageModified = true;
		}
		TextureEditCache.UpdateTracker->MarkCell(Texel.PixelPos, 0xFF);
	}

	if (bImageModified) {
		TextureEditCache.UpdateTracker->EnumerateMaskedRegions(
			[&](const GS::AxisBox2i& Region) {
				PushRegionImageUpdate(Region.Min.X, Region.Min.Y, Region.CountX(), Region.CountY());
			});
		TextureEditCache.UpdateTracker->MarkAll(0);
	}
}


void UCTProjectionBasedTexEditTool::StampBrushAt(FVector2f BrushPx)
{
	if (!bHaveCapture || PaintCache.Num() == 0) return;
	if (!IsActivePaintTextureValid()) return;
	if (!TextureEditCache.SurfaceCache || !TextureEditCache.ColorCache || !TextureEditCache.UpdateTracker) return;
	if (!Settings) return;

	const float RadiusPx = (float)FMath::Max(1, Settings->BrushRadiusPx);
	const float Falloff = FMath::Clamp(Settings->BrushFalloff, 0.0f, 1.0f);
	const float Opacity = FMath::Clamp(Settings->BrushOpacity, 0.0f, 1.0f);
	const float RadiusSq = RadiusPx * RadiusPx;
	const float CoreRadius = RadiusPx * FMath::Max(0.0f, 1.0f - Falloff);

	const GS::SurfaceTexelSampling& Sampling = TextureEditCache.SurfaceCache->Sampling;
	bool bImageModified = false;

	for (FProjPaintPoint& E : PaintCache) {
		const float DX = E.ProjPx.X - BrushPx.X;
		const float DY = E.ProjPx.Y - BrushPx.Y;
		const float DistSq = DX * DX + DY * DY;
		if (DistSq > RadiusSq) continue;

		// Falloff weight w∈[0,1]: 1 inside the hard core, smoothstep down to 0 at the
		// outer edge. Falloff=0 → hard disk; Falloff=1 → smoothstep all the way to center.
		float w;
		if (Falloff <= 0.0f) {
			w = 1.0f;
		} else {
			const float Dist = FMath::Sqrt(DistSq);
			if (Dist <= CoreRadius) {
				w = 1.0f;
			} else {
				const float t = 1.0f - (Dist - CoreRadius) / (RadiusPx - CoreRadius);
				w = t * t * (3.0f - 2.0f * t);
			}
		}

		const float Deposit = Opacity * w;
		if (Deposit <= 0.0f) continue;

		// Skip transparent stamp pixels (ApplyCapture raycast misses inside the active
		// band). Leaves the texel at OriginalColor until a successful Generate fills
		// those pixels in (SD output is opaque → gate opens).
		if (E.StampColor.A <= 0.0f) continue;

		const float OldAlpha = E.Alpha;
		// Saturating paint: target Alpha can't be pushed past Opacity by repeat strokes
		// at low Opacity. Erase is the mirror: target Alpha can't be pushed below (1-Opacity).
		const float NewAlphaUnclamped = bStrokeIsErase
			? FMath::Min(OldAlpha, 1.0f - Deposit)
			: FMath::Max(OldAlpha, Deposit);
		const float NewAlpha = FMath::Clamp(NewAlphaUnclamped, 0.0f, 1.0f);
		if (NewAlpha == OldAlpha) continue;

		// First-touch capture for stroke undo. Stored once per (PointID, stroke).
		if (!StrokeOriginals.Contains(E.PointID)) {
			const GS::Vector4f Cur = TextureEditCache.ColorCache->GetColor(E.PointID);
			StrokeOriginals.Add(E.PointID,
				TPair<FLinearColor, float>(FLinearColor(Cur.X, Cur.Y, Cur.Z, Cur.W), OldAlpha));
		}

		E.Alpha = NewAlpha;
		const FLinearColor Blended = E.OriginalColor + (E.StampColor - E.OriginalColor) * NewAlpha;
		TextureEditCache.ColorCache->SetColor(E.PointID,
			GS::Vector4f(Blended.R, Blended.G, Blended.B, Blended.A));

		const FColor NewByte = ConvertToFColor(Blended);
		const GS::TexelPoint3d& Texel = Sampling[E.PointID];
		const int ImageIndex = Texel.PixelPos.Y * PaintTextureWidth + Texel.PixelPos.X;
		if (TextureColorBuffer4b.IsValidIndex(ImageIndex)
			&& TextureColorBuffer4b[ImageIndex] != NewByte)
		{
			TextureColorBuffer4b[ImageIndex] = NewByte;
			bImageModified = true;
		}
		TextureEditCache.UpdateTracker->MarkCell(Texel.PixelPos, 0xFF);
	}

	if (bImageModified) {
		TextureEditCache.UpdateTracker->EnumerateMaskedRegions(
			[&](const GS::AxisBox2i& Region) {
				PushRegionImageUpdate(Region.Min.X, Region.Min.Y, Region.CountX(), Region.CountY());
			});
		TextureEditCache.UpdateTracker->MarkAll(0);
	}
}


void UCTProjectionBasedTexEditTool::BeginBrushStroke(FVector2f PressPx, bool bErase)
{
	if (!bHaveCapture || PaintCache.Num() == 0) return;

	bIsStroking = true;
	bStrokeIsErase = bErase;
	StrokeOriginals.Empty();
	LastStampPx = PressPx;
	AccumStrokeDistancePx = 0.0f;
	HoverPx = PressPx;
	bHasHover = true;

	// Press always lays down one stamp so a tap-no-drag still paints.
	StampBrushAt(PressPx);
}


void UCTProjectionBasedTexEditTool::EndBrushStroke()
{
	if (!bIsStroking) return;

	if (StrokeOriginals.Num() > 0 && GetToolManager()) {
		TUniquePtr<FProjPaintStrokeChange> Change = MakeUnique<FProjPaintStrokeChange>();
		Change->Entries.Reserve(StrokeOriginals.Num());

		for (const TPair<int32, TPair<FLinearColor, float>>& Pair : StrokeOriginals) {
			const int32 PointID = Pair.Key;
			FProjPaintStrokeChange::Entry E;
			E.PointID = PointID;
			E.PreColor = Pair.Value.Key;
			E.PreAlpha = Pair.Value.Value;

			const int32* CacheIdx = PointIDToCacheIndex.Find(PointID);
			if (CacheIdx && PaintCache.IsValidIndex(*CacheIdx)) {
				const FProjPaintPoint& Pt = PaintCache[*CacheIdx];
				E.PostAlpha = Pt.Alpha;
				E.PostColor = Pt.OriginalColor + (Pt.StampColor - Pt.OriginalColor) * Pt.Alpha;
			} else {
				// Cache was torn down mid-stroke (unusual) — degenerate entry, undo
				// becomes a no-op for this point but won't crash.
				E.PostAlpha = E.PreAlpha;
				E.PostColor = E.PreColor;
			}

			Change->Entries.Add(MoveTemp(E));
		}

		const FText Label = bStrokeIsErase
			? LOCTEXT("EraseStroke", "Erase Projection")
			: LOCTEXT("PaintStroke", "Paint Projection");
		GetToolManager()->EmitObjectChange(this, MoveTemp(Change), Label);
	}

	StrokeOriginals.Empty();
	bIsStroking = false;
	AccumStrokeDistancePx = 0.0f;
}


void UCTProjectionBasedTexEditTool::UndoRedoStroke(const FProjPaintStrokeChange& Change, bool bRevert)
{
	if (!IsActivePaintTextureValid()) return;
	if (!TextureEditCache.ColorCache || !TextureEditCache.UpdateTracker) return;

	const GS::SurfaceTexelSampling* SamplingPtr = TextureEditCache.SurfaceCache
		? &TextureEditCache.SurfaceCache->Sampling
		: nullptr;

	bool bImageModified = false;

	for (const FProjPaintStrokeChange::Entry& E : Change.Entries) {
		const FLinearColor& TargetColor = bRevert ? E.PreColor : E.PostColor;
		const float TargetAlpha = bRevert ? E.PreAlpha : E.PostAlpha;

		TextureEditCache.ColorCache->SetColor(E.PointID,
			GS::Vector4f(TargetColor.R, TargetColor.G, TargetColor.B, TargetColor.A));

		if (SamplingPtr) {
			const GS::TexelPoint3d& Texel = (*SamplingPtr)[E.PointID];
			const FColor NewByte = ConvertToFColor(TargetColor);
			const int ImageIndex = Texel.PixelPos.Y * PaintTextureWidth + Texel.PixelPos.X;
			if (TextureColorBuffer4b.IsValidIndex(ImageIndex)
				&& TextureColorBuffer4b[ImageIndex] != NewByte)
			{
				TextureColorBuffer4b[ImageIndex] = NewByte;
				bImageModified = true;
			}
			TextureEditCache.UpdateTracker->MarkCell(Texel.PixelPos, 0xFF);
		}

		// Restore PaintCache.Alpha so a subsequent stroke continues from the undone
		// state. Skip if the cache was Reset between the stroke and the undo (the
		// color restore via ColorCache is still correct in that case).
		if (const int32* CacheIdx = PointIDToCacheIndex.Find(E.PointID)) {
			if (PaintCache.IsValidIndex(*CacheIdx)) {
				PaintCache[*CacheIdx].Alpha = TargetAlpha;
			}
		}
	}

	if (bImageModified && SamplingPtr) {
		TextureEditCache.UpdateTracker->EnumerateMaskedRegions(
			[&](const GS::AxisBox2i& Region) {
				PushRegionImageUpdate(Region.Min.X, Region.Min.Y, Region.CountX(), Region.CountY());
			});
		TextureEditCache.UpdateTracker->MarkAll(0);
	} else if (!SamplingPtr) {
		// Defensive: if the sampling has been torn down we can't compute pixel rects,
		// so push the whole image. Rare path.
		PushFullImageUpdate();
	}
}


void UCTProjectionBasedTexEditTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	UCTRuntimeBaseTextureEditTool::RegisterActions(ActionSet);

	// 'V' toggles the captured-stamp HUD overlay. Tool-scoped (active-tool-only) so it
	// won't conflict with any future global 'V' binding.
	ActionSet.RegisterAction(this,
		(int32)EStandardToolActions::BaseClientDefinedActionID + 1000,
		TEXT("ToggleProjPreview"),
		LOCTEXT("ToggleProjPreview", "Toggle Projection Preview"),
		LOCTEXT("ToggleProjPreviewTip", "Toggle the captured-stamp HUD overlay"),
		EModifierKey::None, EKeys::V,
		[this]() {
			if (Settings) Settings->bShowPreview = !Settings->bShowPreview;
		});
}


void UCTProjectionBasedTexEditTool::RecallCapturedCamera()
{
	if (!bHaveCapture) {
		GetToolManager()->DisplayMessage(
			LOCTEXT("NoCaptureRecall", "Capture first — no view to recall."),
			EToolMessageLevel::UserWarning);
		return;
	}
	if (!SetActiveCamera(GS::GetToolsWorld(), CapturedCameraPosition, CapturedCameraRotation)) {
		UE_LOG(LogTemp, Warning,
			TEXT("UCTProjectionBasedTexEditTool::RecallCapturedCamera: no active player controller/pawn"));
	}
}


void UCTProjectionBasedTexEditTool::UpdateStampPreviewTextureFromImage()
{
	if (StampImage.SizeX <= 0 || StampImage.SizeY <= 0) {
		StampPreviewTexture = nullptr;
		return;
	}
	const int W = StampImage.SizeX;
	const int H = StampImage.SizeY;

	// (Re)allocate when dimensions change. CreateTransient + UpdateResource is the same
	// upload path the stamp tool uses for its preview texture.
	if (!StampPreviewTexture
		|| (int)StampPreviewTexture->GetSizeX() != W
		|| (int)StampPreviewTexture->GetSizeY() != H)
	{
		UTexture2D* NewTexture = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
		NewTexture->SRGB = 1;
		NewTexture->Filter = TF_Bilinear;
		NewTexture->AddressX = TA_Clamp;
		NewTexture->AddressY = TA_Clamp;
		NewTexture->NeverStream = true;
		StampPreviewTexture = NewTexture;
	}

	FTexture2DMipMap& Mip = StampPreviewTexture->GetPlatformData()->Mips[0];
	if (void* Dst = Mip.BulkData.Lock(LOCK_READ_WRITE)) {
		FMemory::Memcpy(Dst, StampImage.RawData.GetData(), (int64)W * (int64)H * sizeof(FColor));
	}
	Mip.BulkData.Unlock();
	StampPreviewTexture->UpdateResource();
}


#undef LOCTEXT_NAMESPACE
