#include "Tools/CTRuntimeTexturePaintTool.h"
#include "InteractiveToolManager.h"
#include "InteractiveGizmoManager.h"
#include "InputState.h"

#include "BaseGizmos/BrushStampIndicator.h"
#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputBehaviors/GSClickOrDragBehavior.h"

#include "PreviewMesh.h"
#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"
#include "Tools/CTToolUtils.h"
#include "Util/StampManager.h"
#include "Util/TextureEditCache.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "TriangleTypes.h"
#include "Selections/MeshConnectedComponents.h"
#include "Spatial/SparseDynamicPointOctree3.h"
#include "Distance/DistPoint3Triangle3.h"

#include "Materials/MaterialInterface.h"

#include "Math/GSVector4.h"
#include "Math/GSIntAxisBox2.h"
#include "Core/unsafe_vector.h"
#include "Core/FunctionRef.h"
#include "Grid/GSSubGridMask2.h"
#include "Image/GSSurfacePainting.h"
#include "Utility/GSUETextureUtil.h"   // GS::SampleTextureBufferAtUV


using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTRuntimeTexturePaintTool"


namespace local
{
	static const int CTRuntimeTexturePaintTool_ShiftModifier = 1;
	static const int CTRuntimeTexturePaintTool_CtrlModifier = 2;

	static double ComputeFalloff3D(double UnitDistance, double FalloffParam)
	{
		double FalloffStartRadius = GS::Clamp(1.0 - FalloffParam, 0.0, 1.0);
		if (UnitDistance <= FalloffStartRadius)
			return 1.0;

		double FalloffDistance = GS::Clamp((UnitDistance - FalloffStartRadius) / (1.0 - FalloffStartRadius), 0.0, 1.0);
		double W = (1.0 - FalloffDistance * FalloffDistance);
		return W * W * W;
	}

	struct Stamp_Radial
	{
		Vector4f StrokeColor = Vector4f::One();
		double Falloff = 0.5;
		double StampPower = 1.0f;
		Vector4f Evaluate(Vector3d SamplePos, const Frame3d& StampFrame, double StampRadius)
		{
			Vector4f ResultColor(StrokeColor.X, StrokeColor.Y, StrokeColor.Z, 0.0f);
			double Dist = Distance((Vector3d)StampFrame.Origin, SamplePos);
			if (Dist < StampRadius) {
				double BrushUnitDist = Dist / StampRadius;
				float BrushAlpha = (float)(ComputeFalloff3D(BrushUnitDist, Falloff) * StampPower);
				ResultColor.W = StrokeColor.W * BrushAlpha;
			}
			else
				ResultColor.W = 0;
			return ResultColor;
		}
	};

	// Image-stamp evaluator. SquareRadius is half the side of the stamp's bounding square,
	// inscribed inside the brush's circular falloff radius. Always uses the image alpha; if the
	// stamp PNG has no alpha, this degenerates to the rectangular box behavior.
	struct Stamp_Image
	{
		Vector4f StrokeColor = Vector4f::One();
		double Falloff = 0.5;
		double StampPower = 1.0;

		const TArray<FColor>* ImageBuffer = nullptr;
		FVector2i ImageDims = FVector2i(0, 0);
		bool bImageIsSRGB = true;

		bool bMultiplyWithBrushAlpha = true;

		// When true, stamp's RGB is used directly (FullRGBA mode). When false, stroke RGB is used
		// and the stamp's selected channel drives opacity (AlphaMask mode).
		bool bUseImageColor = true;

		// Channel of the sampled pixel that becomes the mask alpha when bUseImageColor is false.
		EImageStampAlphaSource AlphaSource = EImageStampAlphaSource::Alpha;

		Vector4f Evaluate(Vector3d SamplePos, const Frame3d& StampFrame, double StampRadius)
		{
			Vector4f ResultColor(StrokeColor.X, StrokeColor.Y, StrokeColor.Z, 0.0f);

			double SquareRadius = StampRadius * FMathd::Sqrt2 * 0.5;
			Vector3d LocalPoint = StampFrame.ToLocalPoint(SamplePos);
			Vector2d LocalUV(LocalPoint.X, LocalPoint.Y);

			if (GS::Abs(LocalPoint.X) > SquareRadius || GS::Abs(LocalPoint.Y) > SquareRadius)
				return ResultColor;

			double Dist = LocalPoint.Length();
			if (bMultiplyWithBrushAlpha && Dist > SquareRadius)
				return ResultColor;

			double BrushUnitDist = Dist / SquareRadius;
			float BrushAlpha = (float)(ComputeFalloff3D(BrushUnitDist, Falloff) * StampPower);

			double dx = ((LocalUV.X / SquareRadius) + 1.0) / 2.0;
			double dy = ((LocalUV.Y / SquareRadius) + 1.0) / 2.0;

			FColor SampledByteColor;
			if (GS::SampleTextureBufferAtUV(ImageBuffer->GetData(), ImageDims.X, ImageDims.Y,
				FVector2d(dx, dy), SampledByteColor))
			{
				FLinearColor SampledLinear = (bImageIsSRGB) ? FLinearColor(SampledByteColor) : SampledByteColor.ReinterpretAsLinear();

				if (bUseImageColor)
				{
					ResultColor = (Vector4f)SampledLinear;
				}
				else
				{
					float MaskAlpha = 0.0f;
					switch (AlphaSource) {
						case EImageStampAlphaSource::Red:    MaskAlpha = SampledLinear.R; break;
						case EImageStampAlphaSource::Green:  MaskAlpha = SampledLinear.G; break;
						case EImageStampAlphaSource::Blue:   MaskAlpha = SampledLinear.B; break;
						case EImageStampAlphaSource::Alpha:  MaskAlpha = SampledLinear.A; break;
						case EImageStampAlphaSource::MaxRGB: MaskAlpha = FMath::Max3(SampledLinear.R, SampledLinear.G, SampledLinear.B); break;
					}
					ResultColor = Vector4f(StrokeColor.X, StrokeColor.Y, StrokeColor.Z, MaskAlpha);
				}

				if (bMultiplyWithBrushAlpha)
					ResultColor.W *= BrushAlpha;
			}

			return ResultColor;
		}
	};
}


