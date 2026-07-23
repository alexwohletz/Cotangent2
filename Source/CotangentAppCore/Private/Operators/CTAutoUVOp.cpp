#include "Operators/CTAutoUVOp.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicSubmesh3.h"
#include "Parameterization/PatchBasedMeshUVGenerator.h"
#include "Selections/MeshConnectedComponents.h"
#include "Util/CompactMaps.h"


using namespace UE::Geometry;


namespace
{
	void ConfigureGenerator(FPatchBasedMeshUVGenerator& Gen, const FCTAutoUVOp& Op, int32 PatchCount)
	{
		Gen.TargetPatchCount = PatchCount;
		Gen.PatchNormalWeight = Op.PatchNormalWeight;
		Gen.NormalSmoothingRounds = Op.NormalSmoothingRounds;
		Gen.NormalSmoothingAlpha = Op.NormalSmoothingAlpha;
		Gen.MergingThreshold = Op.MergingThreshold;
		Gen.MaxNormalDeviationDeg = Op.MaxNormalDeviationDeg;
		Gen.PackingTextureResolution = 256;
	}

	void RegenerateUnsetRegions(const FCTAutoUVOp& Op, FDynamicMesh3& EditMesh, FDynamicMeshUVOverlay& UVOverlay, FProgressCancel* Progress)
	{
		TArray<int32> UnsetTris;
		for (int TID : EditMesh.TriangleIndicesItr())
		{
			if (!UVOverlay.IsSetTriangle(TID)) UnsetTris.Add(TID);
		}
		if (UnsetTris.Num() == 0) return;

		double TotalArea = 0.0;
		for (int TID : EditMesh.TriangleIndicesItr())
		{
			TotalArea += EditMesh.GetTriArea(TID);
		}
		if (TotalArea <= 0.0) return;

		FMeshConnectedComponents Components(&EditMesh);
		Components.FindConnectedTriangles(UnsetTris);

		for (FMeshConnectedComponents::FComponent& Component : Components.Components)
		{
			if (Progress && Progress->Cancelled()) return;
			if (Component.Indices.Num() == 0) continue;

			double SubArea = 0.0;
			for (int TID : Component.Indices) SubArea += EditMesh.GetTriArea(TID);
			double Frac = SubArea / TotalArea;
			int32 SubPatchCount = FMath::Max(3, (int32)FMath::RoundToInt((double)Op.TargetPatchCount * Frac));

			FDynamicSubmesh3 Submesh3(&EditMesh, Component.Indices);
			FDynamicMesh3& Sub = Submesh3.GetSubmesh();
			FDynamicMeshUVOverlay* SubUV = Sub.HasAttributes() ? Sub.Attributes()->PrimaryUV() : nullptr;
			if (!SubUV) continue;

			FPatchBasedMeshUVGenerator SubGen;
			ConfigureGenerator(SubGen, Op, SubPatchCount);
			SubGen.AutoComputeUVs(Sub, *SubUV, Progress);

			if (Progress && Progress->Cancelled()) return;

			// Copy per-component UVs back into the base overlay, de-duplicating shared elements.
			TMap<int32, int32> SubElemToBase;
			for (int SubTID : Sub.TriangleIndicesItr())
			{
				FIndex3i SubTri;
				if (!SubUV->GetTriangleIfValid(SubTID, SubTri)) continue;

				FIndex3i NewBaseTri;
				for (int j = 0; j < 3; ++j)
				{
					int32 SubElem = SubTri[j];
					if (int32* Existing = SubElemToBase.Find(SubElem))
					{
						NewBaseTri[j] = *Existing;
						continue;
					}

					FVector2f UV = SubUV->GetElement(SubElem);
					int32 SubParentVID = SubUV->GetParentVertex(SubElem);
					int32 BaseParentVID = Submesh3.MapVertexToBaseMesh(SubParentVID);

					int32 NewElem = UVOverlay.AppendElement(&UV.X);
					UVOverlay.SetParentVertex(NewElem, BaseParentVID);
					SubElemToBase.Add(SubElem, NewElem);
					NewBaseTri[j] = NewElem;
				}

				int32 BaseTID = Submesh3.MapTriangleToBaseMesh(SubTID);
				UVOverlay.SetTriangle(BaseTID, NewBaseTri);
			}
		}
	}
}


void FCTAutoUVOp::CalculateResult(FProgressCancel* Progress)
{
	if (!SourceMesh.IsValid()) return;
	*ResultMesh = *SourceMesh;
	CalculateResultInPlace(*ResultMesh, Progress);
}


bool FCTAutoUVOp::CalculateResultInPlace(FDynamicMesh3& EditMesh, FProgressCancel* Progress)
{
	if (!EditMesh.IsCompact()) {
		EditMesh.CompactInPlace();
	}
	if (!EditMesh.HasAttributes()) {
		EditMesh.EnableAttributes();
	}
	FDynamicMeshUVOverlay* UVOverlay = EditMesh.Attributes()->PrimaryUV();
	if (!UVOverlay) return false;

	if (bRegenerateUnsetOnly)
	{
		RegenerateUnsetRegions(*this, EditMesh, *UVOverlay, Progress);
	}
	else
	{
		FPatchBasedMeshUVGenerator UVGenerator;
		ConfigureGenerator(UVGenerator, *this, TargetPatchCount);
		UVGenerator.AutoComputeUVs(EditMesh, *UVOverlay, Progress);
	}

	// UV generation appends overlay elements (and the patch generator leaves gaps where intermediate
	// elements were removed), so the primary UV overlay's element storage is left non-compact even
	// though the mesh vertices/triangles are untouched and remain compact. Compact just the overlay
	// in place: with a compact parent mesh an identity vertex/triangle map is exactly the remap the
	// overlay's CompactInPlace needs.
	if (Progress == nullptr || !Progress->Cancelled())
	{
		FCompactMaps IdentityMaps;
		IdentityMaps.SetIdentity(EditMesh.MaxVertexID(), EditMesh.MaxTriangleID());
		UVOverlay->CompactInPlace(IdentityMaps);
	}

	return true;
}
