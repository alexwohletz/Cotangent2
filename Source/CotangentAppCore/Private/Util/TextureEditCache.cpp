#include "Util/TextureEditCache.h"

#include "Tools/CTRuntimeBaseTextureEditTool.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Selections/MeshConnectedComponents.h"

#include "Mesh/MeshTopology.h"
#include "Mesh/TriangleMesh2.h"
#include "Grid/GSSubGridMask2.h"


using namespace UE::Geometry;
using namespace GS;


FTextureEditCache::FTextureEditCache() = default;
FTextureEditCache::~FTextureEditCache() = default;


int FCTTexturePaintSurfaceCache::Initialize(const FDynamicMesh3* MeshIn, FVector2i ImageSize, int UVLayerIndex, int FilterMaterialID)
{
	Mesh = MeshIn;

	const FDynamicMeshUVOverlay* UVLayer = Mesh->Attributes()->GetUVLayer(UVLayerIndex);
	if (UVLayer->ElementCount() == 0)
		return -2;
	if (UVLayer->IsCompact() == false)
		return -3;
	if (Mesh->IsCompact() == false)
		return -4;

	const FDynamicMeshMaterialAttribute* MaterialIDs = Mesh->Attributes()->GetMaterialID();
	auto IsTriIncluded = [&](int tid) -> bool {
		if (UVLayer->IsSetTriangle(tid) == false)
			return false;
		if (FilterMaterialID < 0 || MaterialIDs == nullptr)
			return true;
		return MaterialIDs->GetValue(tid) == FilterMaterialID;
	};

	// build UV-space mesh
	GS::GeneralTriMesh2d UVMeshBld;
	UVMeshBld.AddVertexColor4f();
	MeshColor4fEditor ColorEd = UVMeshBld.Attributes.EditVertexColor4f();
	UVMeshBld.ReserveNewVertexIDs(UVLayer->MaxElementID());
	for (int32 elemid : UVLayer->ElementIndicesItr()) {
		int newid = UVMeshBld.AddPosition((Vector2d)UVLayer->GetElement(elemid));
		check(newid == elemid);
		ColorEd.SetColor(newid, Vector4f::One());
	}
	UVMeshBld.SetNumTriangleIDs(Mesh->MaxTriangleID());
	UVMeshBld.AddTriangleMaterial();
	MeshTriMaterialEditor MatEd = UVMeshBld.Attributes.EditTriMaterial();
	for (int tid : Mesh->TriangleIndicesItr()) {
		bool bIsValidTri = IsTriIncluded(tid);
		if (bIsValidTri)
			UVMeshBld.Triangles.SetTriangle(tid, (Index3i)UVLayer->GetTriangle(tid), Mesh->GetTriangleGroup(tid));
		else
			UVMeshBld.SetTriangle(tid, Index3i::NegOne());

		int MaterialID = (MaterialIDs) ? MaterialIDs->GetValue(tid) : -1;
		MatEd.SetMaterial(tid, MaterialID);
	}
	GS::ConstMeshView2d UVMeshf = UVMeshBld.GetMeshView();

	GS::MeshTopology UVTopo;
	UVTopo.Build(UVMeshf.GetNumVertexIDs(),
		[&](int vid) { return UVMeshf.IsValidVertexID(vid); },
		UVMeshf.GetNumTriangleIDs(),
		[&](int tid, GS::Index3i& TriV) {
			if (UVMeshf.IsValidTriangleID(tid) == false) return false;
			TriV = UVLayer->GetTriangle(tid);
			return (TriV.A >= 0 && TriV.B >= 0 && TriV.C >= 0);
		}
	);

	FMeshConnectedComponents UVIslandComponents(Mesh);
	UVIslandComponents.FindConnectedTriangles([&](int32 t0, int32 t1) {
		return UVTopo.AreTrisConnected(t0, t1);
	});
	TriUVIslandIndex.SetNum(Mesh->MaxTriangleID());
	int IslandID = 1;
	for (auto& Component : UVIslandComponents.Components) {
		for (int tid : Component.Indices)
			TriUVIslandIndex[tid] = IslandID;
		IslandID++;
	}

	Sampling.Build(UVMeshf, ImageSize.X, ImageSize.Y,
		[&](int TriangleID, Vector3d BaryCoords) {
			return (Vector3d)Mesh->GetTriBaryPoint(TriangleID, BaryCoords.X, BaryCoords.Y, BaryCoords.Z);
		});
	int NumSamples = Sampling.NumSamples();

	for (int k = 0; k < NumSamples; ++k)
		Sampling[k].UVIsland = TriUVIslandIndex[Sampling[k].TriangleID];

	double MaxDim = Sampling.SampleBounds.Diagonal().AbsMax();
	Octree.ConfigureFromPointCountEstimate(MaxDim, NumSamples);
	Octree.ParallelInsertDensePointSet(NumSamples, [&](int i) { return Sampling[i].SurfacePos; });

	return 0;
}


