#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"

#include "CTMaterialUtilityTool.generated.h"

class UWorld;
class UDynamicMeshSO;


/** Which material operation the tool applies on Apply. Only one for now; the dropdown exists so
 *  more operations (eg edit existing, remove) can drop in later without changing the UI shape. */
UENUM()
enum class ECTMaterialUtilityOperation : uint8
{
	/** Build a brand-new single-material GSMaterialSet and assign it to the target object,
	 *  replacing any existing material. */
	CreateNew
};


/** Which kind of material to create for the Create New operation. Single entry for now. */
UENUM()
enum class ECTNewMaterialType : uint8
{
	/** A base-color (albedo) material backed by a flat-filled texture. */
	BaseColor
};


UCLASS()
class COTANGENTAPPCORE_API UCTMaterialUtilityToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Operation applied when Apply is pressed. */
	UPROPERTY()
	ECTMaterialUtilityOperation Operation = ECTMaterialUtilityOperation::CreateNew;

	/** Type of material created by Create New. */
	UPROPERTY()
	ECTNewMaterialType NewMaterialType = ECTNewMaterialType::BaseColor;

	/** RGB color the new BaseColor texture is flood-filled with. The picker's own alpha component is
	 *  ignored; the fill alpha comes from BaseColorAlpha instead. Defaults to black. */
	UPROPERTY(EditAnywhere, Category = "Material")
	FLinearColor BaseColorRGB = FLinearColor::Black;

	/** Alpha byte [0,255] written into every texel of the new BaseColor texture. Defaults to opaque. */
	UPROPERTY(EditAnywhere, Category = "Material", meta = (ClampMin = "0", ClampMax = "255"))
	int BaseColorAlpha = 255;

	/** Square pixel size of the new BaseColor texture. */
	UPROPERTY(EditAnywhere, Category = "Texture")
	int TextureSize = 1024;
};


UCLASS()
class COTANGENTAPPCORE_API UCTMaterialUtilityToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};


UCLASS()
class COTANGENTAPPCORE_API UCTMaterialUtilityTool : public UInteractiveTool
{
	GENERATED_BODY()
public:
	UCTMaterialUtilityTool();

	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void OnTick(float DeltaTime) override;

	// Complete-style tool (no Accept/Cancel): work is applied immediately via the Apply button,
	// each press recording its own undo transaction. HasAccept/HasCancel default to false.

	virtual void ResetToDefaults();

	/** Create the configured material and assign it to the target object, replacing any existing
	 *  material and recording an undo entry. Invoked by the ToolUI's Apply button. */
	void ApplyMaterialOperation();

	/** True when Apply would do something with the current settings; drives the Apply button's
	 *  enabled state. */
	bool CanApply() const;

public:
	UPROPERTY()
	TObjectPtr<UWorld> TargetWorld;

	UPROPERTY()
	TObjectPtr<UDynamicMeshSO> TargetMeshSO;

	UPROPERTY()
	TObjectPtr<UCTMaterialUtilityToolSettings> Settings;

	/** Standard square texture sizes offered in the Resolution dropdown (64..8192), captured at Setup. */
	TArray<int32> ResolutionSizes;

	/** Cached summary of the target's existing material, refreshed each tick so the "Current" label
	 *  stays live across Apply and undo/redo. bHasMaterialSet is true when a MaterialSet is assigned;
	 *  the Width/Height are the slot-0 BaseColor dimensions (zero when there is no texture). */
	bool bHasMaterialSet = false;
	int CurrentTextureWidth = 0;
	int CurrentTextureHeight = 0;

protected:
	/** Re-read bHasMaterialSet / CurrentTextureWidth / CurrentTextureHeight from the target SO. */
	void RefreshCurrentMaterialState();
};
