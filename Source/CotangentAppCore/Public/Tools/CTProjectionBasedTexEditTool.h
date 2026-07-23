#pragma once

#include "Tools/CTRuntimeBaseTextureEditTool.h"
#include "InteractiveToolBuilder.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"

#include "Util/TextureEditCache.h"

#include "ImageCore.h"

#include "CTProjectionBasedTexEditTool.generated.h"

class UWorld;
class UMaterialInterface;
class UTexture2D;


/**
 * Flat enumeration of the image-edit backends the tool can dispatch to. Each entry
 * maps inside ApplyEdit() onto the appropriate hosted-model/subsystem combination:
 *
 *   SD_* entries route through UStableDiffusionCppSubsystem (local diffusion via
 *   leejet/stable-diffusion.cpp). FluxKlein4B is commercial-friendly (Apache-2.0);
 *   FluxKontextDev is image-edit specialized but non-commercial (FLUX.1-dev license).
 *
 *   Fal_* entries route through UFalAISubsystem (remote HTTP to fal.ai). The API
 *   key must be populated on the subsystem before Generate is clicked; no per-call
 *   weight download (the model lives on Fal's servers).
 *
 * Kept here rather than in either subsystem so the tool's dropdown can list every
 * available backend with one switch and the subsystems stay independent.
 */
enum class ECTImgEditSource : uint8
{
	SD_FluxKlein4B,         // local, Apache-2.0, fast 4-step Flux
	SD_FluxKontextDev,      // local, non-commercial (FLUX.1-dev), edit-specialized
	Fal_NanoBananaProEdit,  // remote, Google Nano Banana Pro hosted on Fal
	Fal_NanoBanana2Edit,    // remote, Google Nano Banana 2 hosted on Fal
};


UCLASS()
class COTANGENTAPPCORE_API UCTProjectionBasedTexEditToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Text prompt fed to the diffusion model when Generate runs. */
	UPROPERTY()
	FString PromptText = TEXT("(image-edit prompt goes here)");

	/** Longest edge of the captured stamp image, in pixels. The other edge is scaled to
	  * match the drag-rect's aspect ratio. Larger values give a sharper capture but cost
	  * more raycasts and more SD memory. */
	UPROPERTY(EditAnywhere, Category = "Capture", meta = (ClampMin = 64, ClampMax = 2048))
	int CaptureResolution = 512;

	/** Show the locked-in captured rect outline in the viewport after Capture. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bShowCapturedRect = true;

	/** Overlay the captured / generated stamp on top of the captured rect in the viewport.
	  * Active band only — padding is never drawn. Toggleable via the 'V' hotkey. */
	UPROPERTY(EditAnywhere, Category = "Preview")
	bool bShowPreview = true;

	/** Opacity of the captured-stamp HUD overlay. 0 = invisible, 1 = fully opaque. */
	UPROPERTY(EditAnywhere, Category = "Preview", meta = (ClampMin = 0.0, ClampMax = 1.0))
	float PreviewOpacity = 0.6f;

	/** Brush radius in viewport pixels. The brush distance check is done on the image
	  * plane (cached projected positions), not on the 3D surface. */
	UPROPERTY(EditAnywhere, Category = "Brush", meta = (ClampMin = 1, ClampMax = 500))
	int BrushRadiusPx = 50;

	/** Soft-edge fraction. 0 = hard disk (binary), 1 = fully smooth (alpha tapers from
	  * center to edge). Falloff weight at radius r∈[0,1] from center is smoothstep over
	  * the outer Falloff fraction of the brush. */
	UPROPERTY(EditAnywhere, Category = "Brush", meta = (ClampMin = 0.0, ClampMax = 1.0))
	float BrushFalloff = 0.25f;

	/** Per-stamp opacity cap. Paint strokes are saturating: alpha = max(alpha, Opacity * w);
	  * repeating a stroke at low Opacity won't push alpha past Opacity. Erase (shift+stroke)
	  * is symmetric: alpha = min(alpha, 1 - Opacity * w). */
	UPROPERTY(EditAnywhere, Category = "Brush", meta = (ClampMin = 0.0, ClampMax = 1.0))
	float BrushOpacity = 1.0f;
};