void FCTTexturePaintSurfaceCache::ProcessTexelsInRadius(Vector3d Center, double Radius,
	TFunctionRef<void(int PointIndex, const GS::TexelPoint3d& Point)> ProcessPointFunc,
	TArray<int32>& TmpQueryBuffer,
	TArray<const FSparsePointOctreeCell*>& TmpOctreeQueryCache) const
{
	FAxisAlignedBox3d Bounds(Center, Radius);
	TmpQueryBuffer.Reset();
	Octree.ParallelRangeQuery(Bounds, [&](int idx) {
		return DistanceSquared(Sampling[idx].SurfacePos, Center) < Radius * Radius;
	}, TmpQueryBuffer, &TmpOctreeQueryCache);

	int N = TmpQueryBuffer.Num();
	for (int i = 0; i < N; ++i) {
		int idx = TmpQueryBuffer[i];
		ProcessPointFunc(idx, Sampling[idx]);
	}
}


int FTextureEditCache::Initialize(
	const FDynamicMesh3* InMesh,
	FVector2i ImageDimensions,
	const TArray<FColor>& SourceTextureBuffer,
	bool bSourceIsSRGB,
	int FilterMaterialID,
	int UVLayerIndex,
	int UpdateTrackerCellSize)
{
	Reset();

	UpdateTracker = MakeShared<SubGridMask2>();
	UpdateTracker->Initialize(ImageDimensions.X, ImageDimensions.Y, UpdateTrackerCellSize);

	SurfaceCache = MakeShared<FCTTexturePaintSurfaceCache>();
	int RetCode = SurfaceCache->Initialize(InMesh, ImageDimensions, UVLayerIndex, FilterMaterialID);
	if (RetCode < 0) {
		Reset();
		return RetCode;
	}

	ColorCache = MakeShared<SurfaceTexelColorCache>();
	ColorCache->Initialize(SurfaceCache->Sampling.NumSamples(), [&](int PointID) {
		const TexelPoint3d& TexelInfo = SurfaceCache->Sampling[PointID];
		FColor ByteColor = SourceTextureBuffer[TexelInfo.PixelPos.Y * ImageDimensions.X + TexelInfo.PixelPos.X];
		FLinearColor Linear = bSourceIsSRGB ? FLinearColor::FromSRGBColor(ByteColor) : ByteColor.ReinterpretAsLinear();
		return (Vector4f)Linear;
	});

	return 0;
}


void FTextureEditCache::Reset()
{
	SurfaceCache.Reset();
	ColorCache.Reset();
	UpdateTracker.Reset();
}


void FTextureEditDelta::RecordEdit(int PointID, const FLinearColor& InitialColor, const FLinearColor& FinalColor)
{
	Edits.Add({ PointID, InitialColor, FinalColor });
}


void FTextureEditDelta::Apply(FTextureEditCache& Cache, TArray<FColor>& TextureBuffer,
	int TextureWidth, bool bIsSRGB, bool bRevert) const
{
	if (!Cache.SurfaceCache || !Cache.ColorCache) return;

	const int N = Edits.Num();
	for (int k = 0; k < N; ++k)
	{
		const FPointEdit& E = Edits[k];
		const FLinearColor TargetLinear = bRevert ? E.InitialColor : E.FinalColor;
		Cache.ColorCache->SetColor(E.PointID, (Vector4f)TargetLinear);

		const Vector2i PixelPos = Cache.SurfaceCache->Sampling[E.PointID].PixelPos;
		const int ImageIndex = PixelPos.Y * TextureWidth + PixelPos.X;
		TextureBuffer[ImageIndex] = TargetLinear.ToFColor(bIsSRGB);
	}
}


void FTextureEditChange::Apply(UObject* Object)
{
	if (UCTRuntimeBaseTextureEditTool* Tool = Cast<UCTRuntimeBaseTextureEditTool>(Object))
		Tool->ApplyTextureEditDelta(Delta, /*bRevert=*/false);
}


void FTextureEditChange::Revert(UObject* Object)
{
	if (UCTRuntimeBaseTextureEditTool* Tool = Cast<UCTRuntimeBaseTextureEditTool>(Object))
		Tool->ApplyTextureEditDelta(Delta, /*bRevert=*/true);
}