/**
 * Per-stroke painting state. Wraps GS::SurfacePaintStroke with our cache-aware
 * radial-stamp helper. Mirrors FSurfacePaintStroke from the editor tool, minus
 * the textured-stamp path (no image stamps at runtime).
 */
class FCTTexturePaintStroke : public GS::SurfacePaintStroke
{
public:
	unsafe_vector<int> FramePoints;
	const FCTTexturePaintSurfaceCache* CurCache = nullptr;
	TArray<int32> TmpBuffer1;
	TArray<const FSparsePointOctreeCell*> OctreeQueryCache;

	const FDynamicMesh3* TargetMesh = nullptr;
	int InitialTriangleID = -1;
	int InitialGroupID = -1;
	int UVIslandIndex = -1;
	bool bFilterByUVIsland = false;
	bool bFilterByGroup = false;

	double StokeAlpha = 1.0f;

	void BeginStrokeExt(const FCTTexturePaintSurfaceCache* SurfaceCache)
	{
		CurCache = SurfaceCache;
		BeginStroke();
	}

	void ComputeStampPoints(Frame3d StampFrame, double Radius,
		const TSet<int32>* TriangleROIFilter = nullptr)
	{
		FramePoints.clear();
		TmpBuffer1.Reset();
		CurCache->ProcessTexelsInRadius(StampFrame.Origin, Radius,
			[&](int PointID, const GS::TexelPoint3d& Point) {
				if (TriangleROIFilter && TriangleROIFilter->Contains(Point.TriangleID) == false)
					return;
				if (bFilterByUVIsland && Point.UVIsland != UVIslandIndex)
					return;
				if (bFilterByGroup && TargetMesh->GetTriangleGroup(Point.TriangleID) != InitialGroupID)
					return;
				FramePoints.add(PointID);
			}, TmpBuffer1, OctreeQueryCache);
	}

	void AppendStrokeStamp_Radial(
		Frame3d StampFrame, double Radius,
		double Falloff, double StampPower, Vector4f StrokeColor,
		double StrokeAlpha,
		GS::SurfaceTexelColorCache& UseColorCache,
		TFunctionRef<void(int TexelPointID, const Vector2i& PixelPos, const Vector4f& NewColor)> WritePixelFunc,
		const TSet<int32>* TriangleROIFilter = nullptr)
	{
		FramePoints.clear();
		ComputeStampPoints(StampFrame, Radius, TriangleROIFilter);

		local::Stamp_Radial Stamp;
		Stamp.StrokeColor = StrokeColor;
		Stamp.StampPower = StampPower;
		Stamp.Falloff = Falloff;
		auto RadialStampFunc = [&Stamp](Vector3d SamplePos, const Frame3d& StampFrame, double StampRadius) {
			return Stamp.Evaluate(SamplePos, StampFrame, StampRadius);
		};

		AppendStrokeStamp(StampFrame, Radius, RadialStampFunc, StrokeAlpha,
			CurCache->Sampling, FramePoints.get_view(), UseColorCache, WritePixelFunc);
	}

	void AppendStrokeStamp_Textured(
		Frame3d StampFrame, double Radius,
		FunctionRef<Vector4f(Vector3d SamplePos, const Frame3d& StampFrame, double StampRadius)> StampFunc,
		double StrokeAlpha,
		GS::SurfaceTexelColorCache& UseColorCache,
		TFunctionRef<void(int TexelPointID, const Vector2i& PixelPos, const Vector4f& NewColor)> WritePixelFunc,
		const TSet<int32>* TriangleROIFilter = nullptr)
	{
		FramePoints.clear();
		ComputeStampPoints(StampFrame, Radius, TriangleROIFilter);

		AppendStrokeStamp(StampFrame, Radius, StampFunc, StrokeAlpha,
			CurCache->Sampling, FramePoints.get_view(), UseColorCache, WritePixelFunc);
	}
};


class FCTTexturePaint_BrushColorChange : public FToolCommandChange
{
public:
	struct ChangeInfo
	{
		int PointID;
		FLinearColor InitialColor;
		FLinearColor FinalColor;
	};
	double ChangeAlpha = 1.0f;
	TArray<ChangeInfo> ChangeList;

	virtual void Apply(UObject* Object) override
	{
		if (UCTRuntimeTexturePaintTool* Tool = Cast<UCTRuntimeTexturePaintTool>(Object))
			Tool->UndoRedoBrushStroke(*this, false);
	}
	virtual void Revert(UObject* Object) override
	{
		if (UCTRuntimeTexturePaintTool* Tool = Cast<UCTRuntimeTexturePaintTool>(Object))
			Tool->UndoRedoBrushStroke(*this, true);
	}
	virtual FString ToString() const override { return TEXT("FCTTexturePaint_BrushColorChange"); }
};


namespace
{
	const FString CTTexturePaintIndicatorGizmoType = TEXT("CTRuntimeTexturePaintIndicatorGizmoType");
}


UCTRuntimeTexturePaintToolBuilder::UCTRuntimeTexturePaintToolBuilder()
{
	SourceMaterialPath = FSoftObjectPath(TEXT("/Game/CotanContent/M_PixelPaint_BaseColor.M_PixelPaint_BaseColor"));
	InitialTextureSize = 2048;
}

bool UCTRuntimeTexturePaintToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return GS::GetSingleTargetMeshSO() != nullptr;
}

