#pragma once

#include "Tools/CTRuntimeBaseTextureEditTool.h"
#include "InteractiveToolBuilder.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"

#include "Util/TextureEditCache.h"

#include "CTLiveStampTool.generated.h"

class UWorld;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UPreviewMesh;
class UTexture2D;
class FStampManager;
class FImageStamp;

namespace GS { class FMeshDecalROI; }


UCLASS()
class COTANGENTAPPCORE_API UCTLiveStampToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Index of the active stamp in the StampManager's stamp list, or -1 for "no stamp". */
	UPROPERTY(EditAnywhere, Category = "Stamp")
	int ActiveStampIndex = -1;

	/** Radius of the stamp patch on the target mesh, in world units. */
	UPROPERTY(EditAnywhere, Category = "Stamp", meta = (ClampMin = 1, ClampMax = 1000))
	float StampRadius = 50.0f;

	/** Rotation of the stamp patch around the surface normal, in degrees. */
	UPROPERTY(EditAnywhere, Category = "Stamp", meta = (ClampMin = -180, ClampMax = 180))
	float StampRotation = 0.0f;

	/** Show the Center point in the viewport. */
	UPROPERTY(EditAnywhere, Category = Debug)
	bool bShowCenter = true;
};


UCLASS()
class COTANGENTAPPCORE_API UCTLiveStampToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	UCTLiveStampToolBuilder();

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

	UPROPERTY()
	int InitialTextureSize = 2048;
};


/**
 * Surface-point texture-edit tool. Click positions a Center point on the target mesh;
 * click-drag continuously updates it. The Center is debug-drawn as a red dot.
 * Materials are initialized via UCTRuntimeBaseTextureEditTool, mirroring the setup used
 * by UCTRuntimeTexturePaintTool.
 */
UCLASS()
class COTANGENTAPPCORE_API UCTLiveStampTool : public UCTRuntimeBaseTextureEditTool,
	public IClickBehaviorTarget, public IClickDragBehaviorTarget, public IBehaviorRegistrar
{
	GENERATED_BODY()
public:
	UCTLiveStampTool();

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
	virtual void OnUpdateModifierState(int ModifierID, bool bIsOn) override {}

	// IBehaviorRegistrar
	virtual void RegisterInputBehavior(UInputBehavior* Behavior, void* Source) { AddInputBehavior(Behavior, Source); }

	//! Set the active stamp by index in the StampManager's stamp list. Pass -1 to clear the stamp.
	void SetActiveStampByIndex(int Index);

	//! Composite the active stamp onto the live paint texture using the precomputed
	//! FMeshDecalROI submesh UV0 to map texels into stamp UV space. No-op when there is
	//! no active stamp / ROI, or when the paint texture isn't ready. Pushes affected
	//! regions to the GPU on success.
	void ApplyActiveStamp();

	//! StampManager loaded by the tool during Setup(), filtered to FullRGBA stamps only.
	TSharedPtr<FStampManager> GetStampManager() const { return StampManager; }
	//! Currently-selected image stamp, or null when no stamp is active.
	TSharedPtr<FImageStamp> GetActiveStamp() const;

public:
	UPROPERTY()
	TObjectPtr<UCTLiveStampToolSettings> Settings;

	//! Submesh of the local-param ROI around Center. Receives StampPreviewMID as an override
	//! material when a stamp is active; falls back to default rendering otherwise.
	UPROPERTY()
	TObjectPtr<UPreviewMesh> ROIPreviewMesh;

	//! Parent material for StampPreviewMID, loaded from StampPreviewMaterialPath in the builder.
	UPROPERTY()
	TObjectPtr<UMaterialInterface> StampPreviewSourceMaterial;

	//! MID created from StampPreviewSourceMaterial; its BaseColor parameter is bound to StampPreviewTexture.
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> StampPreviewMID;

	//! Transient texture built from the active stamp's color buffer; held so the MID's
	//! BaseColor binding stays alive across frames.
	UPROPERTY()
	TObjectPtr<UTexture2D> StampPreviewTexture;

protected:
	virtual void OnActiveTargetTextureInitialized() override;
	virtual void OnPreActiveSourceMaterialChanging() override;
	virtual void ApplyTextureEditDelta(const FTextureEditDelta& Delta, bool bRevert) override;

	TSharedPtr<FStampManager> StampManager;

	bool bHaveCenter = false;
	FVector3d Center = FVector3d::Zero();
	int LastHitTriangleID = -1;

	//! Decal ROI built around Center on the latest hit. Holds the submesh, local-param,
	//! and source<->submesh maps used by ROIPreviewMesh and by stamp-projection code.
	TSharedPtr<GS::FMeshDecalROI> ActiveROI;

	//! UV/texel/dirty-mask caches for the active paint texture. Rebuilt on each
	//! OnActiveTargetTextureInitialized; reset on OnPreActiveSourceMaterialChanging.
	FTextureEditCache TextureEditCache;

	bool UpdateCenterFromRay(const FRay& WorldRay);
	void RecomputeROIMesh();

	//! Rebuild StampPreviewTexture from the active stamp and bind it to StampPreviewMID,
	//! or clear the ROI override material when no stamp is active.
	void UpdateStampPreviewMaterial();
};
