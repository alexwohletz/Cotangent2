#pragma once

#include "Tools/CTRuntimeBaseTextureEditTool.h"
#include "InteractiveToolBuilder.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"

#include "Util/TextureEditCache.h"

#include "ImageCore.h"

#include "CTStampBasedEditTool.generated.h"

class UWorld;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UPreviewMesh;
class UTexture2D;

namespace GS { class FMeshDecalROI; }


UCLASS()
class COTANGENTAPPCORE_API UCTStampBasedEditToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Radius of the stamp patch as a fraction of the mesh's largest bounding-box axis. */
	UPROPERTY(EditAnywhere, Category = "Stamp", meta = (ClampMin = 0.1, ClampMax = 1.0))
	float StampRadius = 0.1f;

	/** Rotation of the stamp patch around the surface normal, in degrees. */
	UPROPERTY(EditAnywhere, Category = "Stamp", meta = (ClampMin = -180, ClampMax = 180))
	float StampRotation = 0.0f;

	/** Text prompt fed to the diffusion model when ApplyEdit() runs. */
	UPROPERTY()
	FString PromptText = TEXT("(image-edit prompt goes here)");

	/** Inside this radius (fraction of stamp half-size) the blend is 100% generated image. */
	UPROPERTY(EditAnywhere, Category = "Stamp", meta = (ClampMin = 0.0, ClampMax = 1.0))
	float BlendInnerRadius = 0.5f;

	/** Width of the smoothstep falloff past the inner radius, in the same units. The
	  * blend reaches 100% captured image at InnerRadius + FalloffWidth. */
	UPROPERTY(EditAnywhere, Category = "Stamp", meta = (ClampMin = 0.0, ClampMax = 1.0))
	float BlendFalloffWidth = 0.4f;

	/** Show the Center point in the viewport. */
	UPROPERTY(EditAnywhere, Category = Debug)
	bool bShowCenter = true;
};


UCLASS()
class COTANGENTAPPCORE_API UCTStampBasedEditToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	UCTStampBasedEditToolBuilder();

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;

	//! Soft path to the source material used for the live paint preview MID.
	//! Material must expose a Texture2D parameter named "BaseColor".
	UPROPERTY()
	FSoftObjectPath SourceMaterialPath;

	//! Soft path to the material used for the ROI stamp-preview MID. Material must expose
	//! a Texture2D parameter named "BaseColor".
	UPROPERTY()
	FSoftObjectPath StampPreviewMaterialPath;

	//! Soft path to the material used for the post-capture ROI MID (swapped in once a
	//! capture has run). Material must expose a Texture2D parameter named "BaseColor".
	UPROPERTY()
	FSoftObjectPath PostCaptureMaterialPath;

	UPROPERTY()
	int InitialTextureSize = 2048;
};


/**
 * Surface-point texture-edit tool. Click positions a Center point on the target mesh;
 * click-drag continuously updates it. The ROI preview mesh shows the stamp rectangle
 * live during positioning. Apply procedurally edits texels whose stamp UV lies inside
 * the [0,1]x[0,1] rectangle; the current implementation paints them solid red.
 */
