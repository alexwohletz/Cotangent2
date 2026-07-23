#include "Tools/CTLiveStampTool.h"

#include "InteractiveToolManager.h"
#include "ToolDataVisualizer.h"

#include "PreviewMesh.h"
#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"

#include "Tools/GSToolUtils.h"
#include "Tools/CTToolUtils.h"
#include "Tools/BrushToolUtils.h"
#include "GSToolsSystem.h"
#include "Util/StampManager.h"
#include "Util/MeshDecalROI.h"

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
#include "Utility/GSUETextureUtil.h"   // GS::SampleTextureBufferAtUV


using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UCTLiveStampTool"


UCTLiveStampToolBuilder::UCTLiveStampToolBuilder()
{
	SourceMaterialPath = FSoftObjectPath(TEXT("/Game/CotanContent/M_PixelPaint_BaseColor.M_PixelPaint_BaseColor"));
	StampPreviewMaterialPath = FSoftObjectPath(TEXT("/Game/CotanContent/M_Stamp_BaseColor.M_Stamp_BaseColor"));
	InitialTextureSize = 2048;
}

bool UCTLiveStampToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return GS::GetSingleTargetMeshSO() != nullptr;
}

UInteractiveTool* UCTLiveStampToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTLiveStampTool* NewTool = NewObject<UCTLiveStampTool>(SceneState.ToolManager);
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

	NewTool->InitialTextureWidth = InitialTextureSize;
	NewTool->InitialTextureHeight = InitialTextureSize;

	return NewTool;
}


UCTLiveStampTool::UCTLiveStampTool()
{
	SetToolDisplayName(LOCTEXT("ToolName", "Live Stamp"));
}


void UCTLiveStampTool::Setup()
{
	UCTRuntimeBaseTextureEditTool::Setup();

	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	Settings = NewObject<UCTLiveStampToolSettings>(this);
	Settings->RestoreProperties(this);
	AddToolPropertySource(Settings);

	Settings->WatchProperty(Settings->StampRadius, [this](float) {
		if (bHaveCenter) RecomputeROIMesh();
	});
	Settings->WatchProperty(Settings->StampRotation, [this](float) {
		if (bHaveCenter) RecomputeROIMesh();
	});

	StampManager = MakeShared<FStampManager>();
	StampManager->SetFilterMode(EImageStampFilter::FullRGBAOnly);
	StampManager->AddDefaultStampsFolder();
	StampManager->ScanFolders();
	if (Settings->ActiveStampIndex >= StampManager->GetNumStamps())
		Settings->ActiveStampIndex = -1;

	if (TargetMesh) {
		ROIPreviewMesh = NewObject<UPreviewMesh>(this);
		ROIPreviewMesh->CreateInWorld(TargetWorld, TargetMesh->GetTransform());
		GS::ConfigurePreviewMeshForToolSystem(ROIPreviewMesh, false);
	}

	if (StampPreviewSourceMaterial) {
		StampPreviewMID = UMaterialInstanceDynamic::Create(StampPreviewSourceMaterial, this);
	}
	UpdateStampPreviewMaterial();
}


void UCTLiveStampTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings) {
		Settings->SaveProperties(this);
	}

	// Drop ActiveROI / TextureEditCache before the base class destroys its PreviewMesh —
	// both hold const FDynamicMesh3* into PreviewMesh's internal mesh.
	ActiveROI.Reset();
	TextureEditCache.Reset();

	StampManager.Reset();

	if (ROIPreviewMesh) {
		ROIPreviewMesh->ClearOverrideRenderMaterial();
		ROIPreviewMesh->Disconnect();
		ROIPreviewMesh = nullptr;
	}
	StampPreviewMID = nullptr;
	StampPreviewTexture = nullptr;
	StampPreviewSourceMaterial = nullptr;

	UCTRuntimeBaseTextureEditTool::Shutdown(ShutdownType);
}


TSharedPtr<FImageStamp> UCTLiveStampTool::GetActiveStamp() const
{
	if (!StampManager || Settings == nullptr)
		return nullptr;
	return StampManager->GetStamp(Settings->ActiveStampIndex);
}


void UCTLiveStampTool::SetActiveStampByIndex(int Index)
{
	if (!Settings || !StampManager) return;
	if (Index < -1 || Index >= StampManager->GetNumStamps())
		Index = -1;
	Settings->ActiveStampIndex = Index;
	NotifyOfPropertyChangeByTool(Settings);
	UpdateStampPreviewMaterial();
}