UCLASS()
class COTANGENTAPPCORE_API UCTProjectionBasedTexEditToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	UCTProjectionBasedTexEditToolBuilder();

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;

	//! Soft path to the source material used for the live paint preview MID.
	//! Material must expose a Texture2D parameter named "BaseColor".
	UPROPERTY()
	FSoftObjectPath SourceMaterialPath;

	UPROPERTY()
	int InitialTextureSize = 2048;
};


/**
 * Projection-based texture-edit tool. User drags a screen-space rectangle on the viewport;
 * Capture raycasts through every pixel in that rectangle to sample the underlying paint
 * texture into an FImage. Prompt + Generate run a diffusion image-to-image edit on the
 * captured rectangle (same SD pipeline as UCTStampBasedEditTool). Apply projects each
 * texel back through the *captured* view, and texels whose projection lands inside the
 * locked-in rectangle pick up the (possibly edited) stamp pixels and are composited onto
 * the paint texture. The capture view is frozen at Capture time so the user can rotate
 * the camera to inspect the result before Apply without invalidating the projection.
 */
UCLASS()
class COTANGENTAPPCORE_API UCTProjectionBasedTexEditTool : public UCTRuntimeBaseTextureEditTool,
	public IClickBehaviorTarget, public IClickDragBehaviorTarget,
	public IHoverBehaviorTarget,
	public IBehaviorRegistrar
{
	GENERATED_BODY()

	// Custom undo entry needs to call UndoRedoStroke; it lives outside the class so a
	// friendship is cleaner than promoting that method to public.
	friend struct FProjPaintStrokeChange;

public:
	UCTProjectionBasedTexEditTool();

	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void Render(IToolsContextRenderAPI* RenderAPI) override;
	virtual void DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI) override;
	virtual void ResetToDefaults() override;
	virtual void RegisterActions(FInteractiveToolActionSet& ActionSet) override;

	// IClickBehaviorTarget — accept all clicks so UGSClickOrDragInputBehavior engages on
	// press anywhere in the viewport (the rect / brush are in screen space, not anchored
	// to the mesh). Click-only (no-drag) is a no-op for us.
	virtual FInputRayHit IsHitByClick(const FInputDeviceRay& ClickPos) override;
	virtual void OnClicked(const FInputDeviceRay& ClickPos) override {}

	// IClickDragBehaviorTarget
	virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay& PressPos) override;
	virtual void OnClickPress(const FInputDeviceRay& PressPos) override;
	virtual void OnClickDrag(const FInputDeviceRay& DragPos) override;
	virtual void OnClickRelease(const FInputDeviceRay& ReleasePos) override;
	virtual void OnTerminateDragSequence() override;
	virtual void OnUpdateModifierState(int ModifierID, bool bIsOn) override;

	// IHoverBehaviorTarget — drives the brush-cursor circle. Accepts any hover so the
	// circle follows the mouse even off-mesh (we're drawing in screen space).
	virtual FInputRayHit BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos) override;
	virtual void OnBeginHover(const FInputDeviceRay& DevicePos) override;
	virtual bool OnUpdateHover(const FInputDeviceRay& DevicePos) override;
	virtual void OnEndHover() override;

	// IBehaviorRegistrar
	virtual void RegisterInputBehavior(UInputBehavior* Behavior, void* Source) { AddInputBehavior(Behavior, Source); }

	//! For each pixel in the locked-in captured rect, raycast through the viewport to the
	//! preview mesh and sample the active paint texture at the hit's UV. Misses are written
	//! as alpha=0 so the cache visibility pass leaves the underlying texture alone for
	//! off-mesh stamp pixels. Freezes the current view (CapturedViewInfo / CapturedCamera*)
	//! and the rect bounds (CapturedRectMin/MaxPx) so paint strokes use the same projection
	//! even after the user has rotated the camera. Builds PaintCache as the final step —
	//! after Capture the tool implicitly switches into brush-paint mode. Sets bHaveCapture
	//! on success; no-op without a current drag-rect or paint texture.
	void ApplyCapture();

	//! Run an image-to-image diffusion edit on CapturedImage using Settings->PromptText.
	//! On success, writes the model output (resized to the captured stamp's dimensions)
	//! into GeneratedImage, recomposes StampImage, re-samples each PaintCache entry's
	//! StampColor, and re-blends every painted texel against its existing alpha so prior
	//! strokes are preserved against the new generation.
	void ApplyEdit();

	//! Discard CapturedImage / GeneratedImage / StampImage, the locked rect, and the
	//! PaintCache. Clears bHaveCapture so the tool returns to rect-drag mode. Leaves the
	//! live drag-rect alone so the user can re-Capture in place. Does NOT revert the
	//! paint-texture content already committed by prior strokes — that's undo's job.
	void Reset();

	//! Common backend-agnostic landing for an image-edit result. Resizes Result to the
	//! captured stamp's dimensions, sets GeneratedImage, recomposes the stamp image, and
	//! reblends every PaintCache entry against the new stamp content. Shared by the SD
	//! and Fal completion callbacks so both backends share the post-receive pipeline.
	void OnEditResultReceived(const FImage& Result);

	//! Run RMBG-1.4 (via UONNXProcessingCppSubsystem) on the current GeneratedImage to
	//! key out the background. The returned BGRA8 image keeps the RGB and writes the
	//! predicted foreground mask into alpha (0=background, 255=foreground), then lands
	//! through OnEditResultReceived so the stamp/paint pipeline picks it up. Background
	//! texels (StampColor.A == 0) are subsequently skipped by the brush. No-op without a
	//! generation result or while another async op is in flight. Sets bRemoveBgInFlight.
	void RemoveGeneratedBackground();

	//! True between RemoveGeneratedBackground() and its result callback. Public so the
	//! ToolUI can gate / animate the Remove Background button while the ONNX pass runs.
	bool bRemoveBgInFlight = false;

	//! Move the active runtime camera (player-controller pawn + control-rotation) back to
	//! the position and rotation that were frozen at the last successful ApplyCapture.
	//! No-op without a capture. Useful for inspecting the Apply result from the same angle.
	void RecallCapturedCamera();

	//! True between RequestImgEdit() and its result callback. Public so the ToolUI can gate
	//! the Generate button while a request is in flight. Backend-agnostic — covers both
	//! the local StableDiffusionCpp path and the remote FalAI path.
	bool bEditInFlight = false;

	//! Backend that will be invoked by ApplyEdit. Read by the ToolUI's Source dropdown.
	//! SD_* entries route through UStableDiffusionCppSubsystem (local); Fal_* entries
	//! route through UFalAISubsystem (remote HTTP — requires API key set on the subsystem).
	//! Not persisted across tool sessions (not a UENUM, so no UPROPERTY round-trip).
	ECTImgEditSource EditSource = ECTImgEditSource::SD_FluxKlein4B;

	//! True after a successful ApplyCapture; cleared by Reset() and on source-material change.
	//! When true, the tool is in brush-paint mode (click-drag deposits stamps onto PaintCache);
	//! when false, click-drag draws the capture rectangle.
	bool bHaveCapture = false;

