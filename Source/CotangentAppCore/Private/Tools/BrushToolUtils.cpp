#include "Tools/BrushToolUtils.h"

#include "PreviewMesh.h"
#include "Generators/SphereGenerator.h"
#include "ToolSetupUtil.h"

#include "FrameTypes.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "Parameterization/MeshLocalParam.h"
#include "Selections/MeshConnectedComponents.h"
#include "VectorUtil.h"

using namespace UE::Geometry;

UPreviewMesh* GS::MakeIndicatorSphereMesh(UObject* Parent, UWorld* World)
{
	UPreviewMesh* SphereMesh = NewObject<UPreviewMesh>(Parent);
	SphereMesh->CreateInWorld(World, FTransform::Identity);
	FSphereGenerator SphereGen;
	SphereGen.NumPhi = SphereGen.NumTheta = 32;
	SphereGen.Generate();
	FDynamicMesh3 Mesh(&SphereGen);
	SphereMesh->UpdatePreview(&Mesh);

	UMaterialInterface* Material = ToolSetupUtil::GetDefaultBrushVolumeMaterial(nullptr);
	if (Material)
	{
		SphereMesh->SetMaterial(Material);
	}

	// make sure raytracing is disabled on the brush indicator
	Cast<UDynamicMeshComponent>(SphereMesh->GetRootComponent())->SetEnableRaytracing(false);
	SphereMesh->SetShadowsEnabled(false);

	return SphereMesh;
}


void GS::FBrushROICache::UpdateVertexSet()
{
	ROIVertexSet.Reset();
	ROIVertexSet.Reserve(ROIVertices.Num());
	for (int vid : ROIVertices) 
		ROIVertexSet.Add(vid);
}


void GS::ComputeStampROIVertices_Sphere(
	const UE::Geometry::FDynamicMesh3& Mesh,
	int SeedTriID, FVector3d SeedPoint, double StampRadius,
	TArray<int>& ROIVerticesOut)
{
	// this is sphere-disc...
	//FIndex3i TriV = Mesh.GetTriangle(SeedTriID);
	//TArray<int> InitialV;
	//InitialV.Add(TriV.A); InitialV.Add(TriV.B); InitialV.Add(TriV.C);
	//TSet<int> ResultROI;
	//TArray<int32>* QueueBuffer = nullptr;
	//FMeshConnectedComponents::GrowToConnectedVertices(Mesh, InitialV, ResultROI, QueueBuffer,
	//	[&](int v1, int32 v2) {
	//		return (Mesh.GetVertex(v2) - SeedPoint).Length() < StampRadius;
	//});
	//ROIVerticesOut.Reset();
	//ROIVerticesOut.Append(ResultROI);

	// should use BVH here! can do a box query then
	ROIVerticesOut.Reset();
	for (int vid : Mesh.VertexIndicesItr()) 
	{
		FVector3d v = Mesh.GetVertex(vid);
		if ((v - SeedPoint).Length() < StampRadius) {
			ROIVerticesOut.Add(vid);
		}
	}
}



void GS::ComputeStampROIVertices_Unwrap(
	const UE::Geometry::FDynamicMesh3& Mesh,
	TArray<FVector>& VertexNormals,
	int SeedTriID, const UE::Geometry::FFrame3d& SeedFrame, double StampRadius,
	TArray<int>& ROIVerticesOut,
	TArray<FVector2d>& ROIUVsOut,
	bool bUsePlanarProjection)
{
	TMeshLocalParam<FDynamicMesh3> Param(&Mesh);
	Param.ParamMode = (bUsePlanarProjection) ? ELocalParamTypes::PlanarProjection : ELocalParamTypes::ExponentialMapUpwindAvg;
	Param.ExternalNormalFunc = [&VertexNormals](int32 vid) { return (FVector3d)VertexNormals[vid]; };	

	FIndex3i SeedNbrs = Mesh.GetTriangle(SeedTriID);
	Param.ComputeToMaxDistance(SeedFrame, SeedNbrs, StampRadius);
	ROIVerticesOut.Reset(); ROIUVsOut.Reset();
	Param.GetAllComputedUVs(ROIVerticesOut, ROIUVsOut, StampRadius*1.5, StampRadius*1.5);
}



void GS::ComputeROITriangles(
	const UE::Geometry::FDynamicMesh3& Mesh,
	const TSet<int>& ROIVertices,
	TSet<int>& ROITriangles,
	TSet<int>& Scratch,
	bool bStrict)
{
	Scratch.Reset();
	Scratch.Reserve(ROIVertices.Num() * 4);
	for (int vid : ROIVertices) {
		Mesh.EnumerateVertexTriangles(vid, [&Scratch](int tid) { Scratch.Add(tid); });
	}
	int thresh = bStrict ? 2 : 0;
	for (int tid : Scratch) {
		FIndex3i tri = Mesh.GetTriangle(tid);
		int count = ROIVertices.Contains(tri.A) ? 1 : 0;
		count += ROIVertices.Contains(tri.B) ? 1 : 0;
		count += ROIVertices.Contains(tri.C) ? 1 : 0;
		if ( count > thresh)
			ROITriangles.Add(tid);
	}
}



