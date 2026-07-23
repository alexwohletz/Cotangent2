#pragma once

#include "Tools/CTRuntimeBaseTextureEditTool.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"

#include "PropertySets/ColorChannelFilterPropertyType.h"
#include "PropertyTypes/GSColorPalette.h"

#include "BoxTypes.h"
#include "Math/GSIntVector2.h"

#include "CTRuntimeTexturePaintTool.generated.h"

class UWorld;
class UBrushStampIndicator;
class FCTTexturePaint_BrushColorChange;

class FCTTexturePaintSurfaceCache;
class FCTTexturePaintStroke;
class FStampManager;
class FImageStamp;
namespace GS { class SurfaceTexelColorCache; }
namespace GS { class SubGridMask2; }


UENUM()
enum class ECTTexturePaintBrushAreaType : uint8
{
	/** Brush paints any texels inside a sphere around the cursor */
	Connected,
	/** Brush paints any texels geometrically connected to the triangle under the cursor */
	Volumetric
};


UCLASS()
class COTANGENTAPPCORE_API UCTRuntimeTexturePaintToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	UCTRuntimeTexturePaintToolBuilder();

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;

	//! Soft path to the source material used for the live paint preview MID.
	//! Material must expose a Texture2D parameter named "BaseColor".
	UPROPERTY()
	FSoftObjectPath SourceMaterialPath;

	UPROPERTY()
	int InitialTextureSize = 2048;
};


UCLASS()
class COTANGENTAPPCORE_API UCTRuntimeTexturePaintToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Primary paint color. */
	UPROPERTY(EditAnywhere, Category = "Color")
	FLinearColor PaintColor = FLinearColor(1.0f, 0.0f, 0.0f, 1.0f);

	/** Secondary color, used while Shift or Ctrl is held during a stroke. */
	UPROPERTY(EditAnywhere, Category = "Color")
	FLinearColor EraseColor = FLinearColor::White;

	/** Recently-picked colors. Persists across sessions. */
	UPROPERTY(EditAnywhere, Category = "Color", meta = (NoResetToDefault))
	FGSColorPalette Palette;

	/** Brush size, mapped onto a mesh-bounds-derived adaptive range. */
	UPROPERTY(EditAnywhere, Category = "Brush", meta = (ClampMin = 0, ClampMax = 1))
	float BrushSize = 0.25f;

	/** Width of the falloff band at the outer edge of the brush, as a percentage. */
	UPROPERTY(EditAnywhere, Category = "Brush", meta = (ClampMin = 0, ClampMax = 100))
	int Falloff = 50;

	/** Speed that brush stamps accumulate during a single stroke. */
	UPROPERTY(EditAnywhere, Category = "Brush", meta = (ClampMin = 0, ClampMax = 100))
	int Flow = 100;

	/** Drag applied during a stroke, to produce smoother results. */
	UPROPERTY(EditAnywhere, Category = "Brush", meta = (ClampMin = 0, ClampMax = 100))
	int Lazyness = 25;

	/** Spacing between stamps, as a percentage of the BrushSize. */
	UPROPERTY(EditAnywhere, Category = "Brush", meta = (ClampMin = 0, ClampMax = 100))
	int Spacing = 10;

	/** How the brush selects which texels to paint. */
	UPROPERTY(EditAnywhere, Category = "Brush")
	ECTTexturePaintBrushAreaType AreaType = ECTTexturePaintBrushAreaType::Volumetric;

	/** Index of the active stamp in the StampManager's stamp list, or -1 for the radial-only "no stamp" mode. */
	UPROPERTY(EditAnywhere, Category = "Stamp")
	int ActiveStampIndex = -1;

	/** Rotation angle applied to the Stamp, in degrees. */
	UPROPERTY(EditAnywhere, Category = "Stamp", meta = (ClampMin = 0, ClampMax = 360))
	int Rotation = 0;

	/** When true, the stamp is applied at full strength regardless of brush falloff. */
	UPROPERTY(EditAnywhere, Category = "Stamp")
	bool bIgnoreFalloff = false;

	/** When true, the stamp is rotated to align with the stroke direction. */
	UPROPERTY(EditAnywhere, Category = "Stamp")
	bool bAlignToStroke = false;

	/** Alpha used to composite the entire stroke with the underlying image. */
	UPROPERTY(EditAnywhere, Category = "Paint", meta = (ClampMin = 0, ClampMax = 1))
	float Alpha = 1.0f;

	/** Mask which RGBA channels strokes write to. */
	UPROPERTY(EditAnywhere, Category = "Paint")
	FModelingToolsColorChannelFilter ChannelFilter;

	/** Restrict painting to UV island containing the initial cursor position. */
	UPROPERTY(EditAnywhere, Category = "Paint")
	bool bRestrictToUVIsland = false;

	/** Restrict painting to Polygroup containing the initial cursor position. */
	UPROPERTY(EditAnywhere, Category = "Paint")
	bool bRestrictToGroup = false;

	/** Use Nearest-Neighbor sampling on the active paint texture. Toggle with N. */
	UPROPERTY(EditAnywhere, Category = "Display")
	bool bNearestFilter = false;
};