UCLASS()
class COTANGENTAPPCORE_API UCTStampBasedEditTool : public UCTRuntimeBaseTextureEditTool,
	public IClickBehaviorTarget, public IClickDragBehaviorTarget, public IBehaviorRegistrar
{
	GENERATED_BODY()
public:
	UCTStampBasedEditTool();

	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void Render(IToolsContextRenderAPI* RenderAPI) override;
	virtual void ResetToDefaults() override;

	// IClickBehaviorTarget
	virtual FInputRayHit IsHitByClick(const FInputDeviceRay& ClickPos) override;
	virtual void OnClicked(const FInputDeviceRay& ClickPos) override;

	// IClickDragBehaviorTarget
	virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay& PressPos) override;
	virtual void OnClickPress(const FInputDeviceRay& PressPos) override;
	virtual void OnClickDrag(const FInputDeviceRay& DragPos) override;
	virtual void OnClickRelease(const FInputDeviceRay& ReleasePos) override;
	virtual void OnTerminateDragSequence() override;
	virtual void OnUpdateModifierState(int ModifierID, bool bIsOn) override;

	// IBehaviorRegistrar
	virtual void RegisterInputBehavior(UInputBehavior* Behavior, void* Source) { AddInputBehavior(Behavior, Source); }

	//! Composite StampImage onto the active paint texture for every ROI texel whose
	//! stamp UV lies inside the inscribed unit-square region (with a small UV-space
	//! buffer to avoid bilinear bleed from the alpha=0 border). Pushes affected regions
	//! to the GPU on success and emits an FTextureEditChange so undo/redo can replay the
	//! edit. No-op when there is no ROI / paint texture / StampImage isn't ready.
	void ApplyStamp();

	//! Sample the active paint texture (via TextureEditCache) at every ROI texel and write
	//! the result into StampImage at the corresponding stamp-UV pixel, then refresh the GPU
	//! preview texture. The 2-pixel alpha=0 border is preserved. No-op without an active ROI /
	//! paint texture / initialized StampImage.
	//!
	//! When bClearGenerated is true (the default, used for the explicit user-initiated Capture
	//! button), GeneratedImage is dropped so the blend resets to no-edit-on-top. When false
	//! (used when auto-recapturing after a reposition drag) the existing GeneratedImage is
	//! preserved so the user can stamp the same generated edit at multiple locations.
	void ApplyCapture(bool bClearGenerated = true);

	//! Run an image-to-image diffusion edit on StampImage using Settings->PromptText.
	//! Sends the current stamp pixels (BGRA8/sRGB) to UFalAISubsystem::RequestImgEdit
	//! and, when the result returns on the game thread, resizes it back to the stamp dimensions
	//! and writes the interior pixels of StampImage in-place, then refreshes the GPU preview
	//! texture — the 2-pixel alpha=0 border is preserved so the existing UV clamp region around
	//! the patch is not disturbed. No-op when prompt is empty, a previous edit is still in flight,
	//! or the Fal.ai subsystem is unavailable / has no API key.
	void ApplyEdit();

	//! Discard the current capture and generated result and revert to the initial
	//! grey-with-alpha-border preview, including swapping the ROI override material back
	//! to the pre-capture StampPreviewMID. Clears bHaveCapture so the Generate/Apply
	//! buttons disable until the user captures again.
	void Reset();

	//! True between RequestImgEdit() and its result callback. Public so the ToolUI can gate
	//! the Generate button while a request is in flight (preventing duplicate enqueues).
	bool bEditInFlight = false;

	//! True after a successful ApplyCapture; cleared by Reset() and on source-material change.
	//! Used by the ToolUI to gate the Generate and Apply buttons until a capture exists.
	bool bHaveCapture = false;

	//! True when the current StampImage represents content the user has not yet baked via
	//! ApplyStamp. Set whenever RecomposeStampImage produces a new result (capture, generate,
	//! blend-param/center change, patch reposition); cleared by ApplyStamp / Reset /
	//! OnPreActiveSourceMaterialChanging. Used by Shutdown(Accept) to auto-bake an
	//! unapplied stamp before committing the painted texture.
	bool bHaveUnappliedStamp = false;

