#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "InteractiveToolQueryInterfaces.h"
#include "ToolContextInterfaces.h"

#include "TransformTypes.h"
#include "FrameTypes.h"
#include "IntVectorTypes.h"

#include "Utility/CameraUtils.h"

#include "CTRuntimeBaseTextureEditTool.generated.h"

class UWorld;
class UPreviewMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTexture2D;
class UDynamicMeshSO;
class UGSMaterial;
class FTextureEditDelta;


/**
 * Runtime version of UGSBaseTextureEditTool. Sets up a UPreviewMesh of the target
 * UDynamicMeshSO with a UMaterialInstanceDynamic that paints into a transient
 * uncompressed RGBA8 UTexture2D bound to a single texture parameter on a caller-
 * supplied source material. Subclasses implement painting input handling.
 */
UCLASS(Abstract)
class COTANGENTAPPCORE_API UCTRuntimeBaseTextureEditTool : public UInteractiveTool,
	public IInteractiveToolNestedAcceptCancelAPI
{
	GENERATED_BODY()
public:
	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void OnTick(float DeltaTime) override;
	virtual void Render(IToolsContextRenderAPI* RenderAPI) override;

	virtual bool HasCancel() const override { return true; }
	virtual bool HasAccept() const override { return true; }
	virtual bool CanAccept() const override { return true; }

	virtual void ResetToDefaults() {}

	// Nested-cancel: when there are unsaved texture edits, intercept the cancel and pop a modal
	// confirmation dialog (via UCotangentAppSubsystem) instead of discarding the work outright,
	// so an accidental Escape / Cancel can't lose painting. With no edits, cancel proceeds
	// immediately. See CanCurrentlyNestedCancel()/ExecuteNestedCancelCommand() in the .cpp.
	virtual bool SupportsNestedCancelCommand() override { return true; }
	virtual bool CanCurrentlyNestedCancel() override;
	virtual bool ExecuteNestedCancelCommand() override;
	virtual bool SupportsNestedAcceptCommand() override { return false; }
	virtual bool CanCurrentlyNestedAccept() override { return false; }
	virtual bool ExecuteNestedAcceptCommand() override { return false; }

	//! Override the active paint texture's sampling filter. true = TF_Nearest, false = TF_Default.
	void SetNearestFilteringOverride(bool bEnable);
	bool IsNearestFilteringOverrideEnabled() const { return bNearestFilterOverride; }

	//! Number of GSMaterials available on the target. Zero means the tool is using the
	//! SourceMaterial fallback path (no MaterialSet on the target).
	int GetNumSourceGSMaterials() const { return SourceGSMaterials.Num(); }

	//! Slot index of the GSMaterial currently being painted. -1 when SourceGSMaterials is empty.
	int GetActiveSourceMaterialIndex() const { return ActiveSourceMaterialIndex; }

	//! GSMaterial currently being painted, or null when SourceGSMaterials is empty.
	UGSMaterial* GetActiveSourceGSMaterial() const;

	//! Switch the active source GSMaterial. Commits the current paint buffer back into the
	//! outgoing GSMaterial's BaseColor (so the painted state persists if the user returns to
	//! that slot), tears down and rebuilds the paint texture and preview MID, refreshes the
	//! PreviewMesh material slots, and notifies subclasses via OnActiveTargetTextureInitialized()
	//! so they can rebuild texel/UV caches. Broadcasts OnActiveSourceMaterialChanged on success.
	//! When bEmitChange is true, also emits a transactional FToolCommandChange recording the
	//! switch (and a snapshot of the outgoing slot's pre-commit BaseColor) so undo/redo can
	//! traverse the switch correctly. Material-switch undo/redo handlers pass false.
	//! No-op if NewIndex equals the current index or is out of range.
	void SetActiveSourceMaterialIndex(int NewIndex, bool bEmitChange = true);

	//! Copy the live TextureColorBuffer4b into the active GSMaterial's BaseColor FImage so
	//! re-activating the slot picks up the painted pixels rather than the original image.
	//! Refreshes the cached MID held by UGSSceneSubsystem so any other reference (the
	//! underlying DynamicMeshSO, non-active slots in our preview) sees the new pixels.
	//! When bEmitChange is true and the buffer has been modified since the last load/commit,
	//! emits an FToolCommandChange targeting the GSMaterial that records the before/after
	//! BaseColor — this change survives the tool exit, so post-tool undo can revert the
	//! BaseColor edit. Called automatically on material switch and on accept-shutdown; safe
	//! to call directly. Pass bEmitChange=false from undo/redo paths to avoid double-recording.
	void CommitActivePaintToSourceMaterial(bool bEmitChange = true);

	//! Fired after a successful SetActiveSourceMaterialIndex(). UI listens to this to
	//! resync widgets that depend on the active material/texture.
	DECLARE_MULTICAST_DELEGATE(FActiveSourceMaterialChangedEvent);
	FActiveSourceMaterialChangedEvent OnActiveSourceMaterialChanged;

	//! True if the user has made any texture edit during this tool session that a cancel would
	//! discard (paint strokes, including ones already committed to other material slots, which the
	//! tool's undo transaction unwinds on cancel). Drives whether cancel prompts for confirmation.
	//! Latches on the first edit and is not cleared until the tool exits. Subclasses may override
	//! if they have edit state outside the shared paint buffer.
	virtual bool HasActiveTextureEdits() const { return bAnyEditsMade; }

public:
	// Builder/caller sets these before Setup()

	UPROPERTY()
	TObjectPtr<UWorld> TargetWorld;

	UPROPERTY()
	TObjectPtr<UDynamicMeshSO> TargetMesh;

	//! Source material that will be duplicated as a MID for live paint preview.
	//! Expected to expose a Texture2D parameter named SourceTextureParamName.
	//! Used as a fallback when SourceGSMaterials is empty.
	UPROPERTY()
	TObjectPtr<UMaterialInterface> SourceMaterial;

	//! Optional source GSMaterials, one per material slot on the target mesh. When non-empty,
	//! the active slot drives the paint MID and seeds the paint texture from its BaseColor image.
	//! Non-active slots are rendered with their own MIDs (via UGSSceneSubsystem::CreateMaterialInstance)
	//! so the preview matches the underlying multi-material mesh.
	UPROPERTY()
	TArray<TObjectPtr<UGSMaterial>> SourceGSMaterials;

	UPROPERTY()
	FName SourceTextureParamName = TEXT("BaseColor");

	UPROPERTY()
	int InitialTextureWidth = 512;

	UPROPERTY()
	int InitialTextureHeight = 512;

	UPROPERTY()
	FColor InitialFillColor = FColor::White;

	UPROPERTY()
	bool bInitialSRGB = true;

protected:
	UPROPERTY()
	TObjectPtr<UPreviewMesh> PreviewMesh;

	UPROPERTY()
	TObjectPtr<UTexture2D> ActivePaintTexture;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> ActivePaintMaterial;

	int PaintTextureWidth = 0;
	int PaintTextureHeight = 0;
	bool bIsSRGB = true;

	//! CPU-side mirror of ActivePaintTexture in BGRA byte form. Strokes mutate
	//! this and push regions to the GPU via PushRegionImageUpdate.
	TArray<FColor> TextureColorBuffer4b;

	UE::Geometry::FTransformSRT3d TargetTransform;

	//! Captured each frame in Render() so subclasses can map between 3D and screen-space
	//! (e.g. cursor-position interpolation during a stroke).
	GS::FViewProjectionInfo LastViewInfo;

	//! Captured each frame in Render() so subclasses can use camera basis vectors
	//! (e.g. for stamp frame orientation).
	FViewCameraState CameraState;

	bool bActivePaintTextureValid = false;
	virtual bool IsActivePaintTextureValid() const { return bActivePaintTextureValid; }

	//! Tracks whether TextureColorBuffer4b has been mutated since the last load (from
	//! GSMaterial->BaseColor) or commit (back into BaseColor). CommitActivePaintToSourceMaterial
	//! short-circuits when this is false, avoiding redundant FImage copies and undo entries
	//! for material switches that didn't actually paint anything.
	bool bActivePaintBufferDirty = false;

	//! Index into SourceGSMaterials for the slot whose texture is currently being painted.
	//! Defaults to 0; -1 only when SourceGSMaterials is empty (the SourceMaterial fallback path).
	int ActiveSourceMaterialIndex = 0;

	//! Called just before SetActiveSourceMaterialIndex() tears down the current paint state,
	//! so subclasses can stop in-progress strokes / drop caches that reference the outgoing
	//! texture. Default implementation is a no-op.
	virtual void OnPreActiveSourceMaterialChanging() {}

	void PushFullImageUpdate();
	void PushRegionImageUpdate(int PixelX, int PixelY, int Width, int Height);

	FColor ConvertToFColor(const FLinearColor& LinearColor) const;
	FLinearColor ConvertToLinear(const FColor& Color) const;

	bool ComputeHitPixel(const FRay& WorldRay, const FHitResult& HitResult,
		FVector3d& LocalPoint, FVector3d& LocalNormal,
		int& HitTriangleID,
		FVector2f& HitUVPos, UE::Geometry::FVector2i& HitPixelCoords) const;

	//! called once after the paint texture/material is created and ready
	virtual void OnActiveTargetTextureInitialized() {}

	//! Called by FTextureEditChange::Apply / Revert to replay or undo a recorded delta on
	//! the subclass's texture-edit cache and CPU buffer. Default is a no-op; subclasses
	//! that emit FTextureEditChange (e.g. UCTLiveStampTool) override this to apply the
	//! delta and push the resulting GPU update.
	virtual void ApplyTextureEditDelta(const FTextureEditDelta& Delta, bool bRevert) {}

	// allow texture edits undo/redo events to call the above f unction
	friend class FTextureEditChange;

protected:
	bool bNearestFilterOverride = false;

	//! Latched true the first time a stroke marks the paint buffer dirty; never reset during the
	//! tool session. Backs HasActiveTextureEdits() — see PushFullImageUpdate/PushRegionImageUpdate.
	bool bAnyEditsMade = false;

	//! True while the cancel-confirmation dialog is up, so repeated cancel requests don't stack
	//! a second dialog. Cleared by the dialog's result callback (and on Shutdown).
	bool bCancelConfirmActive = false;

private:
	void InitializeActivePaintTexture();
	void InitializeActivePaintMaterial();

	//! Push the current ActivePaintMaterial into the active material slot on PreviewMesh,
	//! creating MIDs for the non-active slots from their GSMaterials. Falls back to a single-
	//! slot SetMaterial(ActivePaintMaterial) when SourceGSMaterials is empty.
	void RefreshPreviewMeshMaterials();
};