UCLASS()
class COTANGENTAPPCORE_API UCTRuntimeTexturePaintTool : public UCTRuntimeBaseTextureEditTool,
	public IHoverBehaviorTarget, public IClickBehaviorTarget, public IClickDragBehaviorTarget,
	public IBehaviorRegistrar
{
	GENERATED_BODY()
public:
	UCTRuntimeTexturePaintTool();

	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void OnTick(float DeltaTime) override;
	virtual void Render(IToolsContextRenderAPI* RenderAPI) override;
	virtual void RegisterActions(FInteractiveToolActionSet& ActionSet) override;

	//! Sample the texture under the cursor and assign to PaintColor (bSecondary=false) or EraseColor (true).
	void PickColorAtCursor(bool bSecondary);

	//! Programmatically set the active paint or erase color, also adding it to the palette.
	void SetActiveColor(FLinearColor NewColor, bool bSetSecondary = false, bool bDisableChangeNotification = true);

	//! Brush radius in world space, derived from BrushSize and the adaptive size range.
	double GetBrushSizeWorld() const;
	//! Brush radius in target-local space (accounts for target scale).
	double GetBrushSizeLocal() const;

	//! Set the active stamp by index in the StampManager's stamp list. Pass -1 to clear the stamp.
	void SetActiveStampByIndex(int Index);

	//! StampManager loaded by the tool during Setup(). Owns the .png stamps scanned from configured folders.
	TSharedPtr<FStampManager> GetStampManager() const { return StampManager; }
	//! Currently-selected image stamp, or null when no stamp is active.
	TSharedPtr<FImageStamp> GetActiveStamp() const;

public:
	// IClickBehaviorTarget — unused, but the click-or-drag behavior dispatches through it.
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
	TObjectPtr<UCTRuntimeTexturePaintToolSettings> Settings;

protected:
	virtual void OnActiveTargetTextureInitialized() override;
	virtual void OnPreActiveSourceMaterialChanging() override;

protected:
	UPROPERTY()
	TObjectPtr<UBrushStampIndicator> BrushIndicator;

	bool bShiftToggle = false;
	bool bCtrlToggle = false;

	TSharedPtr<FStampManager> StampManager;

	bool bInStroke = false;
	bool bIsOrientedStroke = false;
	int PendingOrientedStrokeState = -1;
	double AccumStrokeTime = 0.0;
	double LastStampTime = 0.0;
	FRay CurWorldRay;
	FVector2d CurWorldRayCursorPos;
	FRay LastStampWorldRay;
	FVector2d LastStampWorldRayCursorPos;
	UE::Geometry::FFrame3d LastHitFrame;
	UE::Geometry::FFrame3d LastStampFrame;
	FVector2f LastHitUVPos = FVector2f(-1, -1);
	UE::Geometry::FVector2i LastHitPixel = UE::Geometry::FVector2i(-1, -1);
	int LastHitTriangleID = -1;
	double AccumPathLength = 0;

	UE::Geometry::FFrame3d IndicatorWorldFrame;
	TInterval<double> BrushWorldSizeRange;

	struct FPendingStamp
	{
		FRay3d WorldRay;
		FVector2d CursorPos;
		UE::Geometry::FFrame3d LocalFrame;
		int TriangleID;
		UE::Geometry::FVector2i Pixel;
		double dt;
	};
	TArray<FPendingStamp> PendingPixelStamps;
	TArray<FPendingStamp> AccumStrokeStamps;
	TArray<FPendingStamp> OrientedStampQueue;
	FPendingStamp PendingInitialStamp;
	FPendingStamp LastAppliedStamp;

	void AddStampFromWorldRay(const FVector2d& CursorPos, const FRay& WorldRay, double dt);
	void CompletePendingPaintOps();
	void PushPendingOrientedStrokesToQueue(bool bIsEndStroke);
	void ApplyPendingStamps_Brush();
	void CancelActiveStroke();

	TSharedPtr<FCTTexturePaintSurfaceCache> SurfaceCache;
	TSharedPtr<GS::SurfaceTexelColorCache> ColorCache;
	TSharedPtr<FCTTexturePaintStroke> ActiveStrokeInfo;
	TSharedPtr<GS::SubGridMask2> ImageUpdateTracker;

	// Connected-ROI scratch buffers
	TArray<int32> StampStartROI;
	TArray<int32> StampTempROIBuffer;
	TSet<int32> StampTriangleROI;

	FVector3d TargetScale = FVector3d::One();

	friend class FCTTexturePaint_BrushColorChange;
	void UndoRedoBrushStroke(const FCTTexturePaint_BrushColorChange& Change, bool bUndo);
};