void UCTLiveStampTool::UpdateStampPreviewMaterial()
{
	if (!ROIPreviewMesh) return;

	TSharedPtr<FImageStamp> ActiveStamp = GetActiveStamp();
	if (!ActiveStamp.IsValid() || !StampPreviewMID) {
		ROIPreviewMesh->ClearOverrideRenderMaterial();
		StampPreviewTexture = nullptr;
		return;
	}

	const int Width = ActiveStamp->GetWidth();
	const int Height = ActiveStamp->GetHeight();
	const TArray<FColor>& ColorBuffer = ActiveStamp->GetColorBuffer();
	if (Width <= 0 || Height <= 0 || ColorBuffer.Num() != Width * Height) {
		ROIPreviewMesh->ClearOverrideRenderMaterial();
		StampPreviewTexture = nullptr;
		return;
	}

	UTexture2D* NewTexture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!NewTexture) {
		ROIPreviewMesh->ClearOverrideRenderMaterial();
		StampPreviewTexture = nullptr;
		return;
	}
	NewTexture->SRGB = ActiveStamp->IsSRGB() ? 1 : 0;
	NewTexture->Filter = TF_Bilinear;
	NewTexture->AddressX = TA_Clamp;
	NewTexture->AddressY = TA_Clamp;
	NewTexture->NeverStream = true;

	{
		FTexture2DMipMap& Mip = NewTexture->GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, ColorBuffer.GetData(), (int64)Width * (int64)Height * sizeof(FColor));
		Mip.BulkData.Unlock();
	}
	NewTexture->UpdateResource();

	StampPreviewTexture = NewTexture;
	StampPreviewMID->SetTextureParameterValue(SourceTextureParamName, StampPreviewTexture);
	ROIPreviewMesh->SetOverrideRenderMaterial(StampPreviewMID);
}


void UCTLiveStampTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	UCTRuntimeBaseTextureEditTool::Render(RenderAPI);

	if (bHaveCenter && Settings && Settings->bShowCenter)
	{
		FToolDataVisualizer Visualizer;
		Visualizer.BeginFrame(RenderAPI);
		Visualizer.DrawPoint(Center, FLinearColor::Red, 16.0f, false);
		Visualizer.EndFrame();
	}
}


void UCTLiveStampTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}


FInputRayHit UCTLiveStampTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	FHitResult HitResult;
	if (PreviewMesh && PreviewMesh->FindRayIntersection(ClickPos.WorldRay, HitResult)) {
		return FInputRayHit(HitResult.Distance);
	}
	return FInputRayHit();
}

void UCTLiveStampTool::OnClicked(const FInputDeviceRay& ClickPos)
{
	UpdateCenterFromRay(ClickPos.WorldRay);
}


FInputRayHit UCTLiveStampTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	FHitResult HitResult;
	if (PreviewMesh && PreviewMesh->FindRayIntersection(PressPos.WorldRay, HitResult)) {
		return FInputRayHit(HitResult.Distance);
	}
	return FInputRayHit();
}

void UCTLiveStampTool::OnClickPress(const FInputDeviceRay& PressPos)
{
	UpdateCenterFromRay(PressPos.WorldRay);
}

void UCTLiveStampTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
	UpdateCenterFromRay(DragPos.WorldRay);
}

void UCTLiveStampTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
}

void UCTLiveStampTool::OnTerminateDragSequence()
{
}


bool UCTLiveStampTool::UpdateCenterFromRay(const FRay& WorldRay)
{
	if (!PreviewMesh) return false;
	FHitResult HitResult;
	if (PreviewMesh->FindRayIntersection(WorldRay, HitResult)) {
		Center = (FVector3d)HitResult.ImpactPoint;
		LastHitTriangleID = HitResult.FaceIndex;
		bHaveCenter = true;
		RecomputeROIMesh();
		return true;
	}
	return false;
}


void UCTLiveStampTool::OnActiveTargetTextureInitialized()
{
	const int FilterMaterialID = (GetNumSourceGSMaterials() > 1) ? GetActiveSourceMaterialIndex() : -1;
	const UE::Geometry::FVector2i ImageDimensions(PaintTextureWidth, PaintTextureHeight);
	int RetCode = TextureEditCache.Initialize(
		PreviewMesh->GetMesh(), ImageDimensions, TextureColorBuffer4b, bIsSRGB, FilterMaterialID);
	if (RetCode < 0) {
		GetToolManager()->DisplayMessage(LOCTEXT("MissingUVs2",
			"Could not build SurfaceCache for input mesh, so it is not paintable. Possibly no valid UVs?"),
			EToolMessageLevel::UserWarning);
	}
}