UInteractiveTool* UCTRuntimeTexturePaintToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTRuntimeTexturePaintTool* NewTool = NewObject<UCTRuntimeTexturePaintTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->TargetMesh = GS::GetSingleTargetMeshSO();

	// Prefer the target's MaterialSet, when present: each GSMaterial becomes a paintable
	// slot. The active slot drives the live paint MID and seeds the paint texture from its
	// BaseColor image; non-active slots render with their own MIDs. Falls back to the
	// configured SourceMaterialPath/InitialTextureSize when no MaterialSet is present.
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


UCTRuntimeTexturePaintTool::UCTRuntimeTexturePaintTool()
{
	SetToolDisplayName(LOCTEXT("ToolName", "Texture Paint"));
}


void UCTRuntimeTexturePaintTool::Setup()
{
	UCTRuntimeBaseTextureEditTool::Setup();

	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::CTRuntimeTexturePaintTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::CTRuntimeTexturePaintTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::CTRuntimeTexturePaintTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::CTRuntimeTexturePaintTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTRuntimeTexturePaintToolSettings>(this);
	Settings->RestoreProperties(this);
	AddToolPropertySource(Settings);

	Settings->WatchProperty(Settings->bNearestFilter, [this](bool bEnable) {
		SetNearestFilteringOverride(bEnable);
	});
	SetNearestFilteringOverride(Settings->bNearestFilter);

	StampManager = MakeShared<FStampManager>();
	StampManager->AddDefaultStampsFolder();
	StampManager->ScanFolders();
	if (Settings->ActiveStampIndex >= StampManager->GetNumStamps())
		Settings->ActiveStampIndex = -1;

	GetToolManager()->GetPairedGizmoManager()->RegisterGizmoType(CTTexturePaintIndicatorGizmoType, NewObject<UBrushStampIndicatorBuilder>());
	BrushIndicator = GetToolManager()->GetPairedGizmoManager()->CreateGizmo<UBrushStampIndicator>(CTTexturePaintIndicatorGizmoType, FString(), this);
	BrushIndicator->LineThickness = 1.0;
	BrushIndicator->bDrawIndicatorLines = true;
	BrushIndicator->bDrawSecondaryLines = true;
	BrushIndicator->bDrawRadiusCircle = true;
	BrushIndicator->LineColor = FLinearColor(0.9f, 0.4f, 0.4f);

	if (PreviewMesh) {
		FAxisAlignedBox3d MeshBounds;
		PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {
			MeshBounds = Mesh.GetBounds();
		});

		FTransform InitialTransform = TargetMesh ? TargetMesh->GetTransform() : FTransform::Identity;
		TargetScale = (FVector3d)InitialTransform.GetScale3D();

		FVector3d WorldDimensions = MeshBounds.Diagonal() * TargetScale.GetAbs();
		double AvgDimension = (WorldDimensions.X + WorldDimensions.Y + WorldDimensions.Z) / 3.0;
		BrushWorldSizeRange = TInterval<double>(AvgDimension * 0.01, AvgDimension * 0.5);
	}

	bool bHaveUVLayer = true;
	if (PreviewMesh) {
		PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {
			const FDynamicMeshUVOverlay* UVOverlay = (Mesh.HasAttributes()) ? Mesh.Attributes()->PrimaryUV() : nullptr;
			if (UVOverlay == nullptr || UVOverlay->ElementCount() == 0)
				bHaveUVLayer = false;
		});
	}
	if (!bHaveUVLayer) {
		GetToolManager()->DisplayMessage(
			LOCTEXT("MissingUVs", "Mesh has no UVs, so it is not paintable. Generate UVs for it first."),
			EToolMessageLevel::UserWarning);
	}
}


void UCTRuntimeTexturePaintTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
		TEXT("ToggleNearest"),
		LOCTEXT("ToggleNearest", "Toggle Nearest Filtering"),
		LOCTEXT("ToggleNearest_Tooltip", "Toggle the active filtering mode between Nearest and texture default"),
		EModifierKey::None, EKeys::N,
		[this]() {
			Settings->bNearestFilter = !Settings->bNearestFilter;
			SetNearestFilteringOverride(Settings->bNearestFilter);
			NotifyOfPropertyChangeByTool(Settings);
		});

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 200,
		TEXT("PickColor"),
		LOCTEXT("PickColor", "Pick Paint Color"),
		LOCTEXT("PickColor_Tooltip", "Sample the color under the cursor as the Paint color"),
		EModifierKey::Shift, EKeys::G,
		[this]() { PickColorAtCursor(false); });

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 201,
		TEXT("PickErase"),
		LOCTEXT("PickErase", "Pick Erase Color"),
		LOCTEXT("PickErase_Tooltip", "Sample the color under the cursor as the Erase color"),
		EModifierKey::Shift | EModifierKey::Control, EKeys::G,
		[this]() { PickColorAtCursor(true); });
}


void UCTRuntimeTexturePaintTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings) {
		Settings->SaveProperties(this);
	}

	GetToolManager()->GetPairedGizmoManager()->DestroyAllGizmosByOwner(this);
	BrushIndicator = nullptr;
	GetToolManager()->GetPairedGizmoManager()->DeregisterGizmoType(CTTexturePaintIndicatorGizmoType);

	bInStroke = false;
	bIsOrientedStroke = false;
	PendingOrientedStrokeState = -1;
	PendingPixelStamps.Reset();
	AccumStrokeStamps.Reset();
	OrientedStampQueue.Reset();
	if (ActiveStrokeInfo) {
		ActiveStrokeInfo->EndStroke();
		ActiveStrokeInfo.Reset();
	}
	SurfaceCache.Reset();
	ColorCache.Reset();
	ImageUpdateTracker.Reset();
	StampManager.Reset();

	UCTRuntimeBaseTextureEditTool::Shutdown(ShutdownType);
}


