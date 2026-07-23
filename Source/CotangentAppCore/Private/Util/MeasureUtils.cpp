#include "Util/MeasureUtils.h"
#include "Util/MeshCutUtils.h"

#include "Containment/ContainCircle2.h"

#include "MeshQueries.h"

using namespace GS;
using namespace UE::Geometry;

namespace local
{
}


FMeasureResult GS::MeasurePartWidth(
	const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& AABBTree,
	FVector3d StartPoint, int StartTriID,
	EMeasureDirection Direction,
	UE::Geometry::FFrame3d& MeasureFrame)
{
	FMeasureResult Result;

	FVector3d FaceNormal = Mesh.GetTriNormal(StartTriID);
	FVector3d MeasureDir = FVector3d::Zero();
	if (Direction == EMeasureDirection::Normal)
		MeasureDir = -FaceNormal;
	else
		MeasureDir = MeasureFrame.GetAxis((int)Direction);

	if ( FaceNormal.Dot(MeasureDir) > 0 )
		MeasureDir = -MeasureDir;

	FRay3d InteriorRay(StartPoint, MeasureDir);
	FIntrRay3Triangle3d Intr2(InteriorRay, FTriangle3d());
	int HitTID2 = StartTriID; int FailCount = 0;
	do {
		InteriorRay.Origin += MeasureDir * FMathf::ZeroTolerance;
		HitTID2 = GS::NearestHit(Mesh, AABBTree, InteriorRay, Intr2);
	} while (HitTID2 == StartTriID && FailCount++ < 20);

	if (Mesh.IsTriangle(HitTID2) && (HitTID2 != StartTriID)) {
		Result.MeasureType = EMeasureResultType::PointToPoint;
		Result.StartPoint = StartPoint; Result.StartTriID = StartTriID;
		Result.EndPoint = InteriorRay.PointAt(Intr2.RayParameter); Result.EndTriID = HitTID2;
	}
	return Result;
}


FMeasureResult GS::MeasurePartRadiusConnectedToTri(
	const UE::Geometry::FDynamicMesh3& Mesh, const UE::Geometry::FDynamicMeshAABBTree3& AABBTree,
	FVector3d StartPoint, int TriangleID,
	EMeasureDirection Direction,
	UE::Geometry::FFrame3d& MeasureFrame,
	TArray<FSegment3d>* SegmentsOut,
	CalculationCache* TempBuffers)
{
	FMeasureResult Result;

	CalculationCache LocalCache;
	CalculationCache& Cache = (TempBuffers) ? *TempBuffers : LocalCache;
	Cache.Reset();

	FVector3d FaceNormal = Mesh.GetTriNormal(TriangleID);
	FVector3d PlaneNormal = FVector3d::Zero();
	if (Direction == EMeasureDirection::Normal) {
		FVector3d LocalUp = FVector3d::UnitZ();
		FVector3d Y = FaceNormal.Cross(LocalUp);
		FVector3d Z = FaceNormal.Cross(Y);
		PlaneNormal = Z;
	} else
		PlaneNormal = MeasureFrame.GetAxis((int)Direction);

	FFrame3d CutPlaneF(StartPoint, PlaneNormal);

	// find plane cut
	GS::FindPlaneCutSegmentsConnectedToTri(Mesh, TriangleID,
		CutPlaneF, Cache.Segments2D, false, false,
		&Cache.Buffer1, nullptr);
	int NumSegments = Cache.Segments2D.Num();
	if (NumSegments == 0)
		return Result;

	Cache.Points2D.Reserve(NumSegments * 2);
	for (const GS::FTriSegment& Seg : Cache.Segments2D) {
		Cache.Points2D.Add(CutPlaneF.ToPlaneUV(Seg.A)); Cache.Points2D.Add(CutPlaneF.ToPlaneUV(Seg.B));
	}

	// cast here is gross but types are designed to be binary-compatible
	GS::Circle2d FitCircle = GS::MinContainingCircle2(
		(const GS::Vector2d*)Cache.Points2D.GetData(), Cache.Points2D.Num());

	//CutPlaneF.Origin = CutPlaneF.FromPlaneUV(FitCircle.Center);
	Result.Frame = FFrame3d(CutPlaneF.FromPlaneUV(FitCircle.Center), CutPlaneF.Rotation);
	// mirror in 2D to get opposing point
	FVector2d Start2D = Result.Frame.ToPlaneUV(StartPoint); 
	Start2D.Normalize();
	Result.StartPoint = Result.Frame.FromPlaneUV( FitCircle.Radius * Start2D );
	Result.EndPoint = Result.Frame.FromPlaneUV( -FitCircle.Radius * Start2D );
	Result.Parameters[0] = FitCircle.Radius;
	Result.MeasureType = EMeasureResultType::Circle;

	if (SegmentsOut != nullptr)
	{
		SegmentsOut->SetNum(NumSegments);
		for (int k = 0; k < NumSegments; ++k) {
			(*SegmentsOut)[k] = FSegment3d(
				CutPlaneF.FromPlaneUV(Cache.Points2D[2*k]),
				CutPlaneF.FromPlaneUV(Cache.Points2D[2*k+1]));
		}
	}

	return Result;
}



int GS::NearestHit(const FDynamicMesh3& Mesh, const FDynamicMeshAABBTree3& AABBTree, const FRay3d& Ray, FIntrRay3Triangle3d& Intersection)
{
	int HitTID = AABBTree.FindNearestHitTriangle(Ray);
	if (!Mesh.IsTriangle(HitTID))
		return FDynamicMesh3::InvalidID;

	Intersection = TMeshQueries<FDynamicMesh3>::RayTriangleIntersection(Mesh, HitTID, Ray);
	return HitTID;
}


FString GS::MakeMeasurementString(
	const TCHAR* Prefix,
	double Value,
	int NumDecimals,
	const FString& Units,
	bool bIsArea)
{
	NumDecimals = FMath::Clamp(NumDecimals, 0, 5);
	const TCHAR* SuffixStr = (bIsArea) ? TEXT("\u00B2") : TEXT("");

	switch (NumDecimals) {
	default:
	case 0: return FString::Printf(TEXT("%s %.0f %s%s"), Prefix, Value, *Units, SuffixStr);
	case 1: return FString::Printf(TEXT("%s %.1f %s%s"), Prefix, Value, *Units, SuffixStr);
	case 2: return FString::Printf(TEXT("%s %.2f %s%s"), Prefix, Value, *Units, SuffixStr);
	case 3: return FString::Printf(TEXT("%s %.3f %s%s"), Prefix, Value, *Units, SuffixStr);
	case 4: return FString::Printf(TEXT("%s %.4f %s%s"), Prefix, Value, *Units, SuffixStr);
	case 5: return FString::Printf(TEXT("%s %.5f %s%s"), Prefix, Value, *Units, SuffixStr);
	case 6: return FString::Printf(TEXT("%s %.6f %s%s"), Prefix, Value, *Units, SuffixStr);
	case 7: return FString::Printf(TEXT("%s %.7f %s%s"), Prefix, Value, *Units, SuffixStr);
	}
}