// Copyright Gradientspace Corp. All Rights Reserved.
#include "Tools/CTFeatureEraserTool.h"

#include "InteractiveToolManager.h"
#include "PreviewMesh.h"
#include "ToolDataVisualizer.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMeshEditor.h"
#include "DynamicSubmesh3.h"
#include "MeshBoundaryLoops.h"
#include "Selections/MeshFaceSelection.h"
#include "EdgeLoop.h"
#include "BoxTypes.h"
#include "VectorTypes.h"

#include "DynamicMesh/MeshNormals.h"
#include "Parameterization/MeshLocalParam.h"
#include "Parameterization/DynamicMeshUVEditor.h"
#include "CleaningOps/HoleFillOp.h"
#include "Operations/SmoothHoleFiller.h"

#include "Materials/MaterialInstanceDynamic.h"
#include "Components/DynamicMeshComponent.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"

#include "Tools/CTToolUtils.h"
#include "Tools/GSToolUtils.h"
#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "GSToolsSystem.h"

#include "Changes/MeshReplacementChange.h"

#include "StableDiffusionCppSubsystem.h"
#include "FalAISubsystem.h"
#include "Utility/GSUETextureUtil.h"   // GS::SampleTextureBufferAtUV
#include "ImageCore.h"
#include "ImageUtils.h"                 // FImageUtils::SaveImageByExtension (debug dumps)
#include "HAL/FileManager.h"

using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UCTFeatureEraserTool"


void FGSDebugGeometry::Draw(FToolDataVisualizer& Visualizer) const
{
	// Drawn depth-tested=false so debug geometry shows through the preview mesh.
	for (const FLine& L : Lines)
	{
		Visualizer.DrawLine(L.A, L.B, L.Color, L.Thickness, false);
	}
}


namespace CTFeatureEraserLocals
{
	static const FColor OrangeFillColor = FColor(255, 128, 0, 255);

	// Debug visualization (ExpMap seed-frame axes + failed-UV triangle outlines) is disabled for
	// now — flip to true to re-enable both the line creation in RecomputeResult's flatten step and
	// the Render() draw.
	static constexpr bool bEnableDebugGeometry = false;

	// Fixed prompt for the mask-free "virtual" infill paths (Nano Banana 2, local FLUX.2 Klein).
	// Those backends take no mask; the fill region is painted OrangeFillColor into the source image
	// and the model is asked to erase it. Kept here as a single tunable constant rather than using
	// the user's PromptText.
	static const TCHAR* NanoBananaErasePrompt = TEXT("Erase the orange area. Avoid changing the rest of the image. Smoothly fill the erased area with colors/patterns similar to the surrounding area. Keep the overall tone/contrast of the image, outside the orange area. ");

	// Bilinear-safety border around the new UV island, in texels. UV placement reserves
	// IslandBorderPixels of empty space around the island so a gutter fits, and the orange
	// fill paints IslandFillBorderPixels of that border with the island color — so bilinear
	// sampling near the island edge reads the island color rather than a neighbor's texels.
	// The remaining (IslandBorderPixels - IslandFillBorderPixels) px stay as a safety gap.
	static constexpr int IslandBorderPixels = 8;
	static constexpr int IslandFillBorderPixels = 6;

	// Forked from FDynamicMeshUVEditor::SetTriangleUVsFromExpMap (single-ExpMap overload),
	// additionally returning the exponential-map seed frame used for the projection. Computes a
	// single Discrete Exponential Map over the given (connected) triangle set and assigns the
	// resulting UVs to a fresh UV island on the overlay. Returns the new UV element ids in
	// OutNewUVElements and the seed frame in OutSeedFrame.
	static bool SetTriangleUVsFromExpMapWithFrame(
		FDynamicMesh3& Mesh,
		FDynamicMeshUVEditor& UVEditor,
		const TArray<int32>& Triangles,
		const FDynamicMeshUVEditor::FExpMapOptions& Options,
		FFrame3d& OutSeedFrame,
		TArray<int32>& OutNewUVElements,
		FGSDebugGeometry& Debug)
	{
		FDynamicMeshUVOverlay* UVOverlay = UVEditor.GetOverlay();
		if (UVOverlay == nullptr) return false;
		if (Triangles.Num() == 0) return false;

		UVEditor.ResetUVs(Triangles);

		FDynamicSubmesh3 SubmeshCalc(&Mesh, Triangles, (int)EMeshComponents::None, false);
		FDynamicMesh3& Submesh = SubmeshCalc.GetSubmesh();
		FMeshNormals::QuickComputeVertexNormals(Submesh);

		if (Options.NormalSmoothingRounds > 0)
		{
			FMeshNormals::SmoothVertexNormals(Submesh, Options.NormalSmoothingRounds, Options.NormalSmoothingAlpha);
		}

		FFrame3d SeedFrame;
		int32 FrameVertexID = FDynamicMesh3::InvalidID;
		bool bFrameOK = FDynamicMeshUVEditor::EstimateGeodesicCenterFrameVertex(Submesh, SeedFrame, FrameVertexID, true);
		if (!Submesh.IsVertex(FrameVertexID))
		{
			return false;
		}
		OutSeedFrame = SeedFrame;

		// DEBUG: draw the ExpMap seed frame as RGB axes (X=red, Y=green, Z=blue). Axis length is
		// scaled from the submesh extent so it's visible regardless of mesh size. Submesh vertex
		// positions match the base mesh, so these are valid mesh-local coordinates.
		if (bEnableDebugGeometry)
		{
			const FAxisAlignedBox3d SubBounds = Submesh.GetBounds();
			double AxisLen = SubBounds.MaxDim() * 0.15;
			if (!(AxisLen > 0.0)) AxisLen = 1.0;
			const FVector3d O = SeedFrame.Origin;
			Debug.AddLine(O, O + AxisLen * SeedFrame.X(), FLinearColor::Red,   2.0f);
			Debug.AddLine(O, O + AxisLen * SeedFrame.Y(), FLinearColor::Green, 2.0f);
			Debug.AddLine(O, O + AxisLen * SeedFrame.Z(), FLinearColor::Blue,  2.0f);
		}

		TMeshLocalParam<FDynamicMesh3> Param(&Submesh);
		Param.ParamMode = ELocalParamTypes::ExponentialMapUpwindAvg;
		Param.ComputeToMaxDistance(FrameVertexID, SeedFrame, TNumericLimits<float>::Max());

		TArray<int32> VtxElementIDs;
		VtxElementIDs.Init(IndexConstants::InvalidID, Submesh.MaxVertexID());
		for (int32 vid : Submesh.VertexIndicesItr())
		{
			if (Param.HasUV(vid))
			{
				VtxElementIDs[vid] = UVOverlay->AppendElement((FVector2f)Param.GetUV(vid));
				OutNewUVElements.Add(VtxElementIDs[vid]);
			}
		}

		int32 NumFailed = 0;
		for (int32 tid : Submesh.TriangleIndicesItr())
		{
			FIndex3i SubTri = Submesh.GetTriangle(tid);
			FIndex3i UVTri = { VtxElementIDs[SubTri.A], VtxElementIDs[SubTri.B], VtxElementIDs[SubTri.C] };
			if (UVTri.A == IndexConstants::InvalidID || UVTri.B == IndexConstants::InvalidID || UVTri.C == IndexConstants::InvalidID)
			{
				NumFailed++;
				// DEBUG: outline the failed triangle (no valid ExpMap UV at one or more corners) in
				// magenta so the unparameterized region is visible in the viewport.
				if (bEnableDebugGeometry)
				{
					const FVector3d PA = Submesh.GetVertex(SubTri.A);
					const FVector3d PB = Submesh.GetVertex(SubTri.B);
					const FVector3d PC = Submesh.GetVertex(SubTri.C);
					Debug.AddLine(PA, PB, FLinearColor(1.0f, 0.0f, 1.0f), 3.0f);
					Debug.AddLine(PB, PC, FLinearColor(1.0f, 0.0f, 1.0f), 3.0f);
					Debug.AddLine(PC, PA, FLinearColor(1.0f, 0.0f, 1.0f), 3.0f);
				}
				continue;
			}
			int32 BaseTID = SubmeshCalc.MapTriangleToBaseMesh(tid);
			UVOverlay->SetTriangle(BaseTID, UVTri);
		}

		return bFrameOK && (NumFailed == 0);
	}

	static double TriArea3D(const FDynamicMesh3& Mesh, int tid)
	{
		FVector3d A, B, C;
		Mesh.GetTriVertices(tid, A, B, C);
		return 0.5 * (B - A).Cross(C - A).Length();
	}

	static double TriAreaUV(const FVector2d& A, const FVector2d& B, const FVector2d& C)
	{
		return 0.5 * FMath::Abs((B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X));
	}

	// Rasterize the triangle (P0,P1,P2) given in pixel coordinates over a WxH image, calling
	// PerPixel(px, py, bary) for every covered pixel center. The barycentric weights correspond
	// to (P0,P1,P2) in order, so a caller can interpolate any per-corner attribute with them.
	static void RasterizeTriangle(
		const FVector2d& P0, const FVector2d& P1, const FVector2d& P2,
		int W, int H,
		TFunctionRef<void(int px, int py, const FVector3d& bary)> PerPixel)
	{
		const double Denom = (P1.Y - P2.Y) * (P0.X - P2.X) + (P2.X - P1.X) * (P0.Y - P2.Y);
		if (FMath::Abs(Denom) < 1e-12) return;
		const double InvDenom = 1.0 / Denom;

		int MinX = FMath::Clamp((int)FMath::FloorToInt(FMath::Min3(P0.X, P1.X, P2.X)), 0, W - 1);
		int MaxX = FMath::Clamp((int)FMath::CeilToInt (FMath::Max3(P0.X, P1.X, P2.X)), 0, W - 1);
		int MinY = FMath::Clamp((int)FMath::FloorToInt(FMath::Min3(P0.Y, P1.Y, P2.Y)), 0, H - 1);
		int MaxY = FMath::Clamp((int)FMath::CeilToInt (FMath::Max3(P0.Y, P1.Y, P2.Y)), 0, H - 1);

		// Small negative tolerance so shared edges between adjacent triangles don't leave cracks.
		const double Eps = -1e-6;
		for (int y = MinY; y <= MaxY; ++y)
		{
			for (int x = MinX; x <= MaxX; ++x)
			{
				const double sx = (double)x + 0.5;
				const double sy = (double)y + 0.5;
				const double a = ((P1.Y - P2.Y) * (sx - P2.X) + (P2.X - P1.X) * (sy - P2.Y)) * InvDenom;
				const double b = ((P2.Y - P0.Y) * (sx - P2.X) + (P0.X - P2.X) * (sy - P2.Y)) * InvDenom;
				const double c = 1.0 - a - b;
				if (a >= Eps && b >= Eps && c >= Eps)
				{
					PerPixel(x, y, FVector3d(a, b, c));
				}
			}
		}
	}

	// Debug helper: write an FImage to C:/scratch/<Name> as PNG (creating the dir if needed).
	static void DebugSaveImage(const FImage& Img, const TCHAR* Name)
	{
		if (Img.GetWidth() <= 0 || Img.GetHeight() <= 0) return;
		IFileManager::Get().MakeDirectory(TEXT("C:/scratch"), true);
		const FString Path = FString::Printf(TEXT("C:/scratch/%s"), Name);
		const bool bOK = FImageUtils::SaveImageByExtension(*Path, Img);
		UE_LOG(LogTemp, Display, TEXT("CTFeatureEraser debug save '%s' -> %s"),
			*Path, bOK ? TEXT("ok") : TEXT("FAILED"));
	}

	// Dilate a written-pixel coverage mask by Radius pixels, copying the nearest written color
	// outward so the painted island has no gaps at its triangle/edge fringe (avoids seams and
	// bilinear bleed of unwritten background pixels). Operates in-place on Pixels/Written.
	static void DilateWritten(FColor* Pixels, TArray<uint8>& Written, int W, int H, int Radius)
	{
		if (Radius <= 0) return;
		for (int Iter = 0; Iter < Radius; ++Iter)
		{
			TArray<uint8> PrevWritten = Written;
			for (int y = 0; y < H; ++y)
			{
				for (int x = 0; x < W; ++x)
				{
					const int idx = y * W + x;
					if (PrevWritten[idx]) continue;
					// Take the first written 4-neighbour.
					int srcIdx = -1;
					if (x > 0     && PrevWritten[idx - 1]) srcIdx = idx - 1;
					else if (x < W - 1 && PrevWritten[idx + 1]) srcIdx = idx + 1;
					else if (y > 0     && PrevWritten[idx - W]) srcIdx = idx - W;
					else if (y < H - 1 && PrevWritten[idx + W]) srcIdx = idx + W;
					if (srcIdx >= 0)
					{
						Pixels[idx] = Pixels[srcIdx];
						Written[idx] = 1;
					}
				}
			}
		}
	}

	// Two-pass chamfer distance transform: returns, for every pixel of a WxH image, the (approximate
	// Euclidean) distance in pixels to the nearest pixel where Mask != 0. Mask pixels get distance 0.
	// Used to build a falloff around the fill region so the generated result can be bled outward into
	// the surrounding kept triangles with a smoothly-fading weight.
	static void ComputeDistanceField(const TArray<uint8>& Mask, int W, int H, TArray<float>& OutDist)
	{
		const float BIG = 1e9f;
		OutDist.SetNumUninitialized(W * H);
		for (int i = 0; i < W * H; ++i) OutDist[i] = Mask[i] ? 0.0f : BIG;

		const float d1 = 1.0f;
		const float d2 = 1.41421356f;
		// Forward pass (top-left to bottom-right): pull from the already-visited N/W/NW/NE neighbours.
		for (int y = 0; y < H; ++y)
		{
			for (int x = 0; x < W; ++x)
			{
				const int idx = y * W + x;
				float v = OutDist[idx];
				if (x > 0)               v = FMath::Min(v, OutDist[idx - 1]     + d1);
				if (y > 0)               v = FMath::Min(v, OutDist[idx - W]     + d1);
				if (x > 0     && y > 0)  v = FMath::Min(v, OutDist[idx - W - 1] + d2);
				if (x < W - 1 && y > 0)  v = FMath::Min(v, OutDist[idx - W + 1] + d2);
				OutDist[idx] = v;
			}
		}
		// Backward pass (bottom-right to top-left): pull from the S/E/SE/SW neighbours.
		for (int y = H - 1; y >= 0; --y)
		{
			for (int x = W - 1; x >= 0; --x)
			{
				const int idx = y * W + x;
				float v = OutDist[idx];
				if (x < W - 1)               v = FMath::Min(v, OutDist[idx + 1]     + d1);
				if (y < H - 1)               v = FMath::Min(v, OutDist[idx + W]     + d1);
				if (x < W - 1 && y < H - 1)  v = FMath::Min(v, OutDist[idx + W + 1] + d2);
				if (x > 0     && y < H - 1)  v = FMath::Min(v, OutDist[idx + W - 1] + d2);
				OutDist[idx] = v;
			}
		}
	}

	// Closest point to P on the 2D segment [A,B].
	static FVector2d ClosestPointOnSegment2D(const FVector2d& P, const FVector2d& A, const FVector2d& B)
	{
		const FVector2d AB = B - A;
		const double LenSq = AB.X * AB.X + AB.Y * AB.Y;
		double t = (LenSq > 1e-12) ? (((P.X - A.X) * AB.X + (P.Y - A.Y) * AB.Y) / LenSq) : 0.0;
		t = FMath::Clamp(t, 0.0, 1.0);
		return FVector2d(A.X + t * AB.X, A.Y + t * AB.Y);
	}

	// Closest point to P on the 2D triangle boundary (A,B,C) — the nearest of the three edge
	// projections. For a P outside the triangle (the gutter case) this is the point on the silhouette
	// edge to copy the bordering texel color from.
	static FVector2d ClosestPointOnTriangle2D(
		const FVector2d& P, const FVector2d& A, const FVector2d& B, const FVector2d& C)
	{
		const FVector2d Q0 = ClosestPointOnSegment2D(P, A, B);
		const FVector2d Q1 = ClosestPointOnSegment2D(P, B, C);
		const FVector2d Q2 = ClosestPointOnSegment2D(P, C, A);
		const double d0 = (P - Q0).SizeSquared();
		const double d1 = (P - Q1).SizeSquared();
		const double d2 = (P - Q2).SizeSquared();
		if (d0 <= d1 && d0 <= d2) return Q0;
		return (d1 <= d2) ? Q1 : Q2;
	}
}


// Records a before/after FImage snapshot of a UGSMaterial's BaseColor for transactional undo of
// the orange-island texture paint. Targets the UGSMaterial.
class FCTFeatureEraser_BaseColorChange : public FToolCommandChange
{
public:
	FImage Before;
	FImage After;

	virtual void Apply(UObject* Object) override
	{
		if (UGSMaterial* GSMat = Cast<UGSMaterial>(Object))
		{
			GSMat->BaseColor = After;
			UGSSceneSubsystem::Get()->RefreshMaterialInstance(GSMat);
		}
	}
	virtual void Revert(UObject* Object) override
	{
		if (UGSMaterial* GSMat = Cast<UGSMaterial>(Object))
		{
			GSMat->BaseColor = Before;
			UGSSceneSubsystem::Get()->RefreshMaterialInstance(GSMat);
		}
	}
	virtual FString ToString() const override { return TEXT("FCTFeatureEraser_BaseColorChange"); }
};


// ---------------------------------------------------------------------------------------------

bool UCTFeatureEraserToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	UDynamicMeshSO* SO = GS::GetSingleTargetMeshSO();
	return (SO != nullptr) && SO->HasCurrentElementSelection();
}

UInteractiveTool* UCTFeatureEraserToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTFeatureEraserTool* NewTool = NewObject<UCTFeatureEraserTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->TargetMeshSO = GS::GetSingleTargetMeshSO();
	return NewTool;
}


// ---------------------------------------------------------------------------------------------

void UCTFeatureEraserTool::Setup()
{
	UInteractiveTool::Setup();

	if (!ensure(TargetMeshSO)) return;

	Settings = NewObject<UCTFeatureEraserToolSettings>(this);
	Settings->RestoreProperties(this);
	AddToolPropertySource(Settings);

	Settings->WatchProperty(Settings->FillSmoothness, [this](float) { RecomputeResult(DebugGeometry); });
	Settings->WatchProperty(Settings->FillDensity, [this](float) { RecomputeResult(DebugGeometry); });
	Settings->WatchProperty(Settings->NormalSmoothingRounds, [this](int) { RecomputeResult(DebugGeometry); });
	Settings->WatchProperty(Settings->UVDensityScale, [this](float) { RecomputeResult(DebugGeometry); });
	Settings->WatchProperty(Settings->IslandMargin, [this](float) { RecomputeResult(DebugGeometry); });

	// Bleed distance and tone-match are composite-only: they don't change the mesh/UVs or require a
	// new generation, so re-composite the cached infill result in place when they change. No-op until
	// a result has been generated (RecompositeInfill guards on InfillData.bValid).
	Settings->WatchProperty(Settings->TextureBleedDistance, [this](int) { RecompositeInfill(); });
	Settings->WatchProperty(Settings->bToneMatchInfill, [this](bool) { RecompositeInfill(); });

	// Expmap-patch visualization: a separate, initially-hidden preview mesh showing the region
	// exponential-map with a checkerboard material. GenerateInfill builds the patch; the toggle just
	// shows/hides it.
	ExpMapPreviewMesh = NewObject<UPreviewMesh>(this);
	ExpMapPreviewMesh->CreateInWorld(TargetWorld, TargetMeshSO->GetTransform());
	GS::ConfigurePreviewMeshForToolSystem(ExpMapPreviewMesh, false);
	ExpMapPreviewMesh->SetVisible(false);
	ExpMapCheckerMaterial = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/RuntimeToolsFrameworkMaterials/M_Checker.M_Checker"));
	Settings->WatchProperty(Settings->bShowExpMapPreview, [this](bool) { RefreshExpMapPreview(); });

	PreviewMesh = NewObject<UPreviewMesh>(this);
	PreviewMesh->CreateInWorld(TargetWorld, TargetMeshSO->GetTransform());
	GS::ConfigurePreviewMeshForToolSystem(PreviewMesh, false);
	// enable selection highlight if material supports it
	PreviewMesh->GetRootComponent()->SetCustomPrimitiveDataFloat(0, 1.0f);

	// In deferred mode keep the unedited original mesh on screen and the preview hidden; the preview
	// is still updated in the background by RecomputeResult, but RevealPreview() only swaps them in
	// once the first infill result returns — so the user never sees the intermediate mesh change.
	PreviewMesh->SetVisible(!bDeferTextureUntilInfill);
	TargetMeshSO->SetVisible(bDeferTextureUntilInfill);

	// Capture the SO's current triangle selection as our working set. Grow/Shrink mutate this set
	// (the SO selection is left untouched); RecomputeResult deletes/fills whatever it holds.
	TargetMeshSO->GetSelectedTriangles(WorkingSelection);

	RecomputeResult(DebugGeometry);

	GetToolManager()->DisplayMessage(
		bDeferTextureUntilInfill
			? LOCTEXT("StartupMessageDeferred", "Feature Eraser: the selected region was deleted, hole-filled, and flattened into a new UV island. Generating the infill texture...")
			: LOCTEXT("StartupMessage", "Feature Eraser: the selected region was deleted, hole-filled, flattened into a new UV island, and the island's texture space painted orange."),
		EToolMessageLevel::UserNotification);

	// TEMPORARY: in deferred mode the orange placeholder is never shown; kick off the infill right
	// away so the new island's texture is filled directly when the generated result returns.
	if (bDeferTextureUntilInfill)
	{
		GenerateInfill();
	}
}


void UCTFeatureEraserTool::RecomputeResult(FGSDebugGeometry& Debug)
{
	using namespace CTFeatureEraserLocals;

	// Clear the previous frame's debug lines; the flatten step below repopulates them.
	Debug.Reset();

	bResultValid = false;
	bHasResultBaseColor = false;
	ResultBaseColor = FImage();

	if (!TargetMeshSO) return;

	// (0) Gather inputs: a working copy of the mesh and the selected triangles. The selection is
	//     the tool's working set (seeded from the SO at Setup, then adjusted by Grow/Shrink).
	FDynamicMesh3 Mesh = TargetMeshSO->GetMeshCopy();
	const TArray<int>& SelectedTris = WorkingSelection;
	if (SelectedTris.Num() == 0)
	{
		PreviewMesh->UpdatePreview(MoveTemp(Mesh));
		return;
	}

	// Record the vertices that sit on the boundary between the selected region and the kept
	// region; after deletion these identify the newly-created hole loops (vs. pre-existing
	// open boundaries elsewhere on the mesh).
	TSet<int> SelectedSet(SelectedTris);
	TSet<int> HoleBoundaryVerts;
	for (int tid : SelectedTris)
	{
		if (!Mesh.IsTriangle(tid)) continue;
		FIndex3i TriEdges = Mesh.GetTriEdges(tid);
		for (int j = 0; j < 3; ++j)
		{
			int eid = TriEdges[j];
			FIndex2i EdgeT = Mesh.GetEdgeT(eid);
			int Other = (EdgeT.A == tid) ? EdgeT.B : EdgeT.A;
			bool bOtherKept = (Other != FDynamicMesh3::InvalidID) && (SelectedSet.Contains(Other) == false);
			if (bOtherKept)
			{
				FIndex2i EdgeV = Mesh.GetEdgeV(eid);
				HoleBoundaryVerts.Add(EdgeV.A);
				HoleBoundaryVerts.Add(EdgeV.B);
			}
		}
	}

	// (1) Delete the selected region.
	{
		FDynamicMeshEditor Editor(&Mesh);
		Editor.RemoveTriangles(SelectedTris, true);
	}

	// (2) Identify the new hole boundary loops and smoothly fill them.
	FMeshBoundaryLoops BoundaryLoops(&Mesh, true);
	TArray<FEdgeLoop> FillLoops;
	for (const FEdgeLoop& Loop : BoundaryLoops.Loops)
	{
		bool bIsNewHole = false;
		for (int vid : Loop.Vertices)
		{
			if (HoleBoundaryVerts.Contains(vid)) { bIsNewHole = true; break; }
		}
		if (bIsNewHole)
		{
			FillLoops.Add(Loop);
		}
	}

	TArray<int32> FillTris;
	if (FillLoops.Num() > 0)
	{
		FHoleFillOp FillOp;
		FillOp.OriginalMesh = MakeShared<FDynamicMesh3, ESPMode::ThreadSafe>(Mesh);
		FillOp.FillType = EHoleFillOpFillType::Smooth;
		FillOp.Loops = FillLoops;
		FillOp.SmoothFillOptions.InteriorSmoothness = Settings->FillSmoothness;
		FillOp.SmoothFillOptions.FillDensityScalar = Settings->FillDensity;
		FillOp.CalculateResult(nullptr);

		TUniquePtr<FDynamicMesh3> Filled = FillOp.ExtractResult();
		if (Filled.IsValid())
		{
			Mesh = MoveTemp(*Filled);
		}
		FillTris = FillOp.NewTriangles;

		// compute smooth normals along boundary loops
		FDynamicMeshNormalOverlay* Normals = (Mesh.Attributes() != nullptr) ? Mesh.Attributes()->PrimaryNormals() : nullptr;
		if (Normals != nullptr)
		{
			for (const FEdgeLoop& Loop : FillLoops)
			{
				for (int vid : Loop.Vertices)
				{
					FVector3f Normal = (FVector3f)FMeshNormals::ComputeVertexNormal(Mesh, vid);
					for (int tid : Mesh.VtxTrianglesItr(vid))
					{
						int idx = Mesh.GetTriangle(tid).IndexOf(vid);
						FIndex3i elemTri;
						if (Normals->GetTriangleIfValid(tid, elemTri))
							Normals->SetElement(elemTri[idx], Normal);
					}
				}
			}
		}

	}

	// (3) Flatten the fill region into a new UV island using the frame-returning ExpMap fork.
	if (Mesh.HasAttributes() == false)
	{
		Mesh.EnableAttributes();
	}
	FDynamicMeshUVEditor UVEditor(&Mesh, 0, true);
	FDynamicMeshUVOverlay* UVOverlay = UVEditor.GetOverlay();

	TArray<int32> NewIslandElements;
	bool bIslandOK = false;
	if (FillTris.Num() > 0 && UVOverlay != nullptr)
	{
		FDynamicMeshUVEditor::FExpMapOptions ExpOptions;
		ExpOptions.NormalSmoothingRounds = Settings->NormalSmoothingRounds;
		ExpOptions.NormalSmoothingAlpha = 0.25;
		bIslandOK = SetTriangleUVsFromExpMapWithFrame(
			Mesh, UVEditor, FillTris, ExpOptions, IslandFrame, NewIslandElements, Debug);
		if (!bIslandOK)
		{
			UE_LOG(LogTemp, Warning, TEXT("CTFeatureEraserTool: ExpMap flattening failed (fill region may be disconnected)."));
		}
	}

	// Target texture (slot-0 BaseColor) dimensions, used for both the UV placement border and
	// the orange fill. Default 512 to match the WorkImg fallback in step (5).
	UGSMaterialSet* MatSet = TargetMeshSO->GetMaterialSet();
	UGSMaterial* Slot0Mat = (MatSet && MatSet->Materials.Num() > 0) ? MatSet->Materials[0] : nullptr;
	int TexW = 512, TexH = 512;
	if (Slot0Mat != nullptr && Slot0Mat->BaseColor.GetWidth() > 0 && Slot0Mat->BaseColor.GetHeight() > 0)
	{
		TexW = (int)Slot0Mat->BaseColor.GetWidth();
		TexH = (int)Slot0Mat->BaseColor.GetHeight();
	}

	// (4) Allocate UV/texture space: match the existing UV density and place the new island
	//     above or to the right of the existing islands (whichever has more free space in [0,1]).
	FAxisAlignedBox2d ExistingUVBounds = FAxisAlignedBox2d::Empty();
	double ExistingUVArea = 0.0, Existing3DArea = 0.0;
	if (UVOverlay != nullptr)
	{
		TSet<int> FillTriSet(FillTris);
		for (int tid : Mesh.TriangleIndicesItr())
		{
			if (FillTriSet.Contains(tid)) continue;
			if (!UVOverlay->IsSetTriangle(tid)) continue;
			FIndex3i UVTri = UVOverlay->GetTriangle(tid);
			FVector2d U0 = (FVector2d)UVOverlay->GetElement(UVTri.A);
			FVector2d U1 = (FVector2d)UVOverlay->GetElement(UVTri.B);
			FVector2d U2 = (FVector2d)UVOverlay->GetElement(UVTri.C);
			ExistingUVBounds.Contain(U0); ExistingUVBounds.Contain(U1); ExistingUVBounds.Contain(U2);
			ExistingUVArea += TriAreaUV(U0, U1, U2);
			Existing3DArea += TriArea3D(Mesh, tid);
		}
	}

	FAxisAlignedBox2d NewIslandBounds = FAxisAlignedBox2d::Empty();
	if (bIslandOK && UVOverlay != nullptr)
	{
		// Current (raw, ExpMap is ~isometric so units are world-distance) island bounds & areas.
		double NewUVArea = 0.0, New3DArea = 0.0;
		for (int tid : FillTris)
		{
			if (!UVOverlay->IsSetTriangle(tid)) continue;
			FIndex3i UVTri = UVOverlay->GetTriangle(tid);
			FVector2d U0 = (FVector2d)UVOverlay->GetElement(UVTri.A);
			FVector2d U1 = (FVector2d)UVOverlay->GetElement(UVTri.B);
			FVector2d U2 = (FVector2d)UVOverlay->GetElement(UVTri.C);
			NewUVArea += TriAreaUV(U0, U1, U2);
			New3DArea += TriArea3D(Mesh, tid);
		}

		// Target density (UV units per world unit) = density of existing islands. Fall back to
		// 1.0 (i.e. leave the ExpMap UVs unscaled) when there are no existing UVs to match.
		double ExistingDensity = (ExistingUVArea > 0 && Existing3DArea > 0)
			? FMath::Sqrt(ExistingUVArea / Existing3DArea) : 1.0;
		double RawDensity = (NewUVArea > 0 && New3DArea > 0)
			? FMath::Sqrt(NewUVArea / New3DArea) : 1.0;
		double Scale = (RawDensity > KINDA_SMALL_NUMBER) ? (ExistingDensity / RawDensity) : 1.0;
		Scale *= FMath::Max(0.01f, Settings->UVDensityScale);

		// Raw bounds before scaling, to scale about the island's min corner.
		FAxisAlignedBox2d RawBounds = FAxisAlignedBox2d::Empty();
		for (int eid : NewIslandElements)
		{
			RawBounds.Contain((FVector2d)UVOverlay->GetElement(eid));
		}

		// Decide placement: more room to the right, or above, the existing islands. Reserve an
		// IslandBorderPixels gutter (converted to UV) around the island in addition to the user
		// margin, so the orange fill's bilinear-safety border (step 5) has room and never
		// overlaps a neighboring island.
		double Margin = Settings->IslandMargin;
		const double BorderU = (double)IslandBorderPixels / (double)TexW;
		const double BorderV = (double)IslandBorderPixels / (double)TexH;
		FVector2d TargetMin;
		if (ExistingUVBounds.IsEmpty())
		{
			// No existing UVs: place at the origin but inset by the border so the gutter fits.
			TargetMin = FVector2d(BorderU, BorderV);
		}
		else
		{
			double RightSpace = 1.0 - ExistingUVBounds.Max.X;
			double AboveSpace = 1.0 - ExistingUVBounds.Max.Y;
			if (RightSpace >= AboveSpace)
			{
				TargetMin = FVector2d(ExistingUVBounds.Max.X + Margin + BorderU, ExistingUVBounds.Min.Y + BorderV);
			}
			else
			{
				TargetMin = FVector2d(ExistingUVBounds.Min.X + BorderU, ExistingUVBounds.Max.Y + Margin + BorderV);
			}
		}

		// Apply scale (about RawBounds.Min) then translate so the scaled island starts at TargetMin.
		for (int eid : NewIslandElements)
		{
			FVector2d UV = (FVector2d)UVOverlay->GetElement(eid);
			UV = (UV - RawBounds.Min) * Scale + TargetMin;
			UVOverlay->SetElement(eid, (FVector2f)UV);
			NewIslandBounds.Contain(UV);
		}

		UE_LOG(LogTemp, Display,
			TEXT("CTFeatureEraser placement: existing UV bounds [%.3f,%.3f]-[%.3f,%.3f], island placed [%.3f,%.3f]-[%.3f,%.3f]%s"),
			ExistingUVBounds.Min.X, ExistingUVBounds.Min.Y, ExistingUVBounds.Max.X, ExistingUVBounds.Max.Y,
			NewIslandBounds.Min.X, NewIslandBounds.Min.Y, NewIslandBounds.Max.X, NewIslandBounds.Max.Y,
			(NewIslandBounds.Max.X > 1.0 || NewIslandBounds.Max.Y > 1.0 || NewIslandBounds.Min.X < 0.0 || NewIslandBounds.Min.Y < 0.0)
				? TEXT("  *** OUTSIDE [0,1] — island will sample/paint wrong texels ***") : TEXT(""));
	}

	// (5) Paint the new island's texture region orange on a copy of material slot 0's BaseColor.
	//     Skipped in deferred mode (bDeferTextureUntilInfill): there we never show the orange
	//     placeholder — the preview keeps the original texture until GenerateInfill's result lands.
	if (!bDeferTextureUntilInfill && Slot0Mat != nullptr && bIslandOK && NewIslandBounds.IsEmpty() == false)
	{
		FImage WorkImg;
		if (Slot0Mat->BaseColor.GetWidth() > 0 && Slot0Mat->BaseColor.GetHeight() > 0)
		{
			Slot0Mat->BaseColor.CopyTo(WorkImg, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		}
		else
		{
			WorkImg.Init(TexW, TexH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			TArrayView<FColor> Init((FColor*)WorkImg.RawData.GetData(), TexW * TexH);
			for (FColor& C : Init) { C = FColor::White; }
		}

		FColor* Pixels = (FColor*)WorkImg.RawData.GetData();

		// Expand the painted rect outward by IslandFillBorderPixels so the island color spills
		// into the reserved border. Bilinear taps just outside the island then read orange
		// instead of the surrounding (white / neighbor) texels, avoiding a dark fringe.
		int X0 = FMath::Clamp(FMath::FloorToInt((float)(NewIslandBounds.Min.X * TexW)) - IslandFillBorderPixels, 0, TexW - 1);
		int Y0 = FMath::Clamp(FMath::FloorToInt((float)(NewIslandBounds.Min.Y * TexH)) - IslandFillBorderPixels, 0, TexH - 1);
		int X1 = FMath::Clamp(FMath::CeilToInt((float)(NewIslandBounds.Max.X * TexW)) + IslandFillBorderPixels, 0, TexW - 1);
		int Y1 = FMath::Clamp(FMath::CeilToInt((float)(NewIslandBounds.Max.Y * TexH)) + IslandFillBorderPixels, 0, TexH - 1);
		for (int y = Y0; y <= Y1; ++y)
		{
			for (int x = X0; x <= X1; ++x)
			{
				Pixels[y * TexW + x] = OrangeFillColor;
			}
		}

		ResultBaseColor = MoveTemp(WorkImg);
		bHasResultBaseColor = true;
	}

	// (6) Push the result to the preview mesh, with the input mesh's materials (slot 0 swapped
	//     for a live MID sampling the painted texture).
	ResultMesh = MakeShared<FDynamicMesh3>(Mesh);
	ResultFillTris = FillTris;
	PreviewMesh->UpdatePreview(MoveTemp(Mesh));

	UpdateIslandPreviewMaterials();

	bResultValid = ResultMesh.IsValid();
}


void UCTFeatureEraserTool::GrowSelection()
{
	GrowShrinkWorkingSelection(true);
}

void UCTFeatureEraserTool::ShrinkSelection()
{
	GrowShrinkWorkingSelection(false);
}

void UCTFeatureEraserTool::GrowShrinkWorkingSelection(bool bGrow)
{
	if (!TargetMeshSO || WorkingSelection.Num() == 0) return;

	bool bChanged = false;
	TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh)
	{
		FMeshFaceSelection FaceSelection(&Mesh);
		for (int32 tid : WorkingSelection)
		{
			if (Mesh.IsTriangle(tid))
				FaceSelection.Select(tid);
		}

		// One-ring expand / contract, matching the mesh-selection tool's Grow/Shrink.
		if (bGrow)
			FaceSelection.ExpandToOneRingNeighbours();
		else
			FaceSelection.ContractBorderByOneRingNeighbours(1, true);

		// Automatic optimize pass (clip fins / fill ears / fill tiny holes) so the user always sees
		// a cleaned-up selection border after a grow/shrink — same operation as the selection tool's
		// "Optimize", but run implicitly here rather than as a separate user action.
		FaceSelection.LocalOptimize(true);

		TArray<int32> NewSelection = FaceSelection.AsArray();
		NewSelection.Sort();
		TArray<int32> Sorted = WorkingSelection;
		Sorted.Sort();
		if (NewSelection != Sorted)
		{
			WorkingSelection = MoveTemp(NewSelection);
			bChanged = true;
		}
	});

	if (bChanged)
		RecomputeResult(DebugGeometry);
}


