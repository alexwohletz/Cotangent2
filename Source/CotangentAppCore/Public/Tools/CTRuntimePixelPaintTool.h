#pragma once

#include "Tools/CTRuntimeBaseTextureEditTool.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"

#include "PropertySets/ColorChannelFilterPropertyType.h"
#include "PropertyTypes/GSColorPalette.h"

#include "Image/GSImage.h"
#include "Math/GSIntVector2.h"

#include "CTRuntimePixelPaintTool.generated.h"

class UWorld;
namespace GS { class PixelPaintStroke; }
class FCTPixelPaint_PixelsChange;


UCLASS()
class COTANGENTAPPCORE_API UCTRuntimePixelPaintToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	UCTRuntimePixelPaintToolBuilder();

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;

	//! Soft path to the source material to use for the live paint preview MID.
	//! Material must expose a Texture2D parameter named "BaseColor".
	UPROPERTY()
	FSoftObjectPath SourceMaterialPath;

	UPROPERTY()
	int InitialTextureSize = 512;
};


UCLASS()
class COTANGENTAPPCORE_API UCTRuntimePixelPaintToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Primary paint color. */
	UPROPERTY(EditAnywhere, Category = "Color")
	FLinearColor PaintColor = FLinearColor(1.0f, 0.0f, 0.0f, 1.0f);

	/** Secondary color, used while Shift or Ctrl is held during a stroke. */
	UPROPERTY(EditAnywhere, Category = "Color")
	FLinearColor EraseColor = FLinearColor::White;

	/** Recently-picked colors. UI not currently shown at runtime, but data persists across sessions. */
	UPROPERTY(EditAnywhere, Category = "Color", meta = (NoResetToDefault))
	FGSColorPalette Palette;

	UPROPERTY(EditAnywhere, Category = "Paint", meta = (ClampMin = 0, ClampMax = 1))
	float Alpha = 1.0f;

	/** Mask which RGBA channels strokes write to. */
	UPROPERTY(EditAnywhere, Category = "Paint")
	FModelingToolsColorChannelFilter ChannelFilter;

	/** Use Nearest-Neighbor sampling on the active paint texture. Toggle with N. */
	UPROPERTY(EditAnywhere, Category = "Display")
	bool bNearestFilter = true;
};


UCLASS()
class COTANGENTAPPCORE_API UCTRuntimePixelPaintTool : public UCTRuntimeBaseTextureEditTool,
	public IHoverBehaviorTarget, public IClickBehaviorTarget, public IClickDragBehaviorTarget,
	public IBehaviorRegistrar
{
	GENERATED_BODY()
public:
	UCTRuntimePixelPaintTool();

	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void OnTick(float DeltaTime) override;
	virtual void RegisterActions(FInteractiveToolActionSet& ActionSet) override;

	//! Sample the texture under the cursor and assign to PaintColor (bSecondary=false) or EraseColor (true).
	void PickColorAtCursor(bool bSecondary);

	//! Programmatically set the active paint or erase color, also adding it to the palette.
	void SetActiveColor(FLinearColor NewColor, bool bSetSecondary = false, bool bDisableChangeNotification = true);

public:
	// IClickBehaviorTarget
	virtual FInputRayHit IsHitByClick(const FInputDeviceRay& ClickPos) override { return FInputRayHit(); }
	virtual void OnClicked(const FInputDeviceRay& ClickPos) override {}

	// IClickDragBehaviorTarget
	virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay& PressPos) override;
	virtual void OnClickPress(const FInputDeviceRay& PressPos) override;
	virtual void OnClickDrag(const FInputDeviceRay& DragPos) override;
	virtual void OnClickRelease(const FInputDeviceRay& ReleasePos) override;
	virtual void OnTerminateDragSequence() override;
	virtual void OnUpdateModifierState(int ModifierID, bool bIsOn) override;

	// IHoverBehaviorTarget
	virtual FInputRayHit BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos) override;
	virtual void OnBeginHover(const FInputDeviceRay& DevicePos) override;
	virtual bool OnUpdateHover(const FInputDeviceRay& DevicePos) override;
	virtual void OnEndHover() override;

	// IBehaviorRegistrar
	virtual void RegisterInputBehavior(UInputBehavior* Behavior, void* Source) { AddInputBehavior(Behavior, Source); }

public:
	UPROPERTY()
	TObjectPtr<UCTRuntimePixelPaintToolSettings> Settings;

protected:
	virtual void OnActiveTargetTextureInitialized() override;

protected:
	bool bInStroke = false;
	FRay LastWorldRay;

	bool bShiftToggle = false;
	bool bCtrlToggle = false;

	// Hover-tracked state, used by color picker and (future) on-mesh indicators.
	FVector2f LastHitUVPos = FVector2f(-1, -1);
	UE::Geometry::FVector2i LastHitPixel = UE::Geometry::FVector2i(-1, -1);
	int LastHitTriangleID = -1;

	struct FPendingStamp
	{
		UE::Geometry::FVector2i Pixel;
	};
	TArray<FPendingStamp> PendingPixelStamps;

	void AddStampFromWorldRay(const FRay& WorldRay);
	void ApplyPendingStamps();
	void CancelActiveStroke();

	TSharedPtr<GS::Image4f> ImageBuffer;
	TSharedPtr<GS::PixelPaintStroke> ActiveStrokeInfo;

	friend class FCTPixelPaint_PixelsChange;
	void UndoRedoPixelsChange(const FCTPixelPaint_PixelsChange& Change, bool bUndo);
};