public:
	UPROPERTY()
	TObjectPtr<UCTStampBasedEditToolSettings> Settings;

	//! Submesh of the local-param ROI around Center. Receives StampPreviewMID as an override
	//! material so the user can see the stamp rectangle live while positioning.
	UPROPERTY()
	TObjectPtr<UPreviewMesh> ROIPreviewMesh;

	//! Parent material for StampPreviewMID, loaded from StampPreviewMaterialPath in the builder.
	UPROPERTY()
	TObjectPtr<UMaterialInterface> StampPreviewSourceMaterial;

	//! Parent material for PostCaptureStampMID, loaded from PostCaptureMaterialPath in the
	//! builder. Falls back to StampPreviewSourceMaterial if not set.
	UPROPERTY()
	TObjectPtr<UMaterialInterface> PostCaptureSourceMaterial;

	//! MID created from StampPreviewSourceMaterial; its BaseColor parameter is bound to StampPreviewTexture.
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> StampPreviewMID;

	//! Override material swapped onto ROIPreviewMesh once ApplyCapture has run. Created from
	//! PostCaptureSourceMaterial and configured with the same StampPreviewTexture / MRS scalars
	//! as StampPreviewMID.
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> PostCaptureStampMID;

	//! Transient texture bound to StampPreviewMID's BaseColor for live preview of the stamp
	//! area. GPU mirror of StampImage; refreshed via UpdateStampPreviewTextureFromImage().
	UPROPERTY()
	TObjectPtr<UTexture2D> StampPreviewTexture;

	//! Composed CPU image for the stamp. Built by RecomposeStampImage as a radial blend of
	//! CapturedImage and GeneratedImage; this is what ApplyStamp composites onto the mesh
	//! and what StampPreviewTexture mirrors to the GPU. BGRA8 / sRGB.
	FImage StampImage;

	//! Captured texture pixels, populated by ApplyCapture. The "original" layer of the
	//! StampImage radial blend. BGRA8 / sRGB, same dimensions as StampImage. Initialized
	//! at Setup to match StampImage so the blend has a valid base before the first capture.
	FImage CapturedImage;

	//! Diffusion-edit result, populated by ApplyEdit's async callback. The "generated"
	//! layer of the StampImage radial blend. BGRA8 / sRGB, same dimensions as StampImage
	//! once populated. Empty (SizeX/Y == 0) until the first successful ApplyEdit; in that
	//! state RecomposeStampImage falls back to copying CapturedImage straight through.
	FImage GeneratedImage;

