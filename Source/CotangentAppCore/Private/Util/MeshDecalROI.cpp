#include "Util/MeshDecalROI.h"

#include "Tools/BrushToolUtils.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "DynamicSubmesh3.h"
#include "Parameterization/MeshLocalParam.h"
#include "Selections/MeshConnectedComponents.h"
#include "FrameTypes.h"
#include "BoxTypes.h"

using namespace UE::Geometry;

void GS::FMeshDecalROI::Reset()
{
	ROIMesh = FDynamicMesh3();
	Param.Reset();
	Submesh.Reset();
	Radius = 0;
}

bool GS::FMeshDecalROI::Compute(
	const FDynamicMesh3& Mesh,
	int SeedTriID,
	const FFrame3d& SeedFrame,
	double InRadius)
{
	Reset();

	if (Mesh.IsTriangle(SeedTriID) == false) return false;
	if (InRadius <= 0) return false;

	// TODO possibly should use mesh max edge length to correct ParamRadius (but this can blow up the radius...)

	// Compute past the square's corners — the square is inscribed in the disc-of-radius-R
	// (half-side R/sqrt(2)), so its corners sit at UV magnitude R. Add a little slack for
	// graph-vs-UV distance discrepancy.
	const double ParamRadius = InRadius * 1.2;
	TSharedPtr<TMeshLocalParam<FDynamicMesh3>> LocalParam =
		MakeShared<TMeshLocalParam<FDynamicMesh3>>(&Mesh);
	FIndex3i SeedNbrs = Mesh.GetTriangle(SeedTriID);
	LocalParam->ComputeToMaxDistance(SeedFrame, SeedNbrs, ParamRadius);

	TArray<int> ROIVertices;
	TArray<FVector2d> ROIUVs;
	LocalParam->GetAllComputedUVs(ROIVertices, ROIUVs);
	if (ROIVertices.Num() == 0) return false;

	// source-vid -> param UV, used for both triangle filtering and the new UV0.
	TMap<int, FVector2d> ParamUVMap;
	ParamUVMap.Reserve(ROIVertices.Num());
	for (int k = 0; k < ROIVertices.Num(); ++k)
		ParamUVMap.Add(ROIVertices[k], ROIUVs[k]);

	// UV-space square inscribed in the disc-of-radius-R. The triangle ROI is the connected
	// region (grown from the seed) of triangles whose UV bbox intersects this square — i.e.
	// just enough triangles to cover the square, not the full disc.
	const double SquareHalfSide = InRadius * FMathd::Sqrt2 * 0.5;
	FAxisAlignedBox2d UVSquare(FVector2d::Zero(), SquareHalfSide);

	TSet<int> ROITris;
	FMeshConnectedComponents::GrowToConnectedTriangles(&Mesh, { SeedTriID }, ROITris, nullptr,
		[&](int /*TriID*/, int TriNbrID) {
			FIndex3i Tri = Mesh.GetTriangle(TriNbrID);
			FAxisAlignedBox2d TriUVBox = FAxisAlignedBox2d::Empty();
			for (int j = 0; j < 3; ++j) {
				const FVector2d* P = ParamUVMap.Find(Tri[j]);
				if (P == nullptr) continue;
				if (UVSquare.Contains(*P))
					return true;
				TriUVBox.Contain(*P);
			}
			return TriUVBox.IsEmpty() == false && TriUVBox.Intersects(UVSquare);
		});
	if (ROITris.Num() == 0) return false;

	TArray<int> SubmeshROI = ROITris.Array();
	TSharedPtr<FDynamicSubmesh3> LocalSubmesh = MakeShared<FDynamicSubmesh3>(&Mesh, SubmeshROI);
	// MoveTemp leaves LocalSubmesh's inner FDynamicMesh3 empty, but the source<->submesh vid/tid
	// maps live separately on LocalSubmesh and remain valid for later stamp-projection use.
	ROIMesh = MoveTemp(LocalSubmesh->GetSubmesh());

	// Rebuild UV0 1-to-1 with submesh vertices, sourcing each UV from the param result
	// at the corresponding source vertex. Map the inscribed square (raw range
	// [-R/sqrt(2), R/sqrt(2)] per axis) onto [0,1]^2 so the stamp texture covers the patch.
	const float UVScale = (InRadius > 0) ? (float)(1.0 / (InRadius * FMathd::Sqrt2)) : 1.0f;
	const FVector2f UVOffset(0.5f, 0.5f);
	if (!ROIMesh.HasAttributes())
		ROIMesh.EnableAttributes();
	FDynamicMeshUVOverlay* UVOverlay = ROIMesh.Attributes()->PrimaryUV();
	UVOverlay->ClearElements();
	TArray<int> SubVidToElem;
	SubVidToElem.Init(-1, ROIMesh.MaxVertexID());
	for (int subvid : ROIMesh.VertexIndicesItr()) {
		int srcvid = LocalSubmesh->MapVertexToBaseMesh(subvid);
		const FVector2d* pUV = ParamUVMap.Find(srcvid);
		FVector2d ResolvedUV;
		if (pUV != nullptr) {
			ResolvedUV = *pUV;
		}
		else {
			// Param's distance front didn't reach this vertex. Reconstruct a UV by
			// averaging PropagateUV results from each source-mesh neighbor that does
			// have a known UV. Cache back into ParamUVMap so a later missing vertex
			// adjacent to this one can build on the resolved value.
			FVector3d MissingPos = Mesh.GetVertex(srcvid);
			FVector2d Sum = FVector2d::Zero();
			int Count = 0;
			for (int NbrVid : Mesh.VtxVerticesItr(srcvid)) {
				const FVector2d* pNbrUV = ParamUVMap.Find(NbrVid);
				if (pNbrUV == nullptr) continue;
				FFrame3d NbrFrame(Mesh.GetVertex(NbrVid),
					FMeshNormals::ComputeVertexNormal(Mesh, NbrVid));
				Sum += GS::PropagateUVFromNeighbor(MissingPos, *pNbrUV, NbrFrame, SeedFrame);
				++Count;
			}
			ResolvedUV = (Count > 0) ? (Sum / (double)Count) : FVector2d::Zero();
			ParamUVMap.Add(srcvid, ResolvedUV);
		}
		FVector2f UV = (FVector2f)ResolvedUV * UVScale + UVOffset;
		SubVidToElem[subvid] = UVOverlay->AppendElement(UV);
	}
	for (int tid : ROIMesh.TriangleIndicesItr()) {
		FIndex3i T = ROIMesh.GetTriangle(tid);
		UVOverlay->SetTriangle(tid, FIndex3i(SubVidToElem[T.A], SubVidToElem[T.B], SubVidToElem[T.C]));
	}

	Param = LocalParam;
	Submesh = LocalSubmesh;
	Radius = InRadius;
	return true;
}