TSharedPtr<FImageStamp> UCTRuntimeTexturePaintTool::GetActiveStamp() const
{
	if (!StampManager || Settings == nullptr)
		return nullptr;
	return StampManager->GetStamp(Settings->ActiveStampIndex);
}


void UCTRuntimeTexturePaintTool::SetActiveStampByIndex(int Index)
{
	if (!Settings || !StampManager) return;
	if (Index < -1 || Index >= StampManager->GetNumStamps())
		Index = -1;
	Settings->ActiveStampIndex = Index;
	NotifyOfPropertyChangeByTool(Settings);
}


void UCTRuntimeTexturePaintTool::OnTick(float DeltaTime)
{
	if (bInStroke)
	{
		bool bStampPending = true;
		AccumStrokeTime += DeltaTime;

		double lazy = (double)Settings->Lazyness / 100.0;
		if (Settings->Lazyness > 0 && AccumStrokeTime < 0.15 * lazy)
		{
			bStampPending = false;
		}

		if (bStampPending) {
			double dt = (LastStampTime < 0) ? 1.0 : (AccumStrokeTime - LastStampTime);

			FRay NextStampRay = CurWorldRay;
			FVector2d NextStampCursorPos = CurWorldRayCursorPos;
			if (Settings->Lazyness > 0) {
				double t = FMathd::Lerp(0.05, 1.0, GS::Pow(1.0 - lazy, 4.0));
				FVector2d LerpCursorPos = Lerp(LastStampWorldRayCursorPos, CurWorldRayCursorPos, t);
				if (Distance(LerpCursorPos, CurWorldRayCursorPos) > 1.0) {
					NextStampCursorPos = LerpCursorPos;
					NextStampRay = LastViewInfo.GetRayAtPixel(NextStampCursorPos);
				}
			}

			AddStampFromWorldRay(NextStampCursorPos, NextStampRay, dt);
			LastStampTime = AccumStrokeTime;
			LastStampWorldRay = NextStampRay;
			LastStampWorldRayCursorPos = NextStampCursorPos;
		}
	}

	if (BrushIndicator) {
		BrushIndicator->bVisible = (PreviewMesh != nullptr);
		float FalloffT = (float)Settings->Falloff / 100.0f;
		BrushIndicator->Update((float)GetBrushSizeWorld() * 0.5f,
			IndicatorWorldFrame.ToFTransform(), 1.0f - FalloffT);
	}

	CompletePendingPaintOps();
}


void UCTRuntimeTexturePaintTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	UCTRuntimeBaseTextureEditTool::Render(RenderAPI);
}


void UCTRuntimeTexturePaintTool::OnActiveTargetTextureInitialized()
{
	ImageUpdateTracker = MakeShared<GS::SubGridMask2>();
	ImageUpdateTracker->Initialize(PaintTextureWidth, PaintTextureHeight, 64);

	FVector2i ImageDimensions(PaintTextureWidth, PaintTextureHeight);
	SurfaceCache = MakeShared<FCTTexturePaintSurfaceCache>();
	// With a multi-material target, restrict the paint cache to triangles whose mesh
	// MaterialID matches the active slot — other slots own different textures and UV layouts.
	const int FilterMaterialID = (GetNumSourceGSMaterials() > 1) ? GetActiveSourceMaterialIndex() : -1;
	int RetCode = SurfaceCache->Initialize(PreviewMesh->GetMesh(), ImageDimensions, 0, FilterMaterialID);
	if (RetCode < 0) {
		GetToolManager()->DisplayMessage(LOCTEXT("MissingUVs2",
			"Could not build SurfaceCache for input mesh, so it is not paintable. Possibly no valid UVs?"),
			EToolMessageLevel::UserWarning);
		SurfaceCache.Reset();
		return;
	}

	ColorCache = MakeShared<GS::SurfaceTexelColorCache>();
	ColorCache->Initialize(SurfaceCache->Sampling.NumSamples(), [&](int PointID) {
		const auto& TexelInfo = SurfaceCache->Sampling[PointID];
		FColor ByteColor = TextureColorBuffer4b[TexelInfo.PixelPos.Y * ImageDimensions.X + TexelInfo.PixelPos.X];
		return (GS::Vector4f)ConvertToLinear(ByteColor);
	});
}


void UCTRuntimeTexturePaintTool::OnPreActiveSourceMaterialChanging()
{
	// The outgoing texture/cache is about to be torn down; abort any in-progress stroke
	// so that pending paint ops, undo records, and oriented-stamp queues don't reference
	// stale state.
	if (bInStroke)
		CancelActiveStroke();

	if (ActiveStrokeInfo) {
		ActiveStrokeInfo->EndStroke();
		ActiveStrokeInfo.Reset();
	}
	PendingPixelStamps.Reset();
	AccumStrokeStamps.Reset();
	OrientedStampQueue.Reset();
	SurfaceCache.Reset();
	ColorCache.Reset();
	ImageUpdateTracker.Reset();
	LastHitTriangleID = -1;
	LastHitPixel = UE::Geometry::FVector2i(-1, -1);
	LastHitUVPos = FVector2f(-1, -1);
}


// ---- Click/drag/hover ----

FInputRayHit UCTRuntimeTexturePaintTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	if (!IsActivePaintTextureValid() || !PreviewMesh || !SurfaceCache)
		return FInputRayHit();
	FHitResult OutHit;
	if (PreviewMesh->FindRayIntersection(PressPos.WorldRay, OutHit))
		return FInputRayHit(OutHit.Distance);
	return FInputRayHit();
}

void UCTRuntimeTexturePaintTool::OnClickPress(const FInputDeviceRay& PressPos)
{
	if (!IsActivePaintTextureValid() || !SurfaceCache || !ColorCache)
		return;
	if (SurfaceCache->Sampling.NumSamples() == 0)
		return;

	ActiveStrokeInfo = MakeShared<FCTTexturePaintStroke>();
	const FIndex4i ChannelFlags = Settings->ChannelFilter.AsFlags();
	ActiveStrokeInfo->ChannelMask = Vector4f((float)ChannelFlags.A, (float)ChannelFlags.B, (float)ChannelFlags.C, (float)ChannelFlags.D);
	ActiveStrokeInfo->StokeAlpha = Settings->Alpha;

	if (LastHitTriangleID >= 0 && PreviewMesh) {
		ActiveStrokeInfo->TargetMesh = PreviewMesh->GetMesh();
		ActiveStrokeInfo->InitialTriangleID = LastHitTriangleID;
		ActiveStrokeInfo->InitialGroupID = PreviewMesh->GetMesh()->GetTriangleGroup(LastHitTriangleID);
		ActiveStrokeInfo->UVIslandIndex = SurfaceCache->TriUVIslandIndex[LastHitTriangleID];
		ActiveStrokeInfo->bFilterByUVIsland = Settings->bRestrictToUVIsland;
		ActiveStrokeInfo->bFilterByGroup = Settings->bRestrictToGroup;
	}

	ActiveStrokeInfo->BeginStrokeExt(SurfaceCache.Get());

	bInStroke = true;
	AccumStrokeTime = 0.0;
	LastStampTime = -99999;
	CurWorldRay = PressPos.WorldRay;
	CurWorldRayCursorPos = PressPos.ScreenPosition;
	LastStampWorldRay = CurWorldRay;
	LastStampWorldRayCursorPos = CurWorldRayCursorPos;
	AccumPathLength = 0;
	AccumStrokeStamps.Reset();
	OrientedStampQueue.Reset();

	const bool bHaveStamp = (GetActiveStamp() != nullptr);
	bIsOrientedStroke = (bHaveStamp && Settings->bAlignToStroke);
	PendingOrientedStrokeState = bIsOrientedStroke ? 0 : -1;
}

void UCTRuntimeTexturePaintTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
	CurWorldRay = DragPos.WorldRay;
	CurWorldRayCursorPos = DragPos.ScreenPosition;
}

void UCTRuntimeTexturePaintTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
	if (!bInStroke)
		return;

	// On mouse-up in an oriented stroke, we may not have placed any stamps yet because
	// we were waiting for the stroke direction to stabilize. In that case, drop a single
	// un-oriented stamp at the initial click point so the user gets a stamp at the
	// expected position.
	if (bIsOrientedStroke) {
		if (PendingOrientedStrokeState >= 0)
			PendingPixelStamps.Add(PendingInitialStamp);
		else
			PushPendingOrientedStrokesToQueue(true);
	}
	bIsOrientedStroke = false;
	PendingOrientedStrokeState = -1;

	bInStroke = false;
	CompletePendingPaintOps();

	if (ActiveStrokeInfo && ColorCache)
	{
		TUniquePtr<FCTTexturePaint_BrushColorChange> NewChange = MakeUnique<FCTTexturePaint_BrushColorChange>();
		NewChange->ChangeList.SetNum((int)ActiveStrokeInfo->GetNumStrokePoints());
		NewChange->ChangeAlpha = ActiveStrokeInfo->StokeAlpha;
		int Index = 0;
		ActiveStrokeInfo->EnumerateStrokePoints([&](const FCTTexturePaintStroke::StrokePoint& Point) {
			NewChange->ChangeList[Index].PointID = Point.Index;
			NewChange->ChangeList[Index].InitialColor = (FLinearColor)Point.OriginalColor;
			NewChange->ChangeList[Index].FinalColor = (FLinearColor)ColorCache->GetColor(Point.Index);
			Index++;
		});
		GetToolManager()->EmitObjectChange(this, MoveTemp(NewChange), LOCTEXT("PaintStroke", "Paint Stroke"));

		ActiveStrokeInfo->EndStroke();
		ActiveStrokeInfo.Reset();
	}

	AccumStrokeStamps.Reset();
	Settings->Palette.AddNewPaletteColor(Settings->PaintColor);
}

void UCTRuntimeTexturePaintTool::OnTerminateDragSequence()
{
	if (bInStroke)
		CancelActiveStroke();
}

void UCTRuntimeTexturePaintTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::CTRuntimeTexturePaintTool_ShiftModifier) {
		bShiftToggle = bIsOn;
	} else if (ModifierID == local::CTRuntimeTexturePaintTool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}


FInputRayHit UCTRuntimeTexturePaintTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	if (!PreviewMesh)
		return FInputRayHit();
	FHitResult OutHit;
	if (PreviewMesh->FindRayIntersection(PressPos.WorldRay, OutHit))
		return FInputRayHit(OutHit.Distance, OutHit.Normal);
	return FInputRayHit();
}

void UCTRuntimeTexturePaintTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
	OnUpdateHover(DevicePos);
}

bool UCTRuntimeTexturePaintTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	if (!PreviewMesh)
		return true;
	FHitResult OutHit;
	if (PreviewMesh->FindRayIntersection(DevicePos.WorldRay, OutHit))
	{
		IndicatorWorldFrame = FFrame3d(OutHit.ImpactPoint, OutHit.Normal);

		FVector3d LocalPoint, LocalNormal;
		ComputeHitPixel(DevicePos.WorldRay, OutHit, LocalPoint, LocalNormal,
			LastHitTriangleID, LastHitUVPos, LastHitPixel);
	}
	return true;
}

void UCTRuntimeTexturePaintTool::OnEndHover()
{
	LastHitUVPos = FVector2f(-1, -1);
	LastHitPixel = FVector2i(-1, -1);
	LastHitTriangleID = -1;
}


// ---- Painting ----

void UCTRuntimeTexturePaintTool::AddStampFromWorldRay(const FVector2d& CursorPos, const FRay& WorldRay, double dt)
{
	if (!PreviewMesh)
		return;

	FHitResult OutHit;
	bool bHit = PreviewMesh->FindRayIntersection(WorldRay, OutHit);
	if (!bHit)
		return;

	FVector3d LocalPoint, LocalNormal;
	FVector2i HitPixel; FVector2f HitUVPos;
	bool bOK = ComputeHitPixel(WorldRay, OutHit, LocalPoint, LocalNormal, LastHitTriangleID, HitUVPos, HitPixel);
	if (!bOK)
		return;
	LastHitUVPos = HitUVPos;

	FVector3d LocalViewRight = TargetTransform.InverseTransformVector(CameraState.Right());
	FFrame3d HitFrame(LocalPoint, LocalNormal);
	HitFrame.ConstrainedAlignAxis(0, LocalViewRight, HitFrame.Z());

	IndicatorWorldFrame = FFrame3d(TargetTransform.TransformPosition(LocalPoint),
		TargetTransform.TransformNormal(LocalNormal));

	bool bApplyStamp = true;

	// Oriented-stroke alignment: defer the first stamp until the cursor has moved far enough
	// that we have a stable tangent direction. Subsequent stamps incrementally align their
	// X-axis to a smoothed tangent computed from recent accumulated stamps.
	if (bIsOrientedStroke) {
		if (PendingOrientedStrokeState >= 0) {
			if (PendingOrientedStrokeState == 0) {
				PendingInitialStamp = FPendingStamp{ FRay3d(WorldRay), CursorPos, HitFrame, OutHit.FaceIndex, HitPixel, dt };
				bApplyStamp = false;
				PendingOrientedStrokeState = 1;
			}
			else if (PendingOrientedStrokeState > 0 && Distance(CursorPos, PendingInitialStamp.CursorPos) < 5.0) {
				bApplyStamp = false;
				PendingOrientedStrokeState++;
			}
			else {
				FVector3d InitialTangent = HitFrame.Origin - PendingInitialStamp.LocalFrame.Origin;
				if (InitialTangent.Normalize())
					PendingInitialStamp.LocalFrame.AlignAxis(0, InitialTangent);
				AccumStrokeStamps.Add(PendingInitialStamp);
				PendingPixelStamps.Add(PendingInitialStamp);
				PendingOrientedStrokeState = -1;
			}
		}

		if (AccumStrokeStamps.Num() > 0) {
			FVector3d Tangent = HitFrame.Origin - AccumStrokeStamps.Last().LocalFrame.Origin;
			if (Tangent.Normalize())
				HitFrame.ConstrainedAlignAxis(0, Tangent, HitFrame.Z());
			else
				bApplyStamp = false;
		}
	}

	if (LastStampTime > 0) {
		double StepDist = Distance(LastHitFrame.Origin, HitFrame.Origin);
		AccumPathLength += StepDist;
		double StampSpacing = ((double)Settings->Spacing / 100.0) * GetBrushSizeLocal();
		if (AccumPathLength < StampSpacing)
			bApplyStamp = false;
	}

	TArray<FPendingStamp>& UseStampQueue = (bIsOrientedStroke) ? OrientedStampQueue : PendingPixelStamps;

	LastHitFrame = HitFrame;
	LastHitPixel = HitPixel;
	if (bApplyStamp)
	{
		FPendingStamp NewStamp{ FRay3d(WorldRay), CursorPos, HitFrame, OutHit.FaceIndex, HitPixel, dt };

		// If stamp moved too far since the last applied stamp, add interpolated stamps along the path
		// using LastViewInfo to recompute world rays at intermediate cursor positions.
		int UseInterpSpacing = GS::Max(2, Settings->Spacing);
		double StampSpacing = ((double)UseInterpSpacing / 100.0) * GetBrushSizeLocal();
		if (AccumStrokeStamps.Num() > 0) {
			const FPendingStamp& LastStamp = AccumStrokeStamps.Last();
			double StampGap = Distance(NewStamp.LocalFrame.Origin, LastStamp.LocalFrame.Origin);
			if (StampGap > 1.9 * StampSpacing) {
				int N = GS::Min((int)(StampGap / StampSpacing), 1000);
				for (int k = 1; k < N; ++k) {
					double t = (double)k / (double)N;

					FVector2d InterpCursorPos = Lerp(LastStamp.CursorPos, NewStamp.CursorPos, t);
					FRay3d InterpRay = LastViewInfo.GetRayAtPixel(InterpCursorPos);

					FHitResult InterpHit;
					bool bInterpHit = PreviewMesh->FindRayIntersection(InterpRay, InterpHit);
					if (bInterpHit) {
						FVector3d InterpLocalPoint, InterpLocalNormal;
						FVector2i InterpHitPixel; FVector2f InterpUVPos; int InterpHitTriangleID;
						if (ComputeHitPixel(InterpRay, InterpHit, InterpLocalPoint, InterpLocalNormal,
							InterpHitTriangleID, InterpUVPos, InterpHitPixel)) {

							FQuaterniond InterpRotation(LastStampFrame.Rotation, HitFrame.Rotation, t);
							FFrame3d InterpHitFrame(InterpLocalPoint, InterpRotation);
							InterpHitFrame.AlignAxis(2, InterpLocalNormal);

							UseStampQueue.Add(FPendingStamp{ InterpRay, InterpCursorPos, InterpHitFrame, InterpHitTriangleID, InterpHitPixel, t * dt });
						}
					}
				}
			}
		}

		AccumStrokeStamps.Add(NewStamp);
		UseStampQueue.Add(NewStamp);
		LastStampFrame = HitFrame;
		AccumPathLength = 0;
	}
}


void UCTRuntimeTexturePaintTool::PushPendingOrientedStrokesToQueue(bool bIsEndStroke)
{
	int N = OrientedStampQueue.Num();
	if (N == 0 || (N == 1 && !bIsEndStroke))
		return;

	// Re-orient each queued stamp using the tangent between its neighbors. Once oriented, they
	// move from the oriented queue to the regular pending queue.
	for (int k = 0; k < N - 1; ++k)
	{
		FPendingStamp& Cur = OrientedStampQueue[k];
		const FPendingStamp& Prev = (k == 0) ? LastAppliedStamp : OrientedStampQueue[k - 1];
		const FPendingStamp& Next = OrientedStampQueue[k + 1];
		FVector3d Tangent = Next.LocalFrame.Origin - Prev.LocalFrame.Origin;
		if (Tangent.Normalize())
			Cur.LocalFrame.ConstrainedAlignAxis(0, Tangent, Cur.LocalFrame.Z());
		PendingPixelStamps.Add(Cur);
	}
	if (bIsEndStroke) {
		PendingPixelStamps.Add(OrientedStampQueue[N - 1]);
		OrientedStampQueue.Reset();
	}
	else {
		// Keep the last queued stamp around so the next call has a "Cur" with a valid Next.
		FPendingStamp Tmp = OrientedStampQueue.Last();
		OrientedStampQueue.SetNum(1, EAllowShrinking::No);
		OrientedStampQueue[0] = Tmp;
	}
}


void UCTRuntimeTexturePaintTool::CompletePendingPaintOps()
{
	if (bIsOrientedStroke)
		PushPendingOrientedStrokesToQueue(false);
	ApplyPendingStamps_Brush();
}


void UCTRuntimeTexturePaintTool::ApplyPendingStamps_Brush()
{
	if (PendingPixelStamps.Num() == 0) return;
	if (!ActiveStrokeInfo || !ColorCache || !SurfaceCache || !ImageUpdateTracker) {
		PendingPixelStamps.Reset();
		return;
	}

	const FLinearColor PaintColor = (bShiftToggle || bCtrlToggle) ? Settings->EraseColor : Settings->PaintColor;

	TSharedPtr<FImageStamp> ActiveStamp = GetActiveStamp();
	const bool bHaveStamp = ActiveStamp.IsValid();

	AxisBox2i AccumPixelRect = AxisBox2i::Empty();
	bool bImageModified = false;

	for (FPendingStamp& Stamp : PendingPixelStamps)
	{
		double UseRadius = GetBrushSizeLocal() * 0.5;

		// Connected-area mode: grow triangle ROI from the hit triangle, only including
		// triangles whose edges pass within the brush radius of the stamp center.
		StampStartROI.Reset();
		StampTempROIBuffer.Reset();
		StampTriangleROI.Reset();
		if (Settings->AreaType == ECTTexturePaintBrushAreaType::Connected)
		{
			FRay3d LocalRay = TargetTransform.InverseTransformRay(Stamp.WorldRay);
			double BrushROIRadiusSqr = UseRadius * UseRadius;
			StampStartROI.Add(Stamp.TriangleID);
			const FDynamicMesh3* SurfaceMesh = PreviewMesh->GetMesh();
			FMeshConnectedComponents::GrowToConnectedTriangles(SurfaceMesh, StampStartROI, StampTriangleROI, &StampTempROIBuffer,
				[&](int t1, int t2)
			{
				FVector3d A, B, C;
				SurfaceMesh->GetTriVertices(t2, A, B, C);
				if (VectorUtil::NormalDirection(A, B, C).Dot(LocalRay.Direction) > 0)
					return false;

				bool bInsideROI =
					(FSegment3d(A, B).DistanceSquared(Stamp.LocalFrame.Origin) < BrushROIRadiusSqr) ||
					(FSegment3d(B, C).DistanceSquared(Stamp.LocalFrame.Origin) < BrushROIRadiusSqr) ||
					(FSegment3d(C, A).DistanceSquared(Stamp.LocalFrame.Origin) < BrushROIRadiusSqr);
				return bInsideROI;
			});
		}
		const TSet<int32>* UseTriangleROIFilter = (StampTriangleROI.Num() > 0) ? &StampTriangleROI : nullptr;

		double UseFalloff = (double)Settings->Falloff / 100.0;
		double StampPower = GS::Pow((double)Settings->Flow / 100.0 + 0.05, 4.0);
		StampPower = GS::Clamp(StampPower, 0.0, 1.0);

		const float UseStrokeAlpha = Settings->Alpha;

		auto WriteBufferFunc = [&](int TexelPointID, const Vector2i& PixelPos, const Vector4f& NewLinearColor)
		{
			FColor NewFColor = ConvertToFColor((FLinearColor)NewLinearColor);
			int ImageIndex = PixelPos.Y * PaintTextureWidth + PixelPos.X;
			if (TextureColorBuffer4b[ImageIndex] != NewFColor) {
				TextureColorBuffer4b[ImageIndex] = NewFColor;
				bImageModified = true;
			}
			AccumPixelRect.Contain(PixelPos);
			ImageUpdateTracker->MarkCell(PixelPos, 0xFF);
		};

		FFrame3d StampFrame = Stamp.LocalFrame;
		if (Settings->Rotation != 0)
			StampFrame.Rotate(FQuaterniond(StampFrame.Z(), (double)Settings->Rotation, true));

		if (bHaveStamp)
		{
			local::Stamp_Image ImageStamp;
			ImageStamp.StrokeColor = (Vector4f)PaintColor;
			ImageStamp.bImageIsSRGB = ActiveStamp->IsSRGB();
			ImageStamp.ImageBuffer = &ActiveStamp->GetColorBuffer();
			ImageStamp.ImageDims = FVector2i(ActiveStamp->GetWidth(), ActiveStamp->GetHeight());
			ImageStamp.Falloff = UseFalloff;
			ImageStamp.StampPower = StampPower;
			ImageStamp.bMultiplyWithBrushAlpha = !Settings->bIgnoreFalloff;
			ImageStamp.bUseImageColor = (ActiveStamp->GetMode() == EImageStampMode::FullRGBA);
			ImageStamp.AlphaSource = ActiveStamp->GetAlphaSource();

			auto StampFunc = [&ImageStamp](Vector3d SamplePos, const Frame3d& InStampFrame, double InStampRadius) {
				return ImageStamp.Evaluate(SamplePos, InStampFrame, InStampRadius);
			};

			ActiveStrokeInfo->AppendStrokeStamp_Textured((GS::Frame3d)StampFrame, UseRadius,
				StampFunc, UseStrokeAlpha, *ColorCache,
				WriteBufferFunc, UseTriangleROIFilter);
		}
		else
		{
			ActiveStrokeInfo->AppendStrokeStamp_Radial((GS::Frame3d)StampFrame, UseRadius,
				UseFalloff, StampPower, (Vector4f)PaintColor,
				UseStrokeAlpha, *ColorCache,
				WriteBufferFunc, UseTriangleROIFilter);
		}

		LastAppliedStamp = Stamp;
	}

	PendingPixelStamps.Reset();
	if (!bImageModified)
		return;

	// Push dirty regions to the GPU. Coarse subgrid mask coalesces nearby touched
	// pixels into a small number of rectangular updates.
	ImageUpdateTracker->EnumerateMaskedRegions([&](const AxisBox2i& Region)
	{
		PushRegionImageUpdate(Region.Min.X, Region.Min.Y, Region.CountX(), Region.CountY());
	});
	ImageUpdateTracker->MarkAll(0);
}


void UCTRuntimeTexturePaintTool::CancelActiveStroke()
{
	PendingPixelStamps.Reset();

	if (ActiveStrokeInfo && ColorCache && SurfaceCache) {
		ActiveStrokeInfo->EnumerateStrokePoints([&](const FCTTexturePaintStroke::StrokePoint& Point) {
			ColorCache->SetColor(Point.Index, (Vector4f)Point.OriginalColor);

			FVector2i PixelPos = SurfaceCache->Sampling[Point.Index].PixelPos;
			int ImageIndex = PixelPos.Y * PaintTextureWidth + PixelPos.X;
			TextureColorBuffer4b[ImageIndex] = ConvertToFColor((FLinearColor)Point.OriginalColor);
		});
		ActiveStrokeInfo->EndStroke();
		ActiveStrokeInfo.Reset();
	}
	PushFullImageUpdate();

	bInStroke = false;
	bIsOrientedStroke = false;
	PendingOrientedStrokeState = -1;
	AccumStrokeStamps.Reset();
	OrientedStampQueue.Reset();
}


void UCTRuntimeTexturePaintTool::UndoRedoBrushStroke(const FCTTexturePaint_BrushColorChange& Change, bool bUndo)
{
	if (bInStroke)
		CancelActiveStroke();
	if (!ColorCache || !SurfaceCache)
		return;

	int N = Change.ChangeList.Num();
	for (int k = 0; k < N; ++k)
	{
		const auto& V = Change.ChangeList[k];
		FLinearColor NewColorLinear = bUndo ? V.InitialColor : V.FinalColor;
		ColorCache->SetColor(V.PointID, (Vector4f)NewColorLinear);

		FColor NewFColor = ConvertToFColor(NewColorLinear);
		FVector2i PixelPos = SurfaceCache->Sampling[V.PointID].PixelPos;
		int ImageIndex = PixelPos.Y * PaintTextureWidth + PixelPos.X;
		TextureColorBuffer4b[ImageIndex] = NewFColor;
	}

	PushFullImageUpdate();
}


// ---- Color picker / palette ----

void UCTRuntimeTexturePaintTool::PickColorAtCursor(bool bSecondary)
{
	if (!IsActivePaintTextureValid() || TextureColorBuffer4b.Num() == 0)
		return;
	if (LastHitUVPos.X < 0 || LastHitUVPos.Y < 0)
		return;

	FColor PickedColor = FColor::White;
	const bool bNearest = (ActivePaintTexture && ActivePaintTexture->Filter == TF_Nearest);
	if (GS::SampleTextureBufferAtUV(TextureColorBuffer4b.GetData(), PaintTextureWidth, PaintTextureHeight,
			(FVector2d)LastHitUVPos, PickedColor, bNearest))
	{
		FLinearColor Linear = ConvertToLinear(PickedColor);
		SetActiveColor(Linear, bSecondary, /*bDisableChangeNotification=*/false);
	}
}


void UCTRuntimeTexturePaintTool::SetActiveColor(FLinearColor NewColor, bool bSetSecondary, bool bDisableChangeNotification)
{
	if (bSetSecondary)
		Settings->EraseColor = NewColor;
	else
		Settings->PaintColor = NewColor;

	Settings->Palette.AddNewPaletteColor(NewColor);

	if (bDisableChangeNotification)
		Settings->SilentUpdateWatched();
	NotifyOfPropertyChangeByTool(Settings);
}


// ---- Brush size ----

double UCTRuntimeTexturePaintTool::GetBrushSizeWorld() const
{
	double t = FMath::Max(0.0f, Settings->BrushSize);
	t *= t;
	return BrushWorldSizeRange.Interpolate(t);
}

double UCTRuntimeTexturePaintTool::GetBrushSizeLocal() const
{
	double WorldSize = GetBrushSizeWorld();
	double ScaleFactor = (GS::Abs(TargetScale.X) + GS::Abs(TargetScale.Y) + GS::Abs(TargetScale.Z)) / 3.0;
	if (ScaleFactor < FMathd::ZeroTolerance)
		ScaleFactor = 1.0;
	return WorldSize / ScaleFactor;
}


#undef LOCTEXT_NAMESPACE