protected:
	virtual void OnActiveTargetTextureInitialized() override;
	virtual void OnPreActiveSourceMaterialChanging() override;
	virtual void ApplyTextureEditDelta(const FTextureEditDelta& Delta, bool bRevert) override;

	bool bHaveCenter = false;
	FVector3d Center = FVector3d::Zero();
	int LastHitTriangleID = -1;

	//! Center of the radial blend, in stamp-UV space [0,1]^2. (0.5, 0.5) is the default
	//! and matches the patch center; ctrl+click-drag on the mesh updates this from the
	//! hit's stamp-UV. Reset to (0.5, 0.5) whenever the patch Center is repositioned.
	FVector2f BlendCenter01 = FVector2f(0.5f, 0.5f);

	//! World-space position of the latest blend-center hit, cached for viewport rendering.
	//! Valid when bHaveCenter is true; tracks Center until ctrl-drag pulls it elsewhere
	//! on the patch surface.
	FVector3d BlendCenterWorld = FVector3d::Zero();

	//! True while the Ctrl modifier is held. When set, click/drag on the mesh re-targets
	//! the blend center via UpdateBlendCenterFromRay instead of moving the patch.
	bool bCtrlDown = false;

	//! True between OnClickPress and OnClickRelease/OnTerminateDragSequence on the placement
	//! (non-Ctrl) path; gates the drag-controlled radius/rotation update in OnClickDrag.
	bool bDragging = false;

	//! True between OnClickPress and OnClickRelease/OnTerminateDragSequence on the Ctrl
	//! (blend-center) path; gates rendering of the green blend-center dot so it only
	//! appears while the user is actively positioning.
	bool bBlendCenterDragging = false;

	//! World-space center captured at OnClickPress; drag vectors are computed relative to this
	//! so the radius/rotation reflect cursor distance from the original press, not from where
	//! the cursor happens to be when OnClickPress fires.
	FVector3d DragStartPosition = FVector3d::Zero();

	//! Pre-rotation seed frame at DragStartPosition, in target-local space. Built like
	//! RecomputeROIMesh() does (FFrame3d(point,normal) + ConstrainedAlignAxis(1, UnitZ, Z))
	//! but without StampRotation applied — that's what the drag computes on top.
	UE::Geometry::FFrame3d DragStartBaseFrame;

	//! Mesh bounds MaxDim in target-local space at drag start. Drag distance is divided by
	//! this to convert to a relative radius matching RecomputeROIMesh's RelRadius*MaxAxis.
	double DragMeshMaxAxis = 1.0;

	//! Decal ROI built around Center on the latest hit. Holds the submesh, local-param,
	//! and source<->submesh maps used by ROIPreviewMesh and by the stamp-UV filter in ApplyEdit.
	TSharedPtr<GS::FMeshDecalROI> ActiveROI;

	//! UV/texel/dirty-mask caches for the active paint texture. Rebuilt on each
	//! OnActiveTargetTextureInitialized; reset on OnPreActiveSourceMaterialChanging.
	FTextureEditCache TextureEditCache;

	bool UpdateCenterFromRay(const FRay& WorldRay);

	//! Update Settings->StampRadius and Settings->StampRotation from the cursor's drag vector
	//! relative to DragStartPosition / DragStartBaseFrame, then RecomputeROIMesh. Drag vector
	//! is projected onto the seed frame's tangent plane: its length sets the radius and the
	//! signed angle from BaseX to the projected direction (around Z) sets the rotation.
	//! No-op if WorldRay misses the mesh or the projected vector is degenerate; caller is
	//! expected to gate on bDragging.
	void UpdateRadiusRotationFromDragRay(const FRay& WorldRay);

	//! Raycast the base mesh, map the hit triangle into the active ROI submesh, and
	//! barycentric-interpolate the submesh's UV0 to get the stamp-UV at the hit point.
	//! On success, clamps to [0,1]^2 and writes BlendCenter01 + BlendCenterWorld, then
	//! recomposes the stamp image so the blend center moves live. Returns false if there
	//! is no ROI, the ray doesn't hit the mesh, or the hit triangle isn't in the ROI.
	bool UpdateBlendCenterFromRay(const FRay& WorldRay);

	void RecomputeROIMesh();

	//! Initialize StampImage with the grey-with-alpha-border preview, create the matching
	//! transient StampPreviewTexture, and bind it to StampPreviewMID. Called once at Setup.
	void InitializeStampPreviewMaterial();

	//! Push StampImage's pixels into StampPreviewTexture's mip0 and call UpdateResource()
	//! so the GPU preview reflects the current CPU image. No-op if either is uninitialized
	//! or their dimensions disagree.
	void UpdateStampPreviewTextureFromImage();

	//! Rebuild StampImage as a per-pixel radial blend of CapturedImage and GeneratedImage,
	//! using Settings->BlendInnerRadius and Settings->BlendFalloffWidth (both in [0,1],
	//! normalized so r=1 is the image's edge midpoint). Inside InnerRadius the result is
	//! fully GeneratedImage; outside InnerRadius+FalloffWidth it is fully CapturedImage;
	//! between, smoothstep. The 2-pixel alpha=0 border is preserved. Falls back to
	//! CapturedImage when GeneratedImage is empty. Pushes the result to the GPU preview
	//! texture. No-op if CapturedImage hasn't been initialized.
	void RecomposeStampImage();

	//! Bind StampPreviewTexture and the active GSMaterial's Metallic/Roughness/Specular
	//! scalars onto the given MID using the shared MetallicVal/RoughnessVal/SpecularVal
	//! parameter names. No-op if the MID is null. Used to configure StampPreviewMID and
	//! PostCaptureStampMID identically.
	void ConfigureStampMID(class UMaterialInstanceDynamic* MID);
};