void GS::FilterROITriangles_All(
	const UE::Geometry::FDynamicMesh3& Mesh,
	TSet<int>& ROITriangles,
	TSet<int>& Scratch,
	TFunctionRef<bool(const UE::Geometry::FDynamicMesh3& Mesh, int tid)> FilterFunc
)
{
	Scratch.Reset();
	for (int tid : ROITriangles) {
		if (FilterFunc(Mesh, tid))
			Scratch.Add(tid);
	}
	Swap(ROITriangles, Scratch);
}

void GS::FilterROITriangles_Connected(
	const UE::Geometry::FDynamicMesh3& Mesh,
	TSet<int>& ROITriangles,
	int SeedTriID,
	TSet<int>& Scratch,
	TFunctionRef<bool(const UE::Geometry::FDynamicMesh3& Mesh, int tid)> FilterFunc)
{
	TArray<int> InputROI;
	InputROI.Add(SeedTriID);
	TArray<int> QueueBuffer;
	Scratch.Reset();
	FMeshConnectedComponents::GrowToConnectedTriangles(&Mesh, InputROI, Scratch, &QueueBuffer,
		[&](int tid, int nbr_tid) { return ROITriangles.Contains(nbr_tid) && FilterFunc(Mesh, nbr_tid); });
	Swap(ROITriangles, Scratch);
}



FVector3d GS::ComputeInterpolatedTriNormal(
	const UE::Geometry::FDynamicMesh3& Mesh,
	int TriangleID,
	const FVector3d& HitPoint,
	bool bUseNormalsOverlay)
{
	if (Mesh.IsTriangle(TriangleID) == false)
		return FVector3d::UnitZ();

	FIndex3i Tri = Mesh.GetTriangle(TriangleID);
	FVector3d V0 = Mesh.GetVertex(Tri.A);
	FVector3d V1 = Mesh.GetVertex(Tri.B);
	FVector3d V2 = Mesh.GetVertex(Tri.C);
	FVector3d Bary = VectorUtil::BarycentricCoords(HitPoint, V0, V1, V2);

	FVector3d N0, N1, N2;
	bool bHaveNormals = false;
	if (bUseNormalsOverlay && Mesh.HasAttributes()) {
		const FDynamicMeshNormalOverlay* NormalsOverlay = Mesh.Attributes()->PrimaryNormals();
		if (NormalsOverlay != nullptr && NormalsOverlay->IsSetTriangle(TriangleID)) {
			FVector3f n0, n1, n2;
			NormalsOverlay->GetTriElements(TriangleID, n0, n1, n2);
			N0 = (FVector3d)n0;
			N1 = (FVector3d)n1;
			N2 = (FVector3d)n2;
			bHaveNormals = true;
		}
	}
	if (!bHaveNormals) {
		N0 = FMeshNormals::ComputeVertexNormal(Mesh, Tri.A);
		N1 = FMeshNormals::ComputeVertexNormal(Mesh, Tri.B);
		N2 = FMeshNormals::ComputeVertexNormal(Mesh, Tri.C);
	}

	FVector3d Normal = Bary.X * N0 + Bary.Y * N1 + Bary.Z * N2;
	if (!Normal.Normalize())
		return Mesh.GetTriNormal(TriangleID);
	return Normal;
}


FVector2d GS::PropagateUVFromNeighbor(
	const FVector3d& Position,
	const FVector2d& NbrUV, const FFrame3d& NbrFrame,
	const FFrame3d& SeedFrameIn)
{
	FVector3d Local = Position - NbrFrame.Origin;
	FVector2d LocalUV(Local.Dot(NbrFrame.X()), Local.Dot(NbrFrame.Y()));

	FFrame3d SeedToLocal(SeedFrameIn);
	SeedToLocal.AlignAxis(2, NbrFrame.Z());

	FVector3d vAlignedSeedX = SeedToLocal.X();
	FVector3d vLocalX = NbrFrame.X();

	double CosTheta = vLocalX.Dot(vAlignedSeedX);
	double Temp = FMath::Max(0.0, 1.0 - CosTheta * CosTheta);
	double SinTheta = FMath::Sqrt(Temp);
	FVector3d vCross = vLocalX.Cross(vAlignedSeedX);
	if (vCross.Dot(NbrFrame.Z()) < 0)
		SinTheta = -SinTheta;

	FMatrix2d FrameRotate(CosTheta, SinTheta, -SinTheta, CosTheta);
	return NbrUV + FrameRotate * LocalUV;
}
