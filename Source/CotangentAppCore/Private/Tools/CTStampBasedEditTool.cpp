#include "Tools/CTStampBasedEditTool.h"

#include "InteractiveToolManager.h"
#include "ToolDataVisualizer.h"

#include "PreviewMesh.h"
#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"

#include "Tools/GSToolUtils.h"
#include "Tools/CTToolUtils.h"
#include "GSToolsSystem.h"
#include "Util/MeshDecalROI.h"
#include "Util/ImageUtils.h"
#include "Tools/BrushToolUtils.h"

#include "InputBehaviors/GSClickOrDragBehavior.h"

#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "PixelFormat.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "DynamicSubmesh3.h"
#include "FrameTypes.h"
#include "VectorUtil.h"

#include "Sampling/SurfaceTexelSampling.h"
#include "Grid/GSSubGridMask2.h"
#include "Spatial/SparseDynamicPointOctree3.h"
#include "Spatial/PointSetTree2.h"
#include "Utility/GSUETextureUtil.h"   // GS::SampleTextureBufferAtUV

#include "Async/ParallelFor.h"

#include "ImageCore.h"

#include "FalAISubsystem.h"


using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UCTStampBasedEditTool"


namespace local
{
	static const int UCTStampBasedEditTool_CtrlModifier = 1;
}


UCTStampBasedEditToolBuilder::UCTStampBasedEditToolBuilder()
{
	SourceMaterialPath = FSoftObjectPath(TEXT("/Game/CotanContent/M_PixelPaint_BaseColor.M_PixelPaint_BaseColor"));
	StampPreviewMaterialPath = FSoftObjectPath(TEXT("/Game/CotanContent/M_Stamp_BaseColor.M_Stamp_BaseColor"));
	PostCaptureMaterialPath = FSoftObjectPath(TEXT("/Game/CotanContent/M_MaskedStamp_BaseColor.M_MaskedStamp_BaseColor"));
	InitialTextureSize = 2048;
}

bool UCTStampBasedEditToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return GS::GetSingleTargetMeshSO() != nullptr;
}

UInteractiveTool* UCTStampBasedEditToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTStampBasedEditTool* NewTool = NewObject<UCTStampBasedEditTool>(SceneState.ToolManager);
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

	UMaterialInterface* StampMaterial = nullptr;
	if (StampPreviewMaterialPath.IsValid()) {
		StampMaterial = Cast<UMaterialInterface>(StampPreviewMaterialPath.TryLoad());
	}
	NewTool->StampPreviewSourceMaterial = StampMaterial;

	UMaterialInterface* PostCaptureMaterial = nullptr;
	if (PostCaptureMaterialPath.IsValid()) {
		PostCaptureMaterial = Cast<UMaterialInterface>(PostCaptureMaterialPath.TryLoad());
	}
	NewTool->PostCaptureSourceMaterial = PostCaptureMaterial;

	NewTool->InitialTextureWidth = InitialTextureSize;
	NewTool->InitialTextureHeight = InitialTextureSize;

	return NewTool;
}


UCTStampBasedEditTool::UCTStampBasedEditTool()
{
	SetToolDisplayName(LOCTEXT("ToolName", "Stamp Based Edit"));
}


void UCTStampBasedEditTool::Setup()
{
	UCTRuntimeBaseTextureEditTool::Setup();

	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::UCTStampBasedEditTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	DragBehavior->bUpdateModifiersDuringDrag = true;
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	Settings = NewObject<UCTStampBasedEditToolSettings>(this);
	Settings->RestoreProperties(this);
	AddToolPropertySource(Settings);

	Settings->WatchProperty(Settings->StampRadius, [this](float) {
		if (bHaveCenter) RecomputeROIMesh();
	});
	Settings->WatchProperty(Settings->StampRotation, [this](float) {
		if (bHaveCenter) RecomputeROIMesh();
	});
	Settings->WatchProperty(Settings->BlendInnerRadius, [this](float) {
		RecomposeStampImage();
	});
	Settings->WatchProperty(Settings->BlendFalloffWidth, [this](float) {
		RecomposeStampImage();
	});

	if (TargetMesh) {
		ROIPreviewMesh = NewObject<UPreviewMesh>(this);
		ROIPreviewMesh->CreateInWorld(TargetWorld, TargetMesh->GetTransform());
		GS::ConfigurePreviewMeshForToolSystem(ROIPreviewMesh, false);
	}

	if (StampPreviewSourceMaterial) {
		StampPreviewMID = UMaterialInstanceDynamic::Create(StampPreviewSourceMaterial, this);
	}
	UMaterialInterface* PostCaptureParent = PostCaptureSourceMaterial ? PostCaptureSourceMaterial.Get() : StampPreviewSourceMaterial.Get();
	if (PostCaptureParent) {
		PostCaptureStampMID = UMaterialInstanceDynamic::Create(PostCaptureParent, this);
	}
	InitializeStampPreviewMaterial();
}


void UCTStampBasedEditTool::ConfigureStampMID(UMaterialInstanceDynamic* MID)
{
	if (!MID) return;
	MID->SetTextureParameterValue(SourceTextureParamName, StampPreviewTexture);
	if (UGSMaterial* GSMat = GetActiveSourceGSMaterial()) {
		MID->SetScalarParameterValue(TEXT("MetallicVal"), GSMat->Metallic);
		MID->SetScalarParameterValue(TEXT("RoughnessVal"), GSMat->Roughness);
		MID->SetScalarParameterValue(TEXT("SpecularVal"), GSMat->Specular);
	}
}


void UCTStampBasedEditTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings) {
		Settings->SaveProperties(this);
	}

	// If the user is accepting with a captured/generated stamp that was never baked, do
	// the ApplyStamp now so it gets committed by the base-class CommitActivePaintToSourceMaterial
	// below. Match the parent's "anything but Cancel persists" convention.
	if (ShutdownType != EToolShutdownType::Cancel && bHaveCapture && bHaveUnappliedStamp) {
		ApplyStamp();
	}

	// Drop ActiveROI / TextureEditCache before the base class destroys its PreviewMesh —
	// both hold const FDynamicMesh3* into PreviewMesh's internal mesh.
	ActiveROI.Reset();
	TextureEditCache.Reset();

	if (ROIPreviewMesh) {
		ROIPreviewMesh->ClearOverrideRenderMaterial();
		ROIPreviewMesh->Disconnect();
		ROIPreviewMesh = nullptr;
	}
	StampPreviewMID = nullptr;
	PostCaptureStampMID = nullptr;
	StampPreviewTexture = nullptr;
	StampPreviewSourceMaterial = nullptr;
	PostCaptureSourceMaterial = nullptr;

	UCTRuntimeBaseTextureEditTool::Shutdown(ShutdownType);
}


void UCTStampBasedEditTool::InitializeStampPreviewMaterial()
{
	if (!ROIPreviewMesh) return;
	if (!StampPreviewMID) {
		ROIPreviewMesh->ClearOverrideRenderMaterial();
		StampPreviewTexture = nullptr;
		StampImage = FImage();
		return;
	}

	// Nearly-transparent grey interior with an alpha=0 2-pixel border so the ROI patch
	// renders as a faint rectangle outline-fade against the underlying mesh. The ROI's
	// UV0 layout maps the [0,1]x[0,1] stamp space across the patch, so the border ends
	// up framing the entire visible patch.
	const int Size = 1024;
	const int Border = 2;
	const FColor InteriorColor(128, 128, 128, 128);   // grey, alpha ~20%
	const FColor BorderColor(0, 0, 0, 0);

	StampImage.Init(Size, Size, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	{
		FColor* Data = (FColor*)StampImage.RawData.GetData();
		for (int y = 0; y < Size; ++y) {
			for (int x = 0; x < Size; ++x) {
				const bool bBorder = (x < Border || x >= Size - Border || y < Border || y >= Size - Border);
				Data[y * Size + x] = bBorder ? BorderColor : InteriorColor;
			}
		}
	}

	// CapturedImage is the "original" layer of the radial blend that produces StampImage.
	// Seed it with the same grey-with-alpha-border preview so RecomposeStampImage produces a
	// sensible image even before any capture has run.
	CapturedImage = StampImage;
	GeneratedImage = FImage();

	UTexture2D* NewTexture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
	if (!NewTexture) {
		ROIPreviewMesh->ClearOverrideRenderMaterial();
		StampPreviewTexture = nullptr;
		StampImage = FImage();
		return;
	}
	NewTexture->SRGB = 1;
	NewTexture->Filter = TF_Bilinear;
	NewTexture->AddressX = TA_Clamp;
	NewTexture->AddressY = TA_Clamp;
	NewTexture->NeverStream = true;

	StampPreviewTexture = NewTexture;
	UpdateStampPreviewTextureFromImage();
	ConfigureStampMID(StampPreviewMID);
	ConfigureStampMID(PostCaptureStampMID);
	ROIPreviewMesh->SetOverrideRenderMaterial(StampPreviewMID);
}


void UCTStampBasedEditTool::UpdateStampPreviewTextureFromImage()
{
	if (!StampPreviewTexture) return;
	if (StampImage.SizeX <= 0 || StampImage.SizeY <= 0) return;
	const int W = StampImage.SizeX;
	const int H = StampImage.SizeY;
	if (StampPreviewTexture->GetSizeX() != W || StampPreviewTexture->GetSizeY() != H) return;

	FTexture2DMipMap& Mip = StampPreviewTexture->GetPlatformData()->Mips[0];
	if (FColor* Dst = (FColor*)Mip.BulkData.Lock(LOCK_READ_WRITE)) {
		FMemory::Memcpy(Dst, StampImage.RawData.GetData(), (int64)W * (int64)H * sizeof(FColor));
	}
	Mip.BulkData.Unlock();
	StampPreviewTexture->UpdateResource();
}


void UCTStampBasedEditTool::RecomposeStampImage()
{
	if (CapturedImage.SizeX <= 0 || CapturedImage.SizeY <= 0) return;

	// Any time we produce a new StampImage the user may want to bake, mark it unapplied;
	// the pre-capture early-out above ensures this only flips when a real stamp exists.
	bHaveUnappliedStamp = true;

	const int W = CapturedImage.SizeX;
	const int H = CapturedImage.SizeY;
	if (StampImage.SizeX != W || StampImage.SizeY != H) {
		StampImage.Init(W, H, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	}

	const bool bHaveGenerated = (GeneratedImage.SizeX == W && GeneratedImage.SizeY == H);
	if (!bHaveGenerated) {
		FMemory::Memcpy(StampImage.RawData.GetData(), CapturedImage.RawData.GetData(),
			(int64)W * (int64)H * sizeof(FColor));
		UpdateStampPreviewTextureFromImage();
		return;
	}

	const float Inner = Settings ? Settings->BlendInnerRadius : 0.5f;
	const float Falloff = Settings ? Settings->BlendFalloffWidth : 0.4f;
	GS::RadialBlendImagesBGRA8(CapturedImage, GeneratedImage, StampImage,
		BlendCenter01, Inner, Falloff);

	// Force alpha=0 on the outer 2-pixel ring so the linear-blended decal feathers
	// to fully transparent at the patch edge.
	const int Border = 2;
	FColor* OutPixels = (FColor*)StampImage.RawData.GetData();
	for (int Y = 0; Y < H; ++Y) {
		const bool bBorderRow = (Y < Border || Y >= H - Border);
		FColor* Row = OutPixels + (int64)Y * W;
		if (bBorderRow) {
			for (int X = 0; X < W; ++X) Row[X].A = 0;
		} else {
			for (int X = 0; X < Border; ++X) Row[X].A = 0;
			for (int X = W - Border; X < W; ++X) Row[X].A = 0;
		}
	}

	UpdateStampPreviewTextureFromImage();
}


void UCTStampBasedEditTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	UCTRuntimeBaseTextureEditTool::Render(RenderAPI);

	if (bHaveCenter && Settings && Settings->bShowCenter)
	{
		FToolDataVisualizer Visualizer;
		Visualizer.BeginFrame(RenderAPI);
		// Red center dot is a sizing affordance — only useful while the user is mid
		// click-drag, so hide it on mouse-up to keep the post-placement viewport clean.
		if (bDragging) {
			Visualizer.DrawPoint(Center, FLinearColor::Red, 16.0f, false);
		}
		// Green dot marks the radial-blend center on the patch surface; only show it
		// during an active Ctrl-drag where the user is positioning it.
		if (bBlendCenterDragging) {
			Visualizer.DrawPoint(BlendCenterWorld, FLinearColor::Green, 12.0f, false);
		}

		// While the user is mid-click-drag, show the UV-space axes (the same X/Y that the
		// rotated seed frame produces) projected to 3D at Center. Red = +X, Green = -Y
		// (matches stamp/UV convention where image-Y points down). Length tracks the
		// current radius so the gizmo visually scales with the patch.
		if (bDragging) {
			UE::Geometry::FFrame3d Frame = DragStartBaseFrame;
			if (FMath::Abs(Settings->StampRotation) > 0.0f) {
				FQuaterniond Q(Frame.GetAxis(2), Settings->StampRotation, true);
				Frame.Rotate(Q);
			}
			const FVector3d WorldX = TargetTransform.TransformVector(Frame.X());
			const FVector3d WorldY = TargetTransform.TransformVector(Frame.Y());
			const double LocalRadius = (double)Settings->StampRadius * DragMeshMaxAxis;
			const double AxisLen = FMath::Max(LocalRadius * 0.5, 1.0);
			Visualizer.DrawLine(Center, Center + WorldX * AxisLen,  FLinearColor::Red,   2.0f, false);
			Visualizer.DrawLine(Center, Center - WorldY * AxisLen, FLinearColor::Green, 2.0f, false);
		}
		Visualizer.EndFrame();
	}
}


void UCTStampBasedEditTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}