void UCTFeatureEraserTool::UpdateIslandPreviewMaterials()
{
	if (!PreviewMesh) return;

	// Tear down any previous derived MID before rebuilding the material set.
	if (IslandPreviewMID)
	{
		UGSSceneSubsystem::Get()->DestroyDerivedMaterial(IslandPreviewMID);
		IslandPreviewMID = nullptr;
	}
	IslandPreviewTexture = nullptr;

	UGSMaterialSet* MatSet = TargetMeshSO ? TargetMeshSO->GetMaterialSet() : nullptr;

	TArray<UMaterialInterface*> PreviewMaterials;
	if (MatSet && MatSet->Materials.Num() > 0)
	{
		for (int k = 0; k < MatSet->Materials.Num(); ++k)
		{
			UGSMaterial* GSMat = MatSet->Materials[k];
			if (k == 0 && bHasResultBaseColor && GSMat != nullptr)
			{
				// Build a transient texture from the painted image and a derived MID that samples it.
				const int TexW = (int)ResultBaseColor.GetWidth();
				const int TexH = (int)ResultBaseColor.GetHeight();
				IslandPreviewTexture = UTexture2D::CreateTransient(TexW, TexH, PF_B8G8R8A8);
				if (IslandPreviewTexture)
				{
					IslandPreviewTexture->SRGB = 1;
					IslandPreviewTexture->Filter = TF_Default;
					IslandPreviewTexture->AddressX = TA_Wrap;
					IslandPreviewTexture->AddressY = TA_Wrap;
					IslandPreviewTexture->NeverStream = true;
					FTexture2DMipMap& Mip = IslandPreviewTexture->GetPlatformData()->Mips[0];
					void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
					FMemory::Memcpy(Data, ResultBaseColor.RawData.GetData(), (int64)TexW * TexH * sizeof(FColor));
					Mip.BulkData.Unlock();
					IslandPreviewTexture->UpdateResource();
				}
				IslandPreviewMID = UGSSceneSubsystem::Get()->CreateDerivedMaterial(GSMat);
				if (IslandPreviewMID && IslandPreviewTexture)
				{
					IslandPreviewMID->SetTextureParameterValue(TEXT("BaseColor"), IslandPreviewTexture);
				}
				PreviewMaterials.Add(IslandPreviewMID ? (UMaterialInterface*)IslandPreviewMID
					: UGSSceneSubsystem::Get()->CreateMaterialInstance(GSMat));
			}
			else
			{
				PreviewMaterials.Add(UGSSceneSubsystem::Get()->CreateMaterialInstance(GSMat));
			}
		}
	}
	if (PreviewMaterials.Num() == 0)
	{
		PreviewMaterials.Add(GS::GetDefaultMeshMaterial());
	}
	PreviewMesh->SetMaterials(PreviewMaterials);
}


void UCTFeatureEraserTool::RevealPreview()
{
	if (PreviewMesh) PreviewMesh->SetVisible(true);
	if (TargetMeshSO) TargetMeshSO->SetVisible(false);
}