public:
	//! One entry per visible front-facing texel inside the captured rect at Capture time.
	//! Maintained by BuildPaintCache (built once per Capture, never mutated by strokes
	//! except for Alpha). StampColor is re-sampled by RecomputeStampColorsAndReblend
	//! after each Generate so prior strokes survive against the new stamp image.
	struct FProjPaintPoint
	{
		int32 PointID = -1;
		FVector2f ProjPx = FVector2f(0, 0);                // image-plane position (raw viewport px)
		float StampU = 0.0f;                               // normalized sample U within the captured active band [0,1]
		float StampV = 0.0f;                               // normalized sample V within the captured active band [0,1]
		FLinearColor OriginalColor = FLinearColor::Black;  // pre-projection texel color
		FLinearColor StampColor = FLinearColor::Black;     // current projected color
		float Alpha = 0.0f;                                // 0 = original, 1 = projection
	};

	UPROPERTY()
	TObjectPtr<UCTProjectionBasedTexEditToolSettings> Settings;

	//! Built by BuildPaintCache(); cleared by Reset / OnPreActiveSourceMaterialChanging.
	//! Stroke stamps read/write Alpha here and recompute the visible texel color from
	//! lerp(OriginalColor, StampColor, Alpha). One entry per cached texel.
	TArray<FProjPaintPoint> PaintCache;

	//! PointID → index into PaintCache. Rebuilt alongside PaintCache. Used by stroke-stamp
	//! lookups in the inner loop and by UndoRedoStroke to find cache entries for alpha
	//! revert. Empty when PaintCache is empty.
	TMap<int32, int32> PointIDToCacheIndex;

	//! User drag-rect in viewport-pixel coordinates. Updated live by OnClickPress/Drag/Release.
	//! RectStartPx is the press point, RectEndPx the current/release point. bIsDrawingRect
	//! tracks the active drag state for DrawHUD; bHaveRect is true once a release has
	//! happened with a non-zero-area rect. Only meaningful in rect-drag mode (bHaveCapture==false).
	FVector2f RectStartPx = FVector2f(0, 0);
	FVector2f RectEndPx = FVector2f(0, 0);
	bool bIsDrawingRect = false;
	bool bHaveRect = false;

	//! Brush-cursor hover position (raw viewport pixels), set by IHoverBehaviorTarget callbacks.
	//! Drives the DrawHUD brush-circle overlay when bHaveCapture is true.
	FVector2f HoverPx = FVector2f(0, 0);
	bool bHasHover = false;

	//! Latest shift-modifier state from the click-drag / hover behaviors. Drives the
	//! paint-vs-erase choice when a stroke begins.
	bool bShiftDown = false;

	//! True between OnClickPress(brush-mode) and OnClickRelease / OnTerminateDragSequence.
	//! bStrokeIsErase is latched at press time so the modifier can't flip mid-stroke.
	//! LastStampPx + AccumStrokeDistancePx implement pixel-distance spacing along the drag.
	bool bIsStroking = false;
	bool bStrokeIsErase = false;
	FVector2f LastStampPx = FVector2f(0, 0);
	float AccumStrokeDistancePx = 0.0f;

	//! Composed CPU image for the stamp. Direct copy of GeneratedImage when present, else
	//! CapturedImage. Square (LongEdge × LongEdge) — the captured rect content lives in a
	//! centered band defined by CapturedActiveOffset/Size, with the surrounding padding
	//! black. BuildPaintCache + RecomputeStampColors sample only the active band, so the
	//! padding never gets composited. BGRA8 / sRGB.
	FImage StampImage;

	//! Captured texture pixels, populated by ApplyCapture. Square (LongEdge × LongEdge);
	//! the actual rect contents are written into a centered band of size
	//! CapturedActiveW × CapturedActiveH at offset (CapturedActiveOffsetX, CapturedActiveOffsetY).
	//! Padding pixels outside that band are solid black so the SD round-trip never sees a
	//! non-square aspect (avoiding the model's internal stretch). BGRA8 / sRGB.
	FImage CapturedImage;

	//! Diffusion-edit result, populated by ApplyEdit's async callback. Square at the same
	//! LongEdge × LongEdge dimensions as CapturedImage (uniform square→square resize of the
	//! model output — no aspect distortion). Empty until the first successful Generate; in
	//! that state RecomposeStampImage just copies CapturedImage straight through.
	FImage GeneratedImage;

	//! Locked-in rect bounds (min < max) at the time of the most recent successful Capture.
	//! Differ from RectStartPx/EndPx in that the live rect can be redrawn after Capture
	//! without losing the locked Apply projection. Valid while bHaveCapture is true.
	FVector2f CapturedRectMinPx = FVector2f(0, 0);
	FVector2f CapturedRectMaxPx = FVector2f(0, 0);

	//! Size + origin of the rect-content band inside the square Captured/Generated/StampImage.
	//! The captured rect's aspect ratio is preserved by writing only into this band; the
	//! rest of the stamp image is solid black. Frozen at Capture time alongside the rect /
	//! view info so Apply can map captured-rect texels back into the same band.
	int CapturedActiveOffsetX = 0;
	int CapturedActiveOffsetY = 0;
	int CapturedActiveW = 0;
	int CapturedActiveH = 0;

	//! Snapshot of LastViewInfo at OnCapture time. BuildPaintCache uses this to project
	//! texels into the locked rect even after the camera has moved.
	GS::FViewProjectionInfo CapturedViewInfo;

	//! Camera state snapshot at Capture time. Position + Rotation drive RecallCapturedCamera;
	//! Forward (derived from Rotation) drives the BuildPaintCache front-face filter.
	FVector CapturedCameraPosition = FVector::ZeroVector;
	FRotator CapturedCameraRotation = FRotator::ZeroRotator;
	FVector CapturedCameraForward = FVector::ForwardVector;

	//! Transient GPU texture mirroring StampImage for the HUD preview overlay. Allocated /
	//! resized in UpdateStampPreviewTextureFromImage() on each Capture / Generate; released
	//! on Shutdown / Reset / source-material change. UPROPERTY keeps it from being GC'd
	//! while the tool is alive.
	UPROPERTY()
	TObjectPtr<UTexture2D> StampPreviewTexture;