FInputRayHit UCTStampBasedEditTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	FHitResult HitResult;
	if (PreviewMesh && PreviewMesh->FindRayIntersection(ClickPos.WorldRay, HitResult)) {
		return FInputRayHit(HitResult.Distance);
	}
	return FInputRayHit();
}

void UCTStampBasedEditTool::OnClicked(const FInputDeviceRay& ClickPos)
{
	// Mouse moved less than the click-or-drag threshold (~2.5px) before release. On the Ctrl
	// path it's still meaningful (move blend center to the click). On the placement path the
	// user wants the prior center/radius/rotation preserved through accidental clicks — no-op.
	if (bCtrlDown && bHaveCenter && ActiveROI) {
		UpdateBlendCenterFromRay(ClickPos.WorldRay);
	}
}


FInputRayHit UCTStampBasedEditTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	FHitResult HitResult;
	if (PreviewMesh && PreviewMesh->FindRayIntersection(PressPos.WorldRay, HitResult)) {
		return FInputRayHit(HitResult.Distance);
	}
	return FInputRayHit();
}

void UCTStampBasedEditTool::OnClickPress(const FInputDeviceRay& PressPos)
{
	if (bCtrlDown && bHaveCenter && ActiveROI) {
		UpdateBlendCenterFromRay(PressPos.WorldRay);
		bBlendCenterDragging = true;
		return;
	}

	// Placement: snap Center to the press point, then capture a baseline seed frame so
	// OnClickDrag can rotate the frame's X axis toward the (yet to come) drag vector.
	// Reset radius / rotation to the minimum / zero before rebuilding the ROI so the
	// new placement doesn't briefly flash at the previous (potentially much larger)
	// size while the drag is still under the threshold. SilentUpdateWatched keeps the
	// slider watchers from firing a redundant RecomputeROIMesh next tick.
	if (Settings) {
		Settings->StampRadius = 0.01f;
		Settings->StampRotation = 0.0f;
		Settings->SilentUpdateWatched();
	}
	bDragging = false;
	if (!UpdateCenterFromRay(PressPos.WorldRay)) return;
	if (!PreviewMesh) return;

	PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		if (Mesh.IsTriangle(LastHitTriangleID) == false) return;
		const FVector3d LocalCenter = TargetTransform.InverseTransformPosition(Center);
		const FVector3d LocalNormal = GS::ComputeInterpolatedTriNormal(Mesh, LastHitTriangleID, LocalCenter);
		FFrame3d Frame(LocalCenter, LocalNormal);
		Frame.ConstrainedAlignAxis(1, FVector3d::UnitZ(), Frame.Z());
		DragStartBaseFrame = Frame;
		DragMeshMaxAxis = Mesh.GetBounds().MaxDim();
		DragStartPosition = Center;
		bDragging = true;
	});
}

void UCTStampBasedEditTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
	if (bCtrlDown && bHaveCenter && ActiveROI) {
		UpdateBlendCenterFromRay(DragPos.WorldRay);
		return;
	}
	if (!bDragging) return;
	UpdateRadiusRotationFromDragRay(DragPos.WorldRay);
}

void UCTStampBasedEditTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
	// If a generated edit already exists, auto-recapture under the new ROI so the composite
	// updates against the new underlying texels — letting the user "apply" the same generation
	// at multiple locations without re-running Generate. ApplyCapture(false) preserves
	// GeneratedImage; RecomposeStampImage inside it rebuilds the blend.
	const bool bWasDragging = bDragging;
	bDragging = false;
	bBlendCenterDragging = false;
	if (bWasDragging && GeneratedImage.SizeX > 0 && GeneratedImage.SizeY > 0) {
		ApplyCapture(/*bClearGenerated=*/false);
	}
}

void UCTStampBasedEditTool::OnTerminateDragSequence()
{
	bDragging = false;
	bBlendCenterDragging = false;
}

void UCTStampBasedEditTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::UCTStampBasedEditTool_CtrlModifier) {
		bCtrlDown = bIsOn;
	}
}


bool UCTStampBasedEditTool::UpdateCenterFromRay(const FRay& WorldRay)
{
	if (!PreviewMesh) return false;
	FHitResult HitResult;
	if (PreviewMesh->FindRayIntersection(WorldRay, HitResult)) {
		Center = (FVector3d)HitResult.ImpactPoint;
		LastHitTriangleID = HitResult.FaceIndex;
		bHaveCenter = true;
		// Repositioning the patch resets the blend center to the middle; the user can
		// then ctrl-drag to offset it within the new patch.
		BlendCenter01 = FVector2f(0.5f, 0.5f);
		BlendCenterWorld = Center;
		RecomputeROIMesh();
		// Only re-blend when there's a capture to blend; pre-capture the StampImage is
		// the static grey-with-border preview and re-uploading it every drag frame is waste.
		if (bHaveCapture) RecomposeStampImage();
		return true;
	}
	return false;
}


void UCTStampBasedEditTool::UpdateRadiusRotationFromDragRay(const FRay& WorldRay)
{
	if (!PreviewMesh) return;
	FHitResult Hit;
	if (PreviewMesh->FindRayIntersection(WorldRay, Hit) == false) return;

	const FVector3d LocalDragHit = TargetTransform.InverseTransformPosition((FVector3d)Hit.ImpactPoint);
	const FVector3d LocalCenter = TargetTransform.InverseTransformPosition(DragStartPosition);
	const FVector3d Diff = LocalDragHit - LocalCenter;

	// Project the drag vector onto the seed frame's tangent plane so out-of-plane wobble
	// (the cursor wandering across surface curvature) doesn't shrink the apparent radius
	// or skew the alignment angle.
	const FVector3d Z = DragStartBaseFrame.Z();
	const FVector3d Tangent = Diff - Z.Dot(Diff) * Z;
	const double TanLen = Tangent.Length();
	if (TanLen < UE_DOUBLE_KINDA_SMALL_NUMBER) return;
	const FVector3d TargetX = Tangent / TanLen;

	// Signed angle from the base seed frame's X axis to the projected drag direction,
	// around Z. RecomputeROIMesh applies StampRotation as a Z-rotation on top of the same
	// ConstrainedAlignAxis frame, so this angle makes the rotated +X line up with TargetX.
	const FVector3d BaseX = DragStartBaseFrame.X();
	const FVector3d BaseY = DragStartBaseFrame.Y();
	const double cosA = BaseX.Dot(TargetX);
	const double sinA = BaseY.Dot(TargetX);
	const float AngleDeg = (float)FMath::RadiansToDegrees(FMath::Atan2(sinA, cosA));

	// Scale by sqrt(2) so the drag distance corresponds to the half-diagonal of the
	// inscribed unit square (i.e. dragging to the patch edge along an axis gives the
	// bounding-circle radius rather than the inscribed-circle radius).
	const float RelRadius = (DragMeshMaxAxis > 0.0)
		? (float)(UE_DOUBLE_SQRT_2 * TanLen / DragMeshMaxAxis)
		: 0.0f;

	if (Settings) {
		// Allow the drag to size the stamp anywhere from a small patch up to the mesh's
		// max-axis (RecomputeROIMesh clamps at 1.0 internally). The slider range matches
		// so it can display whatever the drag produced.
		Settings->StampRadius = FMath::Clamp(RelRadius, 0.01f, 0.4f);
		Settings->StampRotation = FMath::Clamp(AngleDeg, -180.0f, 180.0f);
		// We're rebuilding the ROI ourselves below; sync watcher snapshots so the
		// StampRadius/StampRotation watchers don't fire a redundant RecomputeROIMesh
		// next tick.
		Settings->SilentUpdateWatched();
	}
	RecomputeROIMesh();
	if (bHaveCapture) RecomposeStampImage();
}


bool UCTStampBasedEditTool::UpdateBlendCenterFromRay(const FRay& WorldRay)
{
	if (!PreviewMesh || !ActiveROI || !ActiveROI->Submesh) return false;

	FHitResult HitResult;
	if (PreviewMesh->FindRayIntersection(WorldRay, HitResult) == false) return false;

	const FDynamicMesh3& ROIMesh = ActiveROI->ROIMesh;
	if (ROIMesh.HasAttributes() == false) return false;
	const FDynamicMeshUVOverlay* ROIUVs = ROIMesh.Attributes()->PrimaryUV();
	if (ROIUVs == nullptr) return false;

	const FDynamicSubmesh3& Submesh = *ActiveROI->Submesh;
	const int srcTID = HitResult.FaceIndex;
	const int subTID = Submesh.MapTriangleToSubmesh(srcTID);
	if (subTID < 0 || ROIMesh.IsTriangle(subTID) == false) return false;
	if (ROIUVs->IsSetTriangle(subTID) == false) return false;

	bool bSuccess = false;
	FVector2f StampUV(0, 0);
	PreviewMesh->ProcessMesh([&](const FDynamicMesh3& SourceMesh)
	{
		if (SourceMesh.IsTriangle(srcTID) == false) return;

		const FVector3d LocalHit = TargetTransform.InverseTransformPosition((FVector3d)HitResult.ImpactPoint);

		FVector3d A, B, C;
		SourceMesh.GetTriVertices(srcTID, A, B, C);
		const FVector3d Bary = VectorUtil::BarycentricCoords(LocalHit, A, B, C);

		const FIndex3i UVTri = ROIUVs->GetTriangle(subTID);
		const FVector2f UVa = ROIUVs->GetElement(UVTri.A);
		const FVector2f UVb = ROIUVs->GetElement(UVTri.B);
		const FVector2f UVc = ROIUVs->GetElement(UVTri.C);
		StampUV = (float)Bary.X * UVa + (float)Bary.Y * UVb + (float)Bary.Z * UVc;
		bSuccess = true;
	});
	if (!bSuccess) return false;

	// Boundary triangles of the ROI extend past the inscribed [0,1]^2 square; clamp so the
	// blend center stays inside the stamp image even when the user drags onto the fringe.
	BlendCenter01 = FVector2f(
		FMath::Clamp(StampUV.X, 0.0f, 1.0f),
		FMath::Clamp(StampUV.Y, 0.0f, 1.0f));
	BlendCenterWorld = (FVector3d)HitResult.ImpactPoint;

	// Same rationale as UpdateCenterFromRay: pre-capture the blend has no visible effect.
	if (bHaveCapture) RecomposeStampImage();
	return true;
}


void UCTStampBasedEditTool::OnActiveTargetTextureInitialized()
{
	const int FilterMaterialID = (GetNumSourceGSMaterials() > 1) ? GetActiveSourceMaterialIndex() : -1;
	const UE::Geometry::FVector2i ImageDimensions(PaintTextureWidth, PaintTextureHeight);
	int RetCode = TextureEditCache.Initialize(
		PreviewMesh->GetMesh(), ImageDimensions, TextureColorBuffer4b, bIsSRGB, FilterMaterialID);
	if (RetCode < 0) {
		GetToolManager()->DisplayMessage(LOCTEXT("MissingUVs",
			"Could not build SurfaceCache for input mesh, so it is not paintable. Possibly no valid UVs?"),
			EToolMessageLevel::UserWarning);
	}
}


void UCTStampBasedEditTool::OnPreActiveSourceMaterialChanging()
{
	// The outgoing texture/cache is about to be torn down; drop ROI/cache state
	// that references it so the rebuild on the new slot starts clean.
	ActiveROI.Reset();
	TextureEditCache.Reset();
	bHaveCenter = false;
	bHaveCapture = false;
	bHaveUnappliedStamp = false;
	LastHitTriangleID = -1;
	BlendCenter01 = FVector2f(0.5f, 0.5f);
	BlendCenterWorld = FVector3d::Zero();
	if (ROIPreviewMesh) ROIPreviewMesh->ClearPreview();
}


void UCTStampBasedEditTool::RecomputeROIMesh()
{
	if (!PreviewMesh || !ROIPreviewMesh) return;
	if (LastHitTriangleID < 0) return;

	ActiveROI.Reset();

	bool bHaveROI = false;
	TSharedPtr<GS::FMeshDecalROI> NewROI = MakeShared<GS::FMeshDecalROI>();

	PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh)
	{
		if (Mesh.IsTriangle(LastHitTriangleID) == false) return;

		// Stamp radius is a fraction of the mesh's largest bbox axis (target-local). ROI/UV
		// math below runs in target-local space, matching how Center is mapped via TargetTransform.
		const double RelRadius = Settings ? FMath::Clamp((double)Settings->StampRadius, 0.0, 1.0) : 0.2;
		const double MaxAxis = Mesh.GetBounds().MaxDim();
		const double Radius = RelRadius * MaxAxis;
		if (Radius <= 0) return;

		FVector3d LocalCenter = TargetTransform.InverseTransformPosition(Center);
		// Barycentric-interpolate the hit triangle's per-vertex normals so the seed frame
		// (and therefore the stamp UV layout) varies smoothly as the cursor crosses
		// triangle boundaries, instead of snapping to each triangle's flat normal.
		FVector3d LocalNormal = GS::ComputeInterpolatedTriNormal(Mesh, LastHitTriangleID, LocalCenter);
		FFrame3d SeedFrame(LocalCenter, LocalNormal);

		// Stabilize the frame's tangent axes — FFrame3d(point, normal) leaves X/Y arbitrary,
		// which makes UV orientation jitter as the cursor moves across the surface.
		//SeedFrame.ConstrainedAlignPerpAxes(1, 0, 2, FVector3d::UnitZ(), FVector3d::UnitX(), 0.99);
		SeedFrame.ConstrainedAlignAxis(1, FVector3d::UnitZ(), SeedFrame.Z());

		if (Settings && FMath::Abs(Settings->StampRotation) > 0.0f) {
			// Rotate around the frame's current Z (surface normal); spins the U/V tangent
			// axes so the inscribed square lands rotated on the mesh surface.
			FQuaterniond Q(SeedFrame.GetAxis(2), Settings->StampRotation, /*bAngleIsDegrees=*/true);
			SeedFrame.Rotate(Q);
		}

		if (!NewROI->Compute(Mesh, LastHitTriangleID, SeedFrame, Radius)) return;

		// Offset each submesh vertex outward along the source mesh's per-vertex normal so the
		// patch sits on top of the base mesh and avoids Z-fighting. Apply to a copy so
		// ActiveROI->ROIMesh keeps source-aligned positions for the apply-edit code.
		FDynamicMesh3 OffsetMesh = NewROI->ROIMesh;
		const double NormalOffset = Mesh.GetBounds().DiagonalLength() * 0.001;
		for (int subvid : OffsetMesh.VertexIndicesItr()) {
			int srcvid = NewROI->Submesh->MapVertexToBaseMesh(subvid);
			FVector3d N = FMeshNormals::ComputeVertexNormal(Mesh, srcvid);
			OffsetMesh.SetVertex(subvid, OffsetMesh.GetVertex(subvid) + NormalOffset * N);
		}
		ROIPreviewMesh->UpdatePreview(MoveTemp(OffsetMesh));

		bHaveROI = true;
	});

	if (bHaveROI) {
		ActiveROI = NewROI;
	} else {
		ROIPreviewMesh->ClearPreview();
	}
}


void UCTStampBasedEditTool::ApplyStamp()
{
	if (!IsActivePaintTextureValid() || !PreviewMesh) return;
	if (!ActiveROI || !ActiveROI->Submesh) return;
	if (!TextureEditCache.SurfaceCache || !TextureEditCache.ColorCache || !TextureEditCache.UpdateTracker) return;
	if (StampImage.SizeX <= 0 || StampImage.SizeY <= 0) return;

	const FDynamicMesh3& ROIMesh = ActiveROI->ROIMesh;
	if (ROIMesh.HasAttributes() == false) return;
	const FDynamicMeshUVOverlay* ROIUVs = ROIMesh.Attributes()->PrimaryUV();
	if (ROIUVs == nullptr) return;

	const int StampW = StampImage.SizeX;
	const int StampH = StampImage.SizeY;

	const FDynamicSubmesh3& Submesh = *ActiveROI->Submesh;

	// Search radius covers the disc-of-radius-R fully, with slack for surface curvature
	// pushing texel SurfacePos out of the tangent plane.
	const double SearchRadius = ActiveROI->Radius * 2.0;
	const FVector3d LocalCenter = TargetTransform.InverseTransformPosition(Center);

	// Sample the stamp directly from StampImage's CPU pixels via GS::SampleTextureBufferAtUV
	// (bilinear) and decode sRGB→linear (StampImage is BGRA8/sRGB).
	const FColor* StampPixels = (const FColor*)StampImage.RawData.GetData();

	bool bImageModified = false;
	TArray<int32> TmpQueryBuffer;
	TArray<const FSparsePointOctreeCell*> OctreeQueryCache;

	TUniquePtr<FTextureEditChange> NewChange = MakeUnique<FTextureEditChange>();

	PreviewMesh->ProcessMesh([&](const FDynamicMesh3& SourceMesh)
	{
		TextureEditCache.SurfaceCache->ProcessTexelsInRadius(
			(GS::Vector3d)LocalCenter, SearchRadius,
			[&](int PointID, const GS::TexelPoint3d& Texel)
			{
				const int srcTID = Texel.TriangleID;
				if (SourceMesh.IsTriangle(srcTID) == false) return;
				const int subTID = Submesh.MapTriangleToSubmesh(srcTID);
				if (subTID < 0 || ROIMesh.IsTriangle(subTID) == false) return;
				if (ROIUVs->IsSetTriangle(subTID) == false) return;

				// Source tri vertices match submesh tri positions (modulo the normal offset
				// applied only to the preview copy), so barycentric in source space transfers
				// directly to the submesh UV0 layout.
				FVector3d A, B, C;
				SourceMesh.GetTriVertices(srcTID, A, B, C);
				const FVector3d Bary = VectorUtil::BarycentricCoords((FVector3d)Texel.SurfacePos, A, B, C);

				const FIndex3i UVTri = ROIUVs->GetTriangle(subTID);
				const FVector2f UVa = ROIUVs->GetElement(UVTri.A);
				const FVector2f UVb = ROIUVs->GetElement(UVTri.B);
				const FVector2f UVc = ROIUVs->GetElement(UVTri.C);
				const FVector2f StampUV = (float)Bary.X * UVa + (float)Bary.Y * UVb + (float)Bary.Z * UVc;

				FColor StampByte;
				if (!GS::SampleTextureBufferAtUV(StampPixels, StampW, StampH,
					FVector2d(StampUV.X, StampUV.Y), StampByte)) return;
				const FLinearColor StampLinear = FLinearColor::FromSRGBColor(StampByte);

				// Standard "over" composite. Skip fully-transparent stamp pixels so the
				// alpha=0 border (and any other alpha=0 region) leaves the destination
				// untouched. RGB only — preserve the destination alpha.
				const float a = StampLinear.A;
				if (a <= 0.0f) return;
				const float ia = 1.0f - a;

				const GS::Vector4f OldColor = TextureEditCache.ColorCache->GetColor(PointID);
				GS::Vector4f NewColor;
				NewColor.X = OldColor.X * ia + StampLinear.R * a;
				NewColor.Y = OldColor.Y * ia + StampLinear.G * a;
				NewColor.Z = OldColor.Z * ia + StampLinear.B * a;
				NewColor.W = OldColor.W;
				TextureEditCache.ColorCache->SetColor(PointID, NewColor);

				const FLinearColor OldLinear(OldColor.X, OldColor.Y, OldColor.Z, OldColor.W);
				const FLinearColor NewLinear(NewColor.X, NewColor.Y, NewColor.Z, NewColor.W);
				const FColor NewByte = ConvertToFColor(NewLinear);
				const int ImageIndex = Texel.PixelPos.Y * PaintTextureWidth + Texel.PixelPos.X;
				if (TextureColorBuffer4b[ImageIndex] != NewByte) {
					TextureColorBuffer4b[ImageIndex] = NewByte;
					bImageModified = true;
				}
				TextureEditCache.UpdateTracker->MarkCell(Texel.PixelPos, 0xFF);
				NewChange->Delta.RecordEdit(PointID, OldLinear, NewLinear);
			},
			TmpQueryBuffer, OctreeQueryCache);
	});

	if (bImageModified) {
		TextureEditCache.UpdateTracker->EnumerateMaskedRegions(
			[&](const GS::AxisBox2i& Region) {
				PushRegionImageUpdate(Region.Min.X, Region.Min.Y, Region.CountX(), Region.CountY());
			});
		TextureEditCache.UpdateTracker->MarkAll(0);
	}

	if (NewChange->Delta.IsEmpty() == false) {
		GetToolManager()->EmitObjectChange(this, MoveTemp(NewChange),
			LOCTEXT("ApplyStamp", "Apply Stamp"));
	}

	// Current stamp has been baked; Shutdown(Accept) no longer needs to auto-apply.
	bHaveUnappliedStamp = false;
}


void UCTStampBasedEditTool::ApplyCapture(bool bClearGenerated)
{
	if (!IsActivePaintTextureValid() || !PreviewMesh) return;
	if (!ActiveROI || !ActiveROI->Submesh) return;
	if (!TextureEditCache.SurfaceCache || !TextureEditCache.ColorCache) return;
	if (StampImage.SizeX <= 0 || StampImage.SizeY <= 0) return;

	const FDynamicMesh3& ROIMesh = ActiveROI->ROIMesh;
	if (ROIMesh.HasAttributes() == false) return;
	const FDynamicMeshUVOverlay* ROIUVs = ROIMesh.Attributes()->PrimaryUV();
	if (ROIUVs == nullptr) return;

	const int StampW = StampImage.SizeX;
	const int StampH = StampImage.SizeY;

	const FDynamicSubmesh3& Submesh = *ActiveROI->Submesh;

	const double SearchRadius = ActiveROI->Radius * 2.0;
	const FVector3d LocalCenter = TargetTransform.InverseTransformPosition(Center);

	// Pass 1: collect (linear color, stamp-pixel coord) samples for every ROI texel whose
	// stamp UV lies in [0,1]x[0,1]. UV→pixel matches GS::SampleTextureBufferAtUV's
	// convention: pixel.X = floor(UV.X * W), pixel.Y = floor(UV.Y * H).
	struct FCaptureSample { FLinearColor Color; int X; int Y; };
	TArray<FCaptureSample> Samples;

	TArray<int32> TmpQueryBuffer;
	TArray<const FSparsePointOctreeCell*> OctreeQueryCache;

	PreviewMesh->ProcessMesh([&](const FDynamicMesh3& SourceMesh)
	{
		TextureEditCache.SurfaceCache->ProcessTexelsInRadius(
			(GS::Vector3d)LocalCenter, SearchRadius,
			[&](int PointID, const GS::TexelPoint3d& Texel)
			{
				const int srcTID = Texel.TriangleID;
				if (SourceMesh.IsTriangle(srcTID) == false) return;
				const int subTID = Submesh.MapTriangleToSubmesh(srcTID);
				if (subTID < 0 || ROIMesh.IsTriangle(subTID) == false) return;
				if (ROIUVs->IsSetTriangle(subTID) == false) return;

				FVector3d A, B, C;
				SourceMesh.GetTriVertices(srcTID, A, B, C);
				const FVector3d Bary = VectorUtil::BarycentricCoords((FVector3d)Texel.SurfacePos, A, B, C);

				const FIndex3i UVTri = ROIUVs->GetTriangle(subTID);
				const FVector2f UVa = ROIUVs->GetElement(UVTri.A);
				const FVector2f UVb = ROIUVs->GetElement(UVTri.B);
				const FVector2f UVc = ROIUVs->GetElement(UVTri.C);
				const FVector2f StampUV = (float)Bary.X * UVa + (float)Bary.Y * UVb + (float)Bary.Z * UVc;

				if (StampUV.X < 0.0f || StampUV.X > 1.0f || StampUV.Y < 0.0f || StampUV.Y > 1.0f) return;

				const int StampX = FMath::Clamp((int)(StampUV.X * StampW), 0, StampW - 1);
				const int StampY = FMath::Clamp((int)(StampUV.Y * StampH), 0, StampH - 1);

				const GS::Vector4f Col = TextureEditCache.ColorCache->GetColor(PointID);
				Samples.Add({ FLinearColor(Col.X, Col.Y, Col.Z, Col.W), StampX, StampY });
			},
			TmpQueryBuffer, OctreeQueryCache);
	});

	if (Samples.Num() == 0) return;

	// Pass 2: for every stamp pixel, find the K nearest captured samples within a small
	// pixel radius and blend their linear colors with inverse-distance-squared
	// weighting. Rows are independent — run them in parallel. The 2-pixel border is
	// also sampled so the underlying texture color (rather than black) bleeds through
	// the alpha=0 edge during linear blending downstream; alpha is forced to 0 there.
	// StampImage is BGRA8/sRGB, so encode via ToFColor(true) regardless of the active
	// paint texture's sRGB flag.
	const int Border = 2;
	const int NumSamples = Samples.Num();
	const FCaptureSample* SamplesPtr = Samples.GetData();

	// Bound the per-pixel NN search to a small disc; samples are dense across the ROI's
	// stamp UV coverage (one sample per painted texel), so a few-pixel radius reliably
	// finds K neighbours and turns the previous O(NumSamples) inner loop into O(1).
	const float NNSearchRadius = 8.0f;
	GS::PointSetTree2f SampleTree;
	SampleTree.Build(NumSamples, [SamplesPtr](int Idx, GS::Vector2f& OutPoint) -> bool {
		OutPoint = GS::Vector2f((float)SamplesPtr[Idx].X, (float)SamplesPtr[Idx].Y);
		return true;
	}, NumSamples);

	// Write captured pixels into CapturedImage (the "original" layer of the blend). Whether
	// to drop GeneratedImage depends on context: explicit user Capture starts the blend with
	// no edit on top, but auto-capture-on-reposition keeps the generated layer so the user
	// can stamp the same edit at multiple locations.
	if (CapturedImage.SizeX != StampW || CapturedImage.SizeY != StampH) {
		CapturedImage.Init(StampW, StampH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	}
	if (bClearGenerated) {
		GeneratedImage = FImage();
	}
	FColor* Data = (FColor*)CapturedImage.RawData.GetData();
	// With a bounded search radius, pixels outside the ROI's sample coverage are no longer
	// guaranteed to be filled — zero them up front so stale data from a prior capture
	// (when the buffer is reused at the same size) doesn't bleed through.
	FMemory::Memzero(Data, (int64)StampW * (int64)StampH * sizeof(FColor));

	ParallelFor(StampH, [&](int Y)
	{
		const bool bBorderRow = (Y < Border || Y >= StampH - Border);

		constexpr int K = 3;
		GS::DistanceResult2f Results[K];
		GS::DistanceQueryOptions<float> QueryOptions;
		QueryOptions.MaxDistance = NNSearchRadius;

		for (int X = 0; X < StampW; ++X)
		{
			const bool bBorder = bBorderRow || (X < Border || X >= StampW - Border);

			const GS::Vector2f QueryPt((float)X, (float)Y);
			const int N = SampleTree.NearestKPointQuery(QueryPt, K, Results, QueryOptions);

			// Inverse-distance-squared blend, snapping when a sample sits on the pixel.
			FLinearColor Acc(0, 0, 0, 0);
			double WSum = 0.0;
			bool bSnapped = false;
			for (int k = 0; k < N; ++k) {
				const int Idx = Results[k].ElementID;
				const double D2 = (double)Results[k].DistanceSqr;
				if (D2 <= 0.0) {
					Acc = SamplesPtr[Idx].Color;
					WSum = 1.0;
					bSnapped = true;
					break;
				}
				const double W = 1.0 / D2;
				const FLinearColor& C = SamplesPtr[Idx].Color;
				Acc.R += (float)(C.R * W);
				Acc.G += (float)(C.G * W);
				Acc.B += (float)(C.B * W);
				Acc.A += (float)(C.A * W);
				WSum += W;
			}
			if (WSum <= 0.0) continue;
			if (!bSnapped) {
				const float Inv = (float)(1.0 / WSum);
				Acc.R *= Inv; Acc.G *= Inv; Acc.B *= Inv; Acc.A *= Inv;
			}

			FColor Out = Acc.ToFColor(true);
			if (bBorder) Out.A = 0;
			Data[Y * StampW + X] = Out;
		}
	});

	RecomposeStampImage();

	if (ROIPreviewMesh && PostCaptureStampMID) {
		ROIPreviewMesh->SetOverrideRenderMaterial(PostCaptureStampMID);
	}

	bHaveCapture = true;
}


void UCTStampBasedEditTool::Reset()
{
	// Two-stage Reset:
	//  - First press (post-capture): revert to the no-capture preview state but keep the
	//    placement — the ROI/preview mesh stays so the user can re-capture in place.
	//  - Second press (already no-capture): clear the placement entirely, mirroring the
	//    "tool just entered" state so a fresh click-drag starts from scratch.
	if (!bHaveCapture) {
		ActiveROI.Reset();
		bHaveCenter = false;
		LastHitTriangleID = -1;
		bDragging = false;
		bBlendCenterDragging = false;
		BlendCenter01 = FVector2f(0.5f, 0.5f);
		BlendCenterWorld = FVector3d::Zero();
		if (ROIPreviewMesh) ROIPreviewMesh->ClearPreview();
		return;
	}

	// InitializeStampPreviewMaterial reseeds StampImage / CapturedImage with the grey-with-
	// alpha-border preview, clears GeneratedImage, and re-binds the ROI override material to
	// the pre-capture StampPreviewMID — exactly the "before any capture" state we want here.
	InitializeStampPreviewMaterial();
	bHaveCapture = false;
	bHaveUnappliedStamp = false;
	BlendCenter01 = FVector2f(0.5f, 0.5f);
	BlendCenterWorld = bHaveCenter ? Center : FVector3d::Zero();
}


void UCTStampBasedEditTool::ApplyEdit()
{
	if (bEditInFlight) return;
	if (StampImage.SizeX <= 0 || StampImage.SizeY <= 0) return;
	if (!Settings || Settings->PromptText.IsEmpty()) {
		GetToolManager()->DisplayMessage(
			LOCTEXT("EmptyPrompt", "Enter a prompt before clicking Generate."),
			EToolMessageLevel::UserWarning);
		return;
	}

	UFalAISubsystem* Fal = UFalAISubsystem::Get();
	if (!Fal) {
		UE_LOG(LogTemp, Error, TEXT("UCTStampBasedEditTool: FalAI subsystem unavailable"));
		return;
	}
	if (!Fal->HasAPIKey()) {
		GetToolManager()->DisplayMessage(
			LOCTEXT("FalNoKey", "Fal.ai API key not configured. Set it in app settings before generating."),
			EToolMessageLevel::UserWarning);
		return;
	}

	// Feed the captured layer (BGRA8/sRGB) into the edit request so repeated Compute calls don't compound
	// previous edits via the radial blend. Fall back to StampImage for the pre-capture case.
	const bool bUseCaptured = (CapturedImage.SizeX > 0 && CapturedImage.SizeY > 0);
	FImage InputImage = bUseCaptured ? CapturedImage : StampImage;

	// Defaults to NanoBananaProEdit, the catalog's edit-capable model; output dimensions
	// follow the reference image.
	FFalAIImgEditOptions Options;

	bEditInFlight = true;
	TWeakObjectPtr<UCTStampBasedEditTool> SelfWeak(this);
	Fal->RequestImgEdit(Settings->PromptText, InputImage, Options,
		[SelfWeak](bool bSuccess, const FImage& Result)
		{
			UCTStampBasedEditTool* Self = SelfWeak.Get();
			if (!Self) return;
			Self->bEditInFlight = false;

			if (!bSuccess) {
				UE_LOG(LogTemp, Error, TEXT("UCTStampBasedEditTool: Fal.ai image edit failed"));
				return;
			}

			const int DstW = Self->StampImage.SizeX;
			const int DstH = Self->StampImage.SizeY;
			if (DstW <= 0 || DstH <= 0) return;
			if (Result.GetWidth() <= 0 || Result.GetHeight() <= 0) return;

			// The endpoint returns at its own output size; resize down to StampImage's pixel
			// grid in BGRA8/sRGB so we can blit it directly.
			FImage Resized;
			FImageCore::ResizeImageAllocDest(Result, Resized,
				DstW, DstH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);

			Self->GeneratedImage = MoveTemp(Resized);

			Self->RecomposeStampImage();
		});
}


void UCTStampBasedEditTool::ApplyTextureEditDelta(const FTextureEditDelta& Delta, bool bRevert)
{
	if (!IsActivePaintTextureValid()) return;
	Delta.Apply(TextureEditCache, TextureColorBuffer4b, PaintTextureWidth, bIsSRGB, bRevert);
	PushFullImageUpdate();
}


#undef LOCTEXT_NAMESPACE