void UCTFeatureEraserTool::RecompositeInfill()
{
	using namespace CTFeatureEraserLocals;

	const FCTInfillCompositeData& Data = InfillData;
	if (!Data.bValid) return;

	const int N    = Data.WorkingSize;
	const int OutW = Data.OutWidth;
	const int OutH = Data.OutHeight;
	if (N <= 0 || OutW <= 0 || OutH <= 0) return;
	if ((int)Data.ResultImage.GetWidth() != N || (int)Data.ResultImage.GetHeight() != N) return;

	const FColor* ResPixels = (const FColor*)Data.ResultImage.RawData.GetData();

	// Composite-only settings, read live so the bleed / tone-match update without re-generating.
	const bool bToneMatch   = Settings ? Settings->bToneMatchInfill : true;
	const int  BleedFalloff = Settings ? FMath::Clamp(Settings->TextureBleedDistance, 0, 128) : 0;

	// Tone match: the model (especially the mask-free Nano Banana edit) re-exposes and white-balances
	// the whole image, so its regenerated fill lands lighter/shifted vs. the original surrounding
	// texture we paste it against. Over the unchanged context pixels — what we sent (SourceImage) vs.
	// what came back (ResultImage) at the same N×N positions — measure each channel's mean and
	// standard deviation, then remap the fill so its per-channel mean and spread match the source:
	// out = (in - MeanRes) * (StdSrc/StdRes) + MeanSrc. Corrects exposure (mean) and contrast/
	// saturation (stddev), in linear space so it behaves like a photometric correction.
	bool   bToneReady = false;
	FVector3f MeanSrc(0, 0, 0), MeanRes(0, 0, 0), StdScale(1, 1, 1);
	if (bToneMatch && (int)Data.SourceImage.GetWidth() == N && (int)Data.SourceImage.GetHeight() == N
		&& Data.ContextCoverage.Num() == N * N)
	{
		const FColor* SrcPixels = (const FColor*)Data.SourceImage.RawData.GetData();
		double SumSrc[3]   = { 0,0,0 }, SumRes[3]   = { 0,0,0 };
		double SumSqSrc[3] = { 0,0,0 }, SumSqRes[3] = { 0,0,0 };
		int64 Count = 0;
		for (int i = 0; i < N * N; ++i)
		{
			if (!Data.ContextCoverage[i]) continue;
			const FLinearColor S(SrcPixels[i]);   // sRGB -> linear
			const FLinearColor R(ResPixels[i]);
			const double Sc[3] = { S.R, S.G, S.B };
			const double Rc[3] = { R.R, R.G, R.B };
			for (int c = 0; c < 3; ++c)
			{
				SumSrc[c]   += Sc[c];          SumRes[c]   += Rc[c];
				SumSqSrc[c] += Sc[c] * Sc[c];  SumSqRes[c] += Rc[c] * Rc[c];
			}
			++Count;
		}
		// Need a reasonable context sample for stable statistics; below that, leave the fill as-is.
		if (Count >= 256)
		{
			const double Inv = 1.0 / (double)Count;
			for (int c = 0; c < 3; ++c)
			{
				const double Ms = SumSrc[c] * Inv;
				const double Mr = SumRes[c] * Inv;
				const double Vs = FMath::Max(0.0, SumSqSrc[c] * Inv - Ms * Ms);
				const double Vr = FMath::Max(0.0, SumSqRes[c] * Inv - Mr * Mr);
				const double Ss = FMath::Sqrt(Vs);
				const double Sr = FMath::Sqrt(Vr);
				MeanSrc[c]  = (float)Ms;
				MeanRes[c]  = (float)Mr;
				// Guard the std ratio against a near-flat result channel, and clamp so an outlier
				// context patch can't blow the contrast up or crush it to a flat tone.
				StdScale[c] = (Sr > 1e-4) ? (float)FMath::Clamp(Ss / Sr, 0.25, 4.0) : 1.0f;
			}
			bToneReady = true;
		}
	}

	// Remap a sampled result color to the source's per-channel mean+spread (linear space), then
	// re-encode to sRGB: out = (in - MeanRes) * StdScale + MeanSrc. No-op when tone-match is off or
	// there weren't enough context pixels. Shared by the fill composite and the bleed below.
	auto ApplyTone = [&](FColor In) -> FColor
	{
		if (!bToneReady) return In;
		FLinearColor L(In);   // sRGB -> linear
		L.R = FMath::Clamp((L.R - MeanRes.X) * StdScale.X + MeanSrc.X, 0.0f, 1.0f);
		L.G = FMath::Clamp((L.G - MeanRes.Y) * StdScale.Y + MeanSrc.Y, 0.0f, 1.0f);
		L.B = FMath::Clamp((L.B - MeanRes.Z) * StdScale.Z + MeanSrc.Z, 0.0f, 1.0f);
		return L.ToFColor(true);   // linear -> sRGB
	};

	// Composite onto a copy of the base (original) texture.
	FImage OutImg;
	if (Data.BaseImage.GetWidth() == OutW && Data.BaseImage.GetHeight() == OutH)
	{
		Data.BaseImage.CopyTo(OutImg, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	}
	else
	{
		OutImg.Init(OutW, OutH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		TArrayView<FColor> Init((FColor*)OutImg.RawData.GetData(), OutW * OutH);
		for (FColor& C : Init) { C = FColor::White; }
	}
	FColor* OutPixels = (FColor*)OutImg.RawData.GetData();

	TArray<uint8> Written;
	Written.Init(0, OutW * OutH);

	// Coverage of every region triangle's interior (fill + kept context), used by the bleed gutter
	// pass below: a texel inside any of these triangles is real geometry and must never be overwritten
	// by gutter padding — only the empty texels surrounding the modified islands are.
	TArray<uint8> TriCovered;
	TriCovered.Init(0, OutW * OutH);

	for (const FCTFeatureEraserTriMap& Map : Data.FillTriMaps)
	{
		const FVector2d T0((double)Map.TexUV[0].X * OutW, (double)Map.TexUV[0].Y * OutH);
		const FVector2d T1((double)Map.TexUV[1].X * OutW, (double)Map.TexUV[1].Y * OutH);
		const FVector2d T2((double)Map.TexUV[2].X * OutW, (double)Map.TexUV[2].Y * OutH);

		RasterizeTriangle(T0, T1, T2, OutW, OutH, [&](int px, int py, const FVector3d& Bary)
		{
			const int idx = py * OutW + px;
			TriCovered[idx] = 1;
			const FVector2d SDPix =
				Bary.X * (FVector2d)Map.SDPix[0] +
				Bary.Y * (FVector2d)Map.SDPix[1] +
				Bary.Z * (FVector2d)Map.SDPix[2];
			const FVector2d SDuv(SDPix.X / (double)N, SDPix.Y / (double)N);
			FColor Sample;
			if (GS::SampleTextureBufferAtUV(ResPixels, N, N, SDuv, Sample))
			{
				OutPixels[idx] = ApplyTone(Sample);
				Written[idx] = 1;
			}
		});
	}

	// Fill any fringe gaps so the island has no unwritten holes at triangle/edge borders.
	DilateWritten(OutPixels, Written, OutW, OutH, FMath::Max(2, Data.MaskExpansion));

	// Bleed the generated result outward into the kept triangles near the fill. Each candidate kept
	// triangle (possibly in another UV island) is rasterized into its OWN texture region; for each
	// texel we look up its distance to the fill region in the working image and, when within the
	// falloff, blend the (tone-matched) generated result over the original texture with a smoothstep
	// weight that is 1 at the fill edge and 0 at BleedFalloff. This softens the seam between the new
	// island and the surrounding texture instead of leaving a hard edge — even across UV islands.
	if (BleedFalloff > 0 && Data.ContextTriMaps.Num() > 0 && Data.FillDistance.Num() == N * N)
	{
		const float InvFalloff = 1.0f / (float)BleedFalloff;

		// Texels actually modified by the bleed (the in-falloff ones), tagged with the context-triangle
		// that wrote them. These seed the gutter pass — only modified islands need their padding redone.
		TArray<TPair<int32, int32>> BleedModified;

		for (int32 ti = 0; ti < Data.ContextTriMaps.Num(); ++ti)
		{
			const FCTFeatureEraserTriMap& Map = Data.ContextTriMaps[ti];
			const FVector2d T0((double)Map.TexUV[0].X * OutW, (double)Map.TexUV[0].Y * OutH);
			const FVector2d T1((double)Map.TexUV[1].X * OutW, (double)Map.TexUV[1].Y * OutH);
			const FVector2d T2((double)Map.TexUV[2].X * OutW, (double)Map.TexUV[2].Y * OutH);

			RasterizeTriangle(T0, T1, T2, OutW, OutH, [&](int px, int py, const FVector3d& Bary)
			{
				const int idx = py * OutW + px;
				TriCovered[idx] = 1;   // mark every covered texel, regardless of falloff

				const FVector2d SDPix =
					Bary.X * (FVector2d)Map.SDPix[0] +
					Bary.Y * (FVector2d)Map.SDPix[1] +
					Bary.Z * (FVector2d)Map.SDPix[2];

				const int sx = FMath::Clamp((int)FMath::FloorToInt(SDPix.X), 0, N - 1);
				const int sy = FMath::Clamp((int)FMath::FloorToInt(SDPix.Y), 0, N - 1);
				const float Dist = Data.FillDistance[sy * N + sx];
				if (Dist >= (float)BleedFalloff) return;

				// Smoothstep falloff: full weight at the fill edge, fading to zero at BleedFalloff.
				const float t = 1.0f - Dist * InvFalloff;
				const float Alpha = t * t * (3.0f - 2.0f * t);

				const FVector2d SDuv(SDPix.X / (double)N, SDPix.Y / (double)N);
				FColor Sample;
				if (!GS::SampleTextureBufferAtUV(ResPixels, N, N, SDuv, Sample)) return;
				const FColor GenColor = ApplyTone(Sample);

				// Blend over whatever is currently in the texture (the original), in linear space.
				const FLinearColor Base(OutPixels[idx]);
				const FLinearColor Gen(GenColor);
				FLinearColor Out;
				Out.R = Base.R + (Gen.R - Base.R) * Alpha;
				Out.G = Base.G + (Gen.G - Base.G) * Alpha;
				Out.B = Base.B + (Gen.B - Base.B) * Alpha;
				Out.A = Base.A;   // leave the existing texture's alpha untouched
				OutPixels[idx] = Out.ToFColor(true);

				BleedModified.Add(TPair<int32, int32>(idx, ti));
			});
		}

		// Gutter fill. Modifying only the triangle interiors leaves the empty padding texels around
		// each island holding their stale original color, so bilinear sampling at an island edge lerps
		// the new interior against the old gutter and produces a visible seam. Grow a band of up to
		// GutterRadius texels outward from the modified texels — across only NON-covered (empty) texels
		// — and copy each band texel from the nearest point on the triangle that seeded it. This is the
		// classic edge-padding/gutter, but applied only to the islands the bleed actually changed.
		const int GutterRadius = FMath::Max(2, Data.MaskExpansion);
		if (BleedModified.Num() > 0 && GutterRadius > 0)
		{
			TMap<int32, int32> Gutter;   // band texel index -> seeding context-triangle index
			TArray<TPair<int32, int32>> Frontier = BleedModified;
			Gutter.Reserve(BleedModified.Num() * 4);

			for (int round = 0; round < GutterRadius && Frontier.Num() > 0; ++round)
			{
				TArray<TPair<int32, int32>> Next;
				for (const TPair<int32, int32>& F : Frontier)
				{
					const int idx = F.Key;
					const int ti = F.Value;
					const int x = idx % OutW;
					const int y = idx / OutW;
					for (int dy = -1; dy <= 1; ++dy)
					{
						const int ny = y + dy;
						if (ny < 0 || ny >= OutH) continue;
						for (int dx = -1; dx <= 1; ++dx)
						{
							if (dx == 0 && dy == 0) continue;
							const int nx = x + dx;
							if (nx < 0 || nx >= OutW) continue;
							const int nIdx = ny * OutW + nx;
							// Skip real geometry (any covered texel) and band texels already claimed.
							if (TriCovered[nIdx]) continue;
							if (Gutter.Contains(nIdx)) continue;
							Gutter.Add(nIdx, ti);
							Next.Add(TPair<int32, int32>(nIdx, ti));
						}
					}
				}
				Frontier = MoveTemp(Next);
			}

			for (const TPair<int32, int32>& G : Gutter)
			{
				const int idx = G.Key;
				const FCTFeatureEraserTriMap& Map = Data.ContextTriMaps[G.Value];
				const FVector2d A((double)Map.TexUV[0].X * OutW, (double)Map.TexUV[0].Y * OutH);
				const FVector2d B((double)Map.TexUV[1].X * OutW, (double)Map.TexUV[1].Y * OutH);
				const FVector2d C((double)Map.TexUV[2].X * OutW, (double)Map.TexUV[2].Y * OutH);

				const FVector2d P((double)(idx % OutW) + 0.5, (double)(idx / OutW) + 0.5);
				const FVector2d Q = ClosestPointOnTriangle2D(P, A, B, C);

				// Step from the silhouette point Q a little toward the centroid to land on a covered
				// (filled) interior texel, then copy its color out to the gutter texel.
				const FVector2d Cen((A.X + B.X + C.X) / 3.0, (A.Y + B.Y + C.Y) / 3.0);
				FVector2d Dir(Cen.X - Q.X, Cen.Y - Q.Y);
				const double DirLen = FMath::Sqrt(Dir.X * Dir.X + Dir.Y * Dir.Y);
				if (DirLen > 1e-6) { Dir.X /= DirLen; Dir.Y /= DirLen; }
				int SrcIdx = -1;
				for (int s = 1; s <= 4; ++s)
				{
					const FVector2d Sp(Q.X + Dir.X * 0.5 * s, Q.Y + Dir.Y * 0.5 * s);
					const int qx = FMath::Clamp((int)FMath::FloorToInt(Sp.X), 0, OutW - 1);
					const int qy = FMath::Clamp((int)FMath::FloorToInt(Sp.Y), 0, OutH - 1);
					const int cand = qy * OutW + qx;
					if (TriCovered[cand]) { SrcIdx = cand; break; }
				}
				if (SrcIdx < 0)
				{
					const int qx = FMath::Clamp((int)FMath::FloorToInt(Q.X), 0, OutW - 1);
					const int qy = FMath::Clamp((int)FMath::FloorToInt(Q.Y), 0, OutH - 1);
					SrcIdx = qy * OutW + qx;
				}
				OutPixels[idx] = OutPixels[SrcIdx];
			}
		}
	}

	CTFeatureEraserLocals::DebugSaveImage(OutImg, TEXT("feature_eraser_output.png"));

	ResultBaseColor = MoveTemp(OutImg);
	bHasResultBaseColor = true;
	UpdateIslandPreviewMaterials();
}


void UCTFeatureEraserTool::RefreshExpMapPreview()
{
	if (!ExpMapPreviewMesh) return;

	const bool bShow = Settings && Settings->bShowExpMapPreview
		&& ExpMapVisMesh.IsValid() && ExpMapVisMesh->TriangleCount() > 0;

	if (bShow)
	{
		ExpMapPreviewMesh->UpdatePreview(ExpMapVisMesh.Get());
		if (ExpMapCheckerMaterial)
		{
			ExpMapPreviewMesh->SetMaterial(ExpMapCheckerMaterial);
		}
	}
	ExpMapPreviewMesh->SetVisible(bShow);
}


void UCTFeatureEraserTool::GenerateInfill()
{
	using namespace CTFeatureEraserLocals;

	if (bSDInfillInFlight) return;
	if (!ResultMesh.IsValid() || ResultFillTris.Num() == 0)
	{
		GetToolManager()->DisplayMessage(
			LOCTEXT("NoFill", "No hole-fill region is available to infill."), EToolMessageLevel::UserWarning);
		return;
	}

	// Resolve the chosen backend up front so we can fail fast with a clear message. SD2/Flux run
	// locally through UStableDiffusionCppSubsystem; Qwen routes to the remote UFalAISubsystem,
	// which needs an API key configured in app settings.
	const bool bUseFalInpaint = (Settings->InfillModel == ECTFeatureEraserInfillModel::FalQwen
		|| Settings->InfillModel == ECTFeatureEraserInfillModel::FalBria
		|| Settings->InfillModel == ECTFeatureEraserInfillModel::FalFluxProFill);
	const bool bUseFalEdit    = (Settings->InfillModel == ECTFeatureEraserInfillModel::FalNanoBanana);
	const bool bUseFal = bUseFalInpaint || bUseFalEdit;
	// Local FLUX.2 Klein is a mask-free image edit (run through SD->RequestImgEdit), not an inpaint.
	// It shares the Nano Banana orange-paint / fixed-prompt path; the only difference is the backend.
	const bool bUseLocalEdit  = (Settings->InfillModel == ECTFeatureEraserInfillModel::LocalKlein);
	// Mask-free edit paths (Nano Banana 2, local Klein): paint the fill region orange + use the fixed
	// erase prompt instead of sending a mask.
	const bool bUseEdit = bUseFalEdit || bUseLocalEdit;
	UStableDiffusionCppSubsystem* SD = nullptr;
	UFalAISubsystem* Fal = nullptr;
	if (bUseFal)
	{
		Fal = UFalAISubsystem::Get();
		if (!Fal)
		{
			UE_LOG(LogTemp, Error, TEXT("CTFeatureEraserTool: FalAI subsystem unavailable"));
			return;
		}
		if (!Fal->HasAPIKey())
		{
			GetToolManager()->DisplayMessage(
				LOCTEXT("FalNoKey", "Fal.ai API key not configured. Set it in app settings before using the Qwen infill source."),
				EToolMessageLevel::UserWarning);
			return;
		}
	}
	else
	{
		SD = UStableDiffusionCppSubsystem::Get();
		if (!SD)
		{
			UE_LOG(LogTemp, Error, TEXT("CTFeatureEraserTool: StableDiffusionCpp subsystem unavailable"));
			return;
		}
	}

	FDynamicMesh3& M = *ResultMesh;
	if (M.HasAttributes() == false) return;
	FDynamicMeshUVOverlay* UVOverlay = M.Attributes()->PrimaryUV();
	if (UVOverlay == nullptr) return;

	// Working resolution N of the square source/mask we build below. For local SD this is the
	// model's native size (SD2/Flux Fill: 512; Klein edit: 1024); the Fal paths (Qwen inpaint, Nano
	// Banana 2 edit) produce output that follows the input image, so we pick a fixed 1024 working
	// square. Per-model SD sampling parameters (steps, CFG, sampler, distilled-guidance) are applied
	// inside the SD worker when left at their sentinels.
	ESDModel Model = ESDModel::SD2Inpaint;
	int N = 1024;
	if (!bUseFal)
	{
		switch (Settings->InfillModel)
		{
			case ECTFeatureEraserInfillModel::Flux:       Model = ESDModel::FluxFillDev; break;
			case ECTFeatureEraserInfillModel::LocalKlein: Model = ESDModel::FluxKlein4B; break;
			default:                                      Model = ESDModel::SD2Inpaint;  break;
		}
		const FSDModelCapabilities Caps = UStableDiffusionCppSubsystem::GetModelCapabilities(Model);
		N = (Caps.DefaultSize > 0) ? Caps.DefaultSize : 512;
	}

	// (a) Geodesic center of the fill region, and its geodesic radius R. Estimated on a submesh
	//     of just the fill triangles so the center lands inside the patch.
	FDynamicSubmesh3 FillSub(&M, ResultFillTris, (int)EMeshComponents::None, false);
	FDynamicMesh3& FillMesh = FillSub.GetSubmesh();
	FMeshNormals::QuickComputeVertexNormals(FillMesh);

	FFrame3d CenterFrame;
	int32 SubCenterVID = FDynamicMesh3::InvalidID;
	if (!FDynamicMeshUVEditor::EstimateGeodesicCenterFrameVertex(FillMesh, CenterFrame, SubCenterVID, true)
		|| !FillMesh.IsVertex(SubCenterVID))
	{
		GetToolManager()->DisplayMessage(
			LOCTEXT("NoCenter", "Could not find the geodesic center of the fill region."), EToolMessageLevel::UserWarning);
		return;
	}

	double R = 0.0;
	{
		TMeshLocalParam<FDynamicMesh3> FillParam(&FillMesh);
		FillParam.ParamMode = ELocalParamTypes::ExponentialMapUpwindAvg;
		FillParam.ComputeToMaxDistance(SubCenterVID, CenterFrame, TNumericLimits<float>::Max());
		R = FillParam.GetMaxUVDistance();
	}
	if (!(R > 0.0))
	{
		GetToolManager()->DisplayMessage(
			LOCTEXT("DegenFill", "Fill region is degenerate; cannot build an infill parameterization."), EToolMessageLevel::UserWarning);
		return;
	}

	// CenterFrame's origin is the submesh center vertex position, which is identical to its
	// base-mesh position — so the frame is valid as the seed frame on the full mesh too.
	const int32 CenterVID = FillSub.MapVertexToBaseMesh(SubCenterVID);

	// (b) Region exponential map on the full mesh, out to ContextRadiusScale * R. This pulls in
	//     the surrounding kept geometry (and its real texture) as context for the inpaint.
	const double Rho = FMath::Max(1.25, (double)Settings->ContextRadiusScale) * R;
	TMeshLocalParam<FDynamicMesh3> Region(&M);
	Region.ParamMode = ELocalParamTypes::ExponentialMapUpwindAvg;
	Region.bEnableExternalNormals = true;
	Region.ExternalNormalFunc = [&M](int32 vid) { return FMeshNormals::ComputeVertexNormal(M, vid); };
	Region.ComputeToMaxDistance(CenterVID, CenterFrame, Rho);

	// (c) Map expmap UV -> pixel of the NxN image whose extent is the square inscribed in the
	//     geodesic disc of radius Rho (inscribed-square half-side = Rho / sqrt(2)).
	const double SquareHalf = Rho / UE_DOUBLE_SQRT_2;
	auto ExpToPixel = [SquareHalf, N](const FVector2d& E) -> FVector2d
	{
		return FVector2d((E.X / SquareHalf * 0.5 + 0.5) * N, (E.Y / SquareHalf * 0.5 + 0.5) * N);
	};

	// Original existing texture (slot 0 BaseColor) to sample the surrounding context from. This is
	// untouched by RecomputeResult (which only paints a copy), so it still holds the input texture.
	UGSMaterialSet* MatSet = TargetMeshSO->GetMaterialSet();
	UGSMaterial* Slot0Mat = (MatSet && MatSet->Materials.Num() > 0) ? MatSet->Materials[0] : nullptr;
	FImage ExistingImg;
	bool bHaveExisting = false;
	if (Slot0Mat && Slot0Mat->BaseColor.GetWidth() > 0 && Slot0Mat->BaseColor.GetHeight() > 0)
	{
		Slot0Mat->BaseColor.CopyTo(ExistingImg, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		bHaveExisting = true;
	}
	const FColor* ExPixels = bHaveExisting ? (const FColor*)ExistingImg.RawData.GetData() : nullptr;
	const int ExW = bHaveExisting ? (int)ExistingImg.GetWidth() : 0;
	const int ExH = bHaveExisting ? (int)ExistingImg.GetHeight() : 0;

	// (d) Build the inpaint source image + mask by rasterizing the region triangles. Kept tris
	//     sample the existing texture; fill tris are blacked out and marked white in the mask.
	FImage SourceImg, MaskImg;
	SourceImg.Init(N, N, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	MaskImg.Init(N, N, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	FColor* Src = (FColor*)SourceImg.RawData.GetData();
	FColor* Msk = (FColor*)MaskImg.RawData.GetData();
	for (int i = 0; i < N * N; ++i) { Src[i] = FColor::Black; Msk[i] = FColor::Black; }

	// Marks pixels that hold genuine surrounding-texture context (a kept triangle sampled the
	// existing texture into Src). Used after the request returns to measure the model's exposure
	// shift over the unchanged context — fill and bare-background pixels are left at 0 and excluded.
	TArray<uint8> ContextCoverage;
	ContextCoverage.Init(0, N * N);

	// Coverage of the (un-expanded) fill region in the working image, used as the zero-distance set
	// for the bleed distance field below — so the generated result fades out from the true hole edge.
	TArray<uint8> FillCoverage;
	FillCoverage.Init(0, N * N);

	const TSet<int> FillSet(ResultFillTris);

	// Correspondence per fill triangle, captured for the async composite: the new-island UV (in
	// [0,1] texture space) and the region-expmap pixel position, both per triangle corner in the
	// same vertex order — so a shared barycentric maps texture pixels back to the SD result.
	TArray<FCTFeatureEraserTriMap> FillTriMaps;
	FillTriMaps.Reserve(ResultFillTris.Num());

	// Same correspondence, but for the KEPT (non-fill) triangles that have real UVs: their existing
	// UV island location and their region-expmap pixel position. Used by the composite to blend the
	// generated result outward into their own texture region (bleed); the per-texel falloff decides
	// which actually contribute, so this holds every kept triangle in the region.
	TArray<FCTFeatureEraserTriMap> AllContextTris;

	for (int tid : M.TriangleIndicesItr())
	{
		const FIndex3i Tri = M.GetTriangle(tid);
		if (!Region.HasUV(Tri.A) || !Region.HasUV(Tri.B) || !Region.HasUV(Tri.C)) continue;

		const FVector2d Pa = ExpToPixel(Region.GetUV(Tri.A));
		const FVector2d Pb = ExpToPixel(Region.GetUV(Tri.B));
		const FVector2d Pc = ExpToPixel(Region.GetUV(Tri.C));

		const bool bFill = FillSet.Contains(tid);
		const bool bHasUVTri = UVOverlay->IsSetTriangle(tid);
		FIndex3i UVTri(IndexConstants::InvalidID, IndexConstants::InvalidID, IndexConstants::InvalidID);
		if (bHasUVTri) UVTri = UVOverlay->GetTriangle(tid);

		RasterizeTriangle(Pa, Pb, Pc, N, N, [&](int px, int py, const FVector3d& Bary)
		{
			const int idx = py * N + px;
			if (bFill)
			{
				Src[idx] = FColor::Black;
				Msk[idx] = FColor::White;
				FillCoverage[idx] = 1;
			}
			else if (bHasUVTri && bHaveExisting)
			{
				const FVector2d U =
					Bary.X * (FVector2d)UVOverlay->GetElement(UVTri.A) +
					Bary.Y * (FVector2d)UVOverlay->GetElement(UVTri.B) +
					Bary.Z * (FVector2d)UVOverlay->GetElement(UVTri.C);
				FColor Sample;
				if (GS::SampleTextureBufferAtUV(ExPixels, ExW, ExH, U, Sample))
				{
					Src[idx] = Sample;
					ContextCoverage[idx] = 1;
				}
			}
		});

		if (bHasUVTri)
		{
			FCTFeatureEraserTriMap Map;
			Map.TexUV[0] = UVOverlay->GetElement(UVTri.A);
			Map.TexUV[1] = UVOverlay->GetElement(UVTri.B);
			Map.TexUV[2] = UVOverlay->GetElement(UVTri.C);
			Map.SDPix[0] = (FVector2f)Pa;
			Map.SDPix[1] = (FVector2f)Pb;
			Map.SDPix[2] = (FVector2f)Pc;
			if (bFill)
			{
				FillTriMaps.Add(Map);
			}
			else if (bHaveExisting)
			{
				// Kept triangle with real UVs, inside the region: a bleed candidate.
				AllContextTris.Add(Map);
			}
		}
	}

	// Build the expmap-patch visualization mesh: the region triangles carrying their exponential-map
	// UVs (normalized to the same [0,1] inpaint square the source image uses). Rendered with a
	// checkerboard material when the panel toggle is on, so the parameterization distortion is visible.
	// Vertices are pushed slightly along their normals so the checker sits just above the result mesh
	// surface rather than z-fighting it.
	{
		TSharedPtr<FDynamicMesh3> Vis = MakeShared<FDynamicMesh3>();
		Vis->EnableAttributes();
		FDynamicMeshUVOverlay* VisUV = Vis->Attributes()->PrimaryUV();
		const double OffsetDist = M.GetBounds().MaxDim() * 0.0015;
		TMap<int32, int32> VtxMap;    // base vid -> vis vid
		TMap<int32, int32> ElemMap;   // base vid -> vis UV element id
		for (int tid : M.TriangleIndicesItr())
		{
			const FIndex3i Tri = M.GetTriangle(tid);
			if (!Region.HasUV(Tri.A) || !Region.HasUV(Tri.B) || !Region.HasUV(Tri.C)) continue;

			FIndex3i VisTri, UVTriIdx;
			for (int j = 0; j < 3; ++j)
			{
				const int32 bv = Tri[j];
				if (int32* FoundV = VtxMap.Find(bv))
				{
					VisTri[j] = *FoundV;
				}
				else
				{
					const FVector3d Nrm = FMeshNormals::ComputeVertexNormal(M, bv);
					const int32 nv = Vis->AppendVertex(M.GetVertex(bv) + OffsetDist * Nrm);
					VtxMap.Add(bv, nv);
					VisTri[j] = nv;
				}
				if (int32* FoundE = ElemMap.Find(bv))
				{
					UVTriIdx[j] = *FoundE;
				}
				else
				{
					const FVector2d E = Region.GetUV(bv);
					const FVector2f UV((float)(E.X / SquareHalf * 0.5 + 0.5), (float)(E.Y / SquareHalf * 0.5 + 0.5));
					const int32 el = VisUV->AppendElement(UV);
					ElemMap.Add(bv, el);
					UVTriIdx[j] = el;
				}
			}
			const int32 vtid = Vis->AppendTriangle(VisTri);
			if (vtid >= 0)
			{
				VisUV->SetTriangle(vtid, UVTriIdx);
			}
		}
		// Populate the normal overlay so the checker shades correctly (EnableAttributes leaves it empty).
		if (Vis->TriangleCount() > 0 && Vis->Attributes()->PrimaryNormals() != nullptr)
		{
			FMeshNormals::InitializeOverlayToPerVertexNormals(Vis->Attributes()->PrimaryNormals(), false);
		}
		ExpMapVisMesh = (Vis->TriangleCount() > 0) ? Vis : nullptr;
		RefreshExpMapPreview();
	}

	if (FillTriMaps.Num() == 0)
	{
		GetToolManager()->DisplayMessage(
			LOCTEXT("NoIslandUVs", "Fill region has no UVs to infill into."), EToolMessageLevel::UserWarning);
		return;
	}

	// Slightly expand the masked (repaint) region so the generated fill blends into the context.
	{
		const int Expand = FMath::Clamp(Settings->MaskExpansion, 0, 32);
		for (int Iter = 0; Iter < Expand; ++Iter)
		{
			TArray<uint8> Prev; Prev.SetNumUninitialized(N * N);
			for (int i = 0; i < N * N; ++i) Prev[i] = (Msk[i].R > 127) ? 1 : 0;
			for (int y = 0; y < N; ++y)
			{
				for (int x = 0; x < N; ++x)
				{
					const int idx = y * N + x;
					if (Prev[idx]) continue;
					const bool bNbr =
						(x > 0     && Prev[idx - 1]) || (x < N - 1 && Prev[idx + 1]) ||
						(y > 0     && Prev[idx - N]) || (y < N - 1 && Prev[idx + N]);
					if (bNbr) Msk[idx] = FColor::White;
				}
			}
		}
	}

	// Mask-free edit (Nano Banana 2, local Klein): no mask is sent. Instead, paint the (expanded)
	// masked region orange directly into the source image. The fixed NanoBananaErasePrompt then asks
	// the model to erase the orange area, inpainting it from the surrounding context that fills the
	// rest of the square. We reuse Msk purely as the orange-region stencil here; it is not sent.
	if (bUseEdit)
	{
		for (int i = 0; i < N * N; ++i)
		{
			if (Msk[i].R > 127) Src[i] = OrangeFillColor;
		}
	}

	// Drop the (expanded) fill region from the context mask — those pixels were blacked/oranged out
	// and aren't real surrounding texture, so they must not skew the tone-match measurement.
	for (int i = 0; i < N * N; ++i)
	{
		if (Msk[i].R > 127) ContextCoverage[i] = 0;
	}

	// (e) Dispatch the masked inpaint. The composite of the result happens on the game thread in
	//     the callback. Capture the per-fill-tri correspondence + the base texture by value.
	const int OutW = bHaveExisting ? ExW : 512;
	const int OutH = bHaveExisting ? ExH : 512;

	// Debug: dump the exact images handed to the inpaint request.
	DebugSaveImage(SourceImg, TEXT("feature_eraser_source.png"));
	DebugSaveImage(MaskImg,   TEXT("feature_eraser_mask.png"));

	bSDInfillInFlight = true;
	GetToolManager()->DisplayMessage(
		LOCTEXT("InfillRunning", "Generating infill..."), EToolMessageLevel::UserNotification);

	TWeakObjectPtr<UCTFeatureEraserTool> SelfWeak(this);
	FImage BaseImg = bHaveExisting ? ExistingImg : FImage();
	const int Expand = FMath::Clamp(Settings->MaskExpansion, 0, 32);

	// Distance field over the fill region, used by the outward bleed during compositing. It only
	// depends on the fixed fill mask, so compute it now and cache it — the bleed can then be applied
	// at any distance without re-generating. Left empty when there's no surrounding texture or no
	// kept triangles to bleed into.
	TArray<float> FillDist;
	if (bHaveExisting && AllContextTris.Num() > 0)
	{
		ComputeDistanceField(FillCoverage, N, N, FillDist);
	}

	// Result handler — identical for both backends; each delivers an FImage on the game thread. It
	// only resizes the result and caches the fixed composite inputs; RecompositeInfill() then builds
	// the texture (and can be re-run later when the bleed / tone-match settings change).
	auto OnInfillComplete =
		[SelfWeak, FillTriMaps, AllContextTris, FillDist, BaseImg, SourceImg, ContextCoverage,
		 OutW, OutH, N, Expand](bool bSuccess, const FImage& Result)
	{
		UCTFeatureEraserTool* Self = SelfWeak.Get();
		if (!Self) return;
		Self->bSDInfillInFlight = false;

		if (!bSuccess || Result.GetWidth() <= 0 || Result.GetHeight() <= 0)
		{
			UE_LOG(LogTemp, Error, TEXT("CTFeatureEraserTool: inpaint request failed"));
			if (Self->GetToolManager())
			{
				Self->GetToolManager()->DisplayMessage(
					LOCTEXT("InfillFailed", "Infill generation failed."), EToolMessageLevel::UserWarning);
			}
			// Reveal the edited result anyway (deferred mode keeps it hidden until now) so the tool
			// doesn't stay stuck showing the unedited original mesh after a failed generation.
			Self->RevealPreview();
			return;
		}

		// Result as a sampleable BGRA8 buffer (resize to NxN so the working-image coords line up).
		FImage ResultBGRA;
		FImageCore::ResizeImageAllocDest(Result, ResultBGRA, N, N, ERawImageFormat::BGRA8, EGammaSpace::sRGB);

		// Debug: dump the raw model output (as returned) and the resized BGRA buffer we sample.
		CTFeatureEraserLocals::DebugSaveImage(Result,     TEXT("feature_eraser_sd_raw.png"));
		CTFeatureEraserLocals::DebugSaveImage(ResultBGRA, TEXT("feature_eraser_sd_result.png"));

		// Cache the fixed composite inputs, then build the texture from them. Re-compositing later
		// (when the bleed distance / tone-match toggle changes) reuses exactly this cached data, so
		// the visible result updates live without another generation request.
		FCTInfillCompositeData& Data = Self->InfillData;
		Data.ResultImage     = MoveTemp(ResultBGRA);
		Data.BaseImage       = BaseImg;
		Data.SourceImage     = SourceImg;
		Data.ContextCoverage = ContextCoverage;
		Data.FillTriMaps     = FillTriMaps;
		Data.ContextTriMaps  = AllContextTris;
		Data.FillDistance    = FillDist;
		Data.WorkingSize     = N;
		Data.OutWidth        = OutW;
		Data.OutHeight       = OutH;
		Data.MaskExpansion   = Expand;
		Data.bValid          = true;

		Self->RecompositeInfill();

		// First result is in: in deferred mode this swaps the finished preview in for the original
		// mesh, so the geometry change and generated texture appear together (no orange, no
		// intermediate). Harmless if the preview is already visible.
		Self->RevealPreview();

		if (Self->GetToolManager())
		{
			Self->GetToolManager()->DisplayMessage(
				LOCTEXT("InfillDone", "Infill generated."), EToolMessageLevel::UserNotification);
		}
	};

	if (bUseFalEdit)
	{
		// Nano Banana 2 image-edit: no mask. The fill region was painted orange into SourceImg
		// above; a fixed prompt asks the model to erase it. The source is a 1:1 square, so the
		// edit endpoint's output aspect derives to 1:1 and the composite resizes it to N×N anyway.
		FFalAIImgEditOptions Options;
		Options.Model = EFalAIModel::NanoBanana2Edit;
		Options.Width = N;
		Options.Height = N;
		Fal->RequestImgEdit(NanoBananaErasePrompt, SourceImg, Options, MoveTemp(OnInfillComplete));
	}
	else if (bUseFalInpaint)
	{
		// Masked inpaint via Fal (source + white-on-black mask): output dimensions follow the source
		// image (the N×N square we built). Map the tool's selection to the matching Fal endpoint;
		// per-model body fields (strength / guidance_scale / steps / negative_prompt) are gated
		// inside the subsystem, and any left at sentinels fall back to the server defaults.
		FFalAIInpaintOptions Options;
		switch (Settings->InfillModel)
		{
			case ECTFeatureEraserInfillModel::FalBria:        Options.Model = EFalAIModel::BriaGenFill;        break;
			case ECTFeatureEraserInfillModel::FalFluxProFill: Options.Model = EFalAIModel::FluxProV1Fill;      break;
			default:                                          Options.Model = EFalAIModel::QwenImageEditInpaint; break;
		}
		Fal->RequestInpaint(Settings->PromptText, SourceImg, MaskImg, Options, MoveTemp(OnInfillComplete));
	}
	else if (bUseLocalEdit)
	{
		// Local FLUX.2 Klein image-edit: no mask. Like Nano Banana, the fill region was painted orange
		// into SourceImg above and the fixed erase prompt asks the model to fill it from context. The
		// source is a 1:1 square; Steps / CfgScale left at 0 → the worker applies the model defaults.
		FSDImgEditOptions Options;
		Options.Model = ESDModel::FluxKlein4B;
		Options.Width = N;
		Options.Height = N;
		Options.bLowVRAM = UStableDiffusionCppSubsystem::RecommendLowVRAMFor(ESDModel::FluxKlein4B);
		SD->RequestImgEdit(NanoBananaErasePrompt, SourceImg, Options, MoveTemp(OnInfillComplete));
	}
	else
	{
		FSDInpaintOptions Options;
		Options.Model = Model;
		Options.Width = N;
		Options.Height = N;
		Options.bLowVRAM = UStableDiffusionCppSubsystem::RecommendLowVRAMFor(Model);
		// Steps / CfgScale left at 0 → the worker applies the per-model defaults (SD2: 25 steps,
		// CFG 7.5, Euler-A; Flux Fill: 20 steps, distilled-guidance 30, Euler).
		SD->RequestInpaint(Settings->PromptText, SourceImg, MaskImg, Options, MoveTemp(OnInfillComplete));
	}
}


void UCTFeatureEraserTool::OnTick(float DeltaTime)
{
}


void UCTFeatureEraserTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	if (!CTFeatureEraserLocals::bEnableDebugGeometry) return;
	if (DebugGeometry.Lines.Num() == 0) return;

	FToolDataVisualizer Visualizer;
	Visualizer.BeginFrame(RenderAPI);

	// DebugGeometry points are in the target mesh's local space; push the SO transform so they line
	// up with the preview mesh (which uses the same transform).
	const bool bHasTransform = (TargetMeshSO != nullptr);
	if (bHasTransform)
		Visualizer.PushTransform(TargetMeshSO->GetTransform());

	DebugGeometry.Draw(Visualizer);

	if (bHasTransform)
		Visualizer.PopTransform();

	Visualizer.EndFrame();
}


void UCTFeatureEraserTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
}


void UCTFeatureEraserTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings)
	{
		Settings->SaveProperties(this);
	}

	if (ShutdownType == EToolShutdownType::Accept && bResultValid && TargetMeshSO && ResultMesh.IsValid())
	{
		GS::BeginChanges(LOCTEXT("FeatureErase", "Feature Eraser"));

		// Erasing features deletes triangles/vertices, leaving gaps in the mesh
		// index space. Compact before committing so the result has dense indices.
		ResultMesh->CompactInPlace();

		// Clear the active selection (the selected triangles no longer exist).
		if (TargetMeshSO->HasCurrentElementSelection())
		{
			TUniquePtr<FToolCommandChange> SelectionChange = TargetMeshSO->ClearCurrentElementSelection();
			if (SelectionChange.IsValid())
			{
				GS::AddChange(TargetMeshSO, MoveTemp(SelectionChange), LOCTEXT("ClearSelection", "Clear Selection"), false);
			}
		}

		// Commit the new geometry + UVs.
		TargetMeshSO->EditMesh([&](FDynamicMesh3& EditMesh)
		{
			TSharedPtr<FDynamicMesh3> Before = MakeShared<FDynamicMesh3>(EditMesh);
			TSharedPtr<FDynamicMesh3> After = MakeShared<FDynamicMesh3>(*ResultMesh);
			EditMesh = *ResultMesh;

			UDynamicMeshComponent* TargetObj = TargetMeshSO->GetMeshComponent();
			TUniquePtr<FMeshReplacementChange> Change = MakeUnique<FMeshReplacementChange>(Before, After);
			GS::AddChange(TargetObj, MoveTemp(Change), LOCTEXT("FeatureErase", "Feature Eraser"), true);
		});

		// Commit the painted texture into material slot 0's BaseColor.
		UGSMaterialSet* MatSet = TargetMeshSO->GetMaterialSet();
		UGSMaterial* Slot0Mat = (MatSet && MatSet->Materials.Num() > 0) ? MatSet->Materials[0] : nullptr;
		if (Slot0Mat != nullptr && bHasResultBaseColor)
		{
			FImage Before = MoveTemp(Slot0Mat->BaseColor);
			Slot0Mat->BaseColor = ResultBaseColor;
			UGSSceneSubsystem::Get()->RefreshMaterialInstance(Slot0Mat);

			TUniquePtr<FCTFeatureEraser_BaseColorChange> TexChange = MakeUnique<FCTFeatureEraser_BaseColorChange>();
			TexChange->Before = MoveTemp(Before);
			TexChange->After = ResultBaseColor;
			GS::AddChange(Slot0Mat, MoveTemp(TexChange), LOCTEXT("PaintIsland", "Paint Island"), true);
		}

		GS::EndChanges();
	}

	if (IslandPreviewMID)
	{
		UGSSceneSubsystem::Get()->DestroyDerivedMaterial(IslandPreviewMID);
		IslandPreviewMID = nullptr;
	}
	IslandPreviewTexture = nullptr;

	if (PreviewMesh)
	{
		PreviewMesh->Disconnect();
		PreviewMesh = nullptr;
	}

	if (ExpMapPreviewMesh)
	{
		ExpMapPreviewMesh->Disconnect();
		ExpMapPreviewMesh = nullptr;
	}
	ExpMapVisMesh.Reset();

	if (TargetMeshSO)
	{
		TargetMeshSO->SetVisible(true);
	}

	ResultMesh.Reset();

	UInteractiveTool::Shutdown(ShutdownType);
}

#undef LOCTEXT_NAMESPACE