protected:
	virtual void OnActiveTargetTextureInitialized() override;
	virtual void OnPreActiveSourceMaterialChanging() override;
	virtual void ApplyTextureEditDelta(const FTextureEditDelta& Delta, bool bRevert) override;

	//! UV/texel/dirty-mask caches for the active paint texture. Rebuilt on each
	//! OnActiveTargetTextureInitialized; reset on OnPreActiveSourceMaterialChanging.
	FTextureEditCache TextureEditCache;

	//! Rebuild StampImage as either a straight copy of GeneratedImage (when populated) or
	//! a copy of CapturedImage (when not). No falloff, no blend center — the user has
	//! explicitly asked for the plain version pending a later, more complex composite.
	//! Refreshes StampPreviewTexture so the HUD overlay stays in sync.
	void RecomposeStampImage();

	//! Allocate (or resize) StampPreviewTexture to match StampImage and upload StampImage's
	//! BGRA8 pixels to mip 0. Releases the texture when StampImage is empty. Called from
	//! RecomposeStampImage so the HUD draw in DrawHUD never lags the CPU StampImage.
	void UpdateStampPreviewTextureFromImage();

	//! Walk every per-texel sample inside the captured rect; for each one that's
	//! front-facing and visible (raycast-confirmed) from the captured camera, add a
	//! PaintCache entry sampling its StampImage source and capturing its current texel
	//! color as OriginalColor. Visible Alpha starts at 0. ParallelFor over sample IDs;
	//! results are coalesced single-threaded. Clears any prior cache state.
	void BuildPaintCache();

	//! After a successful Generate (StampImage has changed), re-sample each PaintCache
	//! entry's StampColor from the new StampImage and re-blend it against its existing
	//! Alpha. Writes the new colors into ColorCache + TextureColorBuffer4b and pushes
	//! region updates. Does not emit an undo change (Generate-driven recoloring is
	//! considered part of the generation, not a stroke).
	void RecomputeStampColorsAndReblend();

	//! Deposit one brush stamp centered on BrushPx into PaintCache (Alpha update) and
	//! the live texture buffers (color update). Uses Settings->BrushRadiusPx /
	//! BrushFalloff / BrushOpacity and the current stroke direction (bStrokeIsErase).
	//! Records first-touch (PreColor, PreAlpha) into StrokeOriginals so the stroke-end
	//! change can revert correctly. No-op if PaintCache is empty.
	void StampBrushAt(FVector2f BrushPx);

	//! Begin a stroke at PressPx with the given erase flag. Initializes accumulators and
	//! emits the first stamp.
	void BeginBrushStroke(FVector2f PressPx, bool bErase);

	//! Finalize the active stroke. If any points were touched, builds an FProjPaintStrokeChange
	//! covering all of them and emits it via EmitObjectChange. Clears the stroke state.
	void EndBrushStroke();

	//! Replay or revert a stored stroke change. Writes (bRevert ? PreColor : PostColor) into
	//! ColorCache + TextureColorBuffer4b for each entry, restores PaintCache.Alpha if the
	//! cache is still valid for the entry's PointID, and pushes region updates. Called by
	//! FProjPaintStrokeChange::Apply / Revert (and so must be public — friended otherwise).
	void UndoRedoStroke(const struct FProjPaintStrokeChange& Change, bool bRevert);

	//! Write RectStartPx/EndPx into (min, max) order. Used by DrawHUD and Capture/Apply
	//! so the rect direction the user drew doesn't matter.
	void GetSortedRectPx(FVector2f& OutMin, FVector2f& OutMax) const;

	//! Per-stroke first-touch (PreColor, PreAlpha) per PointID. Built during the stroke
	//! (StampBrushAt inserts the first time it modifies a given point); consumed by
	//! EndBrushStroke to author the undo change. Cleared at stroke end.
	TMap<int32, TPair<FLinearColor, float>> StrokeOriginals;
};