void UCTLiveStampTool::OnPreActiveSourceMaterialChanging()
{
	// The outgoing texture/cache is about to be torn down; drop ROI/cache state
	// that references it so the rebuild on the new slot starts clean.
	ActiveROI.Reset();
	TextureEditCache.Reset();
	bHaveCenter = false;
	LastHitTriangleID = -1;
	if (ROIPreviewMesh) ROIPreviewMesh->ClearPreview();
}


void UCTLiveStampTool::RecomputeROIMesh()
{
	if (!PreviewMesh || !ROIPreviewMesh) return;
	if (LastHitTriangleID < 0) return;

	// Reset persistent state — rebuilt below if the hit produces a non-empty ROI.
	ActiveROI.Reset();

	bool bHaveROI = false;
	TSharedPtr<GS::FMeshDecalROI> NewROI = MakeShared<GS::FMeshDecalROI>();

	PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh)
	{
		if (Mesh.IsTriangle(LastHitTriangleID) == false) return;

		// Convert the world-units stamp radius to target-local units. ROI/UV math below
		// runs in target-local space, matching how Center is mapped via TargetTransform.
		const double WorldRadius = Settings ? FMath::Max(1.0f, Settings->StampRadius) : 50.0;
		const FVector3d Scale = TargetTransform.GetScale();
		double ScaleFactor = (FMath::Abs(Scale.X) + FMath::Abs(Scale.Y) + FMath::Abs(Scale.Z)) / 3.0;
		if (ScaleFactor < FMathd::ZeroTolerance) ScaleFactor = 1.0;
		const double Radius = WorldRadius / ScaleFactor;
		if (Radius <= 0) return;

		FVector3d LocalCenter = TargetTransform.InverseTransformPosition(Center);
		// Barycentric-interpolate the hit triangle's per-vertex normals so the seed frame
		// (and therefore the stamp UV layout) varies smoothly as the cursor crosses
		// triangle boundaries, instead of snapping to each triangle's flat normal.
		FVector3d LocalNormal = GS::ComputeInterpolatedTriNormal(Mesh, LastHitTriangleID, LocalCenter);
		FFrame3d SeedFrame(LocalCenter, LocalNormal);

		// Stabilize the frame's tangent axes — FFrame3d(point, normal) leaves the X/Y axes
		// arbitrary (chosen from the normal alone), which makes the UV orientation jitter
		// as the cursor moves across the surface. Pin X to world-X via a rotation around
		// the surface normal; if the normal is too close to ±X we'd be projecting a
		// near-zero direction, so fall back to pinning Y to world-Y instead.
		//const FVector3d SeedZ = SeedFrame.GetAxis(2);
		//if (FMath::Abs(SeedZ.Y) < 0.995) {
		//	SeedFrame.ConstrainedAlignAxis(1, FVector3d::UnitZ(), SeedZ);
		//} else {
		//	SeedFrame.ConstrainedAlignAxis(0, FVector3d::UnitZ(), SeedZ);
		//}
		SeedFrame.ConstrainedAlignPerpAxes(0, 1, 2); // , FVector3d::UnitZ(), FVector3d::UnitX(), 0.95);

		if (Settings && FMath::Abs(Settings->StampRotation) > 0.0f) {
			// Rotate around the frame's current Z (surface normal); this spins the U/V
			// tangent axes so the inscribed square lands rotated on the mesh surface.
			FQuaterniond Q(SeedFrame.GetAxis(2), Settings->StampRotation, /*bAngleIsDegrees=*/true);
			SeedFrame.Rotate(Q);
		}

		if (!NewROI->Compute(Mesh, LastHitTriangleID, SeedFrame, Radius)) return;

		// Offset each submesh vertex outward along the source mesh's per-vertex normal so the
		// patch sits on top of the base mesh and avoids Z-fighting. Scale by the base mesh's
		// bounds so the offset is independent of stamp radius (a tiny stamp on a huge mesh
		// still needs the same absolute offset to avoid Z-fighting). Use the unmodified source
		// mesh for the normal so the offset doesn't depend on iteration order. Apply to a copy
		// so ActiveROI->ROIMesh keeps the source-aligned positions for stamp-application code.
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


void UCTLiveStampTool::ApplyActiveStamp()
{
	if (!IsActivePaintTextureValid() || !PreviewMesh) return;
	if (!ActiveROI || !ActiveROI->Submesh) return;
	if (!TextureEditCache.SurfaceCache || !TextureEditCache.ColorCache || !TextureEditCache.UpdateTracker) return;
	TSharedPtr<FImageStamp> Stamp = GetActiveStamp();
	if (!Stamp.IsValid()) return;

	const FDynamicMesh3& ROIMesh = ActiveROI->ROIMesh;
	if (ROIMesh.HasAttributes() == false) return;
	const FDynamicMeshUVOverlay* ROIUVs = ROIMesh.Attributes()->PrimaryUV();
	if (ROIUVs == nullptr) return;

	const FDynamicSubmesh3& Submesh = *ActiveROI->Submesh;
	const TArray<FColor>& StampImage = Stamp->GetColorBuffer();
	const int StampW = Stamp->GetWidth();
	const int StampH = Stamp->GetHeight();
	const bool bStampSRGB = Stamp->IsSRGB();
	const EImageStampMode StampMode = Stamp->GetMode();
	const EImageStampAlphaSource StampAlphaSource = Stamp->GetAlphaSource();
	// AlphaMask stamps need a tint; use white for now until per-tool stroke color is wired up.
	const FLinearColor TintColor = FLinearColor::White;

	// Search radius covers the disc-of-radius-R fully, with slack for surface curvature
	// pushing texel SurfacePos out of the tangent plane.
	const double SearchRadius = ActiveROI->Radius * 2.0;
	const FVector3d LocalCenter = TargetTransform.InverseTransformPosition(Center);

	bool bImageModified = false;
	TArray<int32> TmpQueryBuffer;
	TArray<const FSparsePointOctreeCell*> OctreeQueryCache;

	// Per-texel before/after for undo. Populated as we composite; emitted as an
	// FTextureEditChange on success so undo/redo can replay the stamp.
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

				if (StampUV.X < 0.0f || StampUV.X > 1.0f || StampUV.Y < 0.0f || StampUV.Y > 1.0f) return;

				FColor SampledByte;
				if (GS::SampleTextureBufferAtUV(StampImage.GetData(), StampW, StampH,
					FVector2d(StampUV.X, StampUV.Y), SampledByte) == false) return;
				const FLinearColor SampledLinear = bStampSRGB
					? FLinearColor::FromSRGBColor(SampledByte)
					: SampledByte.ReinterpretAsLinear();

				// FullRGBA: stamp's RGB is used directly, alpha drives composite.
				// AlphaMask: TintColor RGB, stamp's selected channel becomes alpha.
				FLinearColor StampPixel;
				if (StampMode == EImageStampMode::FullRGBA) {
					StampPixel = SampledLinear;
				} else {
					float MaskAlpha = 0.0f;
					switch (StampAlphaSource) {
						case EImageStampAlphaSource::Red:    MaskAlpha = SampledLinear.R; break;
						case EImageStampAlphaSource::Green:  MaskAlpha = SampledLinear.G; break;
						case EImageStampAlphaSource::Blue:   MaskAlpha = SampledLinear.B; break;
						case EImageStampAlphaSource::Alpha:  MaskAlpha = SampledLinear.A; break;
						case EImageStampAlphaSource::MaxRGB: MaskAlpha = FMath::Max3(SampledLinear.R, SampledLinear.G, SampledLinear.B); break;
					}
					StampPixel = FLinearColor(TintColor.R, TintColor.G, TintColor.B, MaskAlpha);
				}

				// Standard "over" composite. RGB only — preserve the destination alpha.
				const GS::Vector4f OldColor = TextureEditCache.ColorCache->GetColor(PointID);
				const float a = StampPixel.A;
				const float ia = 1.0f - a;
				GS::Vector4f NewColor;
				NewColor.X = OldColor.X * ia + StampPixel.R * a;
				NewColor.Y = OldColor.Y * ia + StampPixel.G * a;
				NewColor.Z = OldColor.Z * ia + StampPixel.B * a;
				NewColor.W = OldColor.W;
				TextureEditCache.ColorCache->SetColor(PointID, NewColor);

				const FLinearColor NewLinear(NewColor.X, NewColor.Y, NewColor.Z, NewColor.W);
				const FLinearColor OldLinear(OldColor.X, OldColor.Y, OldColor.Z, OldColor.W);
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
}


void UCTLiveStampTool::ApplyTextureEditDelta(const FTextureEditDelta& Delta, bool bRevert)
{
	if (!IsActivePaintTextureValid()) return;
	Delta.Apply(TextureEditCache, TextureColorBuffer4b, PaintTextureWidth, bIsSRGB, bRevert);
	PushFullImageUpdate();
}


#undef LOCTEXT_NAMESPACE
