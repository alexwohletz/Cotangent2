#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"

#include "CTTextureUtilityTool.generated.h"

class UWorld;
class UDynamicMeshSO;
class UGSMaterial;


/** Which texture operation the tool applies on Apply. */
UENUM()
enum class ECTTextureUtilityOperation : uint8
{
	/** Enlarge the texture canvas: keep existing pixels at the same texel coordinates (lower-left)
	 *  and scale the UVs down so they continue to reference those texels. Larger sizes only. */
	Expand,
	/** Resample the whole texture image to a new resolution (up or down). UVs are left unchanged. */
	Resize,
	/** Fill the entire texture with a flat color (FillColor RGB + FillAlpha). UVs/size unchanged. */
	Clear,
	/** Overwrite only the alpha channel of every texel with FillAlpha, leaving RGB intact. */
	SetAlpha
};


UCLASS()
class COTANGENTAPPCORE_API UCTTextureUtilityToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Operation applied to the active material's BaseColor when Apply is pressed. */
	UPROPERTY()
	ECTTextureUtilityOperation Operation = ECTTextureUtilityOperation::Expand;

	/** Target BaseColor size for the Expand operation, in pixels (square). The tool only offers
	 *  sizes strictly larger than the current texture, so Expand is always an enlargement. */
	UPROPERTY(EditAnywhere, Category = "Texture")
	int ExpandTextureSize = 1024;

	/** Target BaseColor size for the Resize operation, in pixels (square). Any standard size is
	 *  allowed; the image is resampled up or down to match. */
	UPROPERTY(EditAnywhere, Category = "Texture")
	int ResizeTextureSize = 1024;

	/** Run CTAutoUVOp in unset-only mode on triangles missing UVs, then pack the newly-generated
	 *  UVs into the unallocated (right-strip) region of the expanded texture. Only meaningful for
	 *  Expand, and only when the source mesh has at least one triangle without UVs. */
	UPROPERTY(EditAnywhere, Category = "UVs")
	bool bAutoUVUnsetTriangles = true;

	/** RGB color used to flood-fill the texture by the Clear operation. The fill's alpha comes from
	 *  FillAlpha, not from this color's alpha component. */
	UPROPERTY(EditAnywhere, Category = "Fill")
	FLinearColor FillColor = FLinearColor::White;

	/** Alpha value written by the Clear and Set Alpha operations, in [0,1]. */
	UPROPERTY(EditAnywhere, Category = "Fill", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FillAlpha = 1.0f;
};


UCLASS()
class COTANGENTAPPCORE_API UCTTextureUtilityToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};


UCLASS()
class COTANGENTAPPCORE_API UCTTextureUtilityTool : public UInteractiveTool
{
	GENERATED_BODY()
public:
	UCTTextureUtilityTool();

	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void OnTick(float DeltaTime) override;

	// Complete-style tool (no Accept/Cancel): work is applied immediately via the Apply button,
	// each press recording its own undo transaction. HasAccept/HasCancel default to false.

	virtual void ResetToDefaults();

	/** Apply the currently-selected operation (Expand or Resize) to the active material's BaseColor
	 *  and (for Expand) the mesh UVs, immediately updating the model and recording an undo entry.
	 *  Invoked by the ToolUI's Apply button. */
	void ApplyTextureOperation();

	/** True when Apply would actually change something with the current settings; drives the Apply
	 *  button's enabled state. */
	bool CanApply() const;

public:
	UPROPERTY()
	TObjectPtr<UWorld> TargetWorld;

	UPROPERTY()
	TObjectPtr<UDynamicMeshSO> TargetMeshSO;

	UPROPERTY()
	TObjectPtr<UCTTextureUtilityToolSettings> Settings;

	/** Current BaseColor dimensions of the active GSMaterial slot. Re-read after each Apply so the
	 *  "Current" label stays live. Both are zero when the mesh has no GSMaterialSet (allocation path). */
	int CurrentTextureWidth = 0;
	int CurrentTextureHeight = 0;

	/** Target sizes offered for Expand - standard powers of two strictly larger than the current
	 *  size, captured at Setup. Empty when the current texture is already at the maximum size. */
	TArray<int32> ExpandSizes;

	/** Target sizes offered for Resize - the full standard list (64..8192), independent of current size. */
	TArray<int32> ResizeSizes;

	/** True when at least one triangle has no UV assignment on the primary UV layer; the ToolUI
	 *  uses this to decide whether to show the AutoUV-unset checkbox. */
	bool bHasUnsetUVs = false;

protected:
	/** Re-read the active GSMaterial's BaseColor dimensions into CurrentTextureWidth/Height.
	 *  Returns true if the dimensions changed from their previously-cached values. */
	bool RefreshCurrentTextureSize();

	/** Recompute ExpandSizes from the current texture size and clamp Settings->ExpandTextureSize
	 *  to a still-valid entry. Call whenever CurrentTextureWidth/Height changes. */
	void RecomputeExpandSizes();
};
