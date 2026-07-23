#pragma once

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Intersection/IntrRay3Triangle3.h"
#include "FrameTypes.h"
#include "Util/UtilTypes.h"

#define GS_API COTANGENTAPPCORE_API

namespace GS
{

enum class EMeasureDirection
{
	AxisX = 0,
	AxisY = 1,
	AxisZ = 2,
	Normal = 3
};

enum class EMeasureResultType
{
	NoResult = 0,
	PointToPoint = 1,
	Circle = 2
};

struct GS_API FMeasureResult
{
	EMeasureResultType MeasureType = EMeasureResultType::NoResult;

	FVector3d StartPoint;
	int StartTriID;

	FVector3d EndPoint;
	int EndTriID;

	FFrame3d Frame;
	FVector3d Parameters;

	bool IsValid() const { return MeasureType != EMeasureResultType::NoResult; }
	operator bool() const { return MeasureType != EMeasureResultType::NoResult; }
};


FMeasureResult GS_API MeasurePartWidth(
	const UE::Geometry::FDynamicMesh3& Mesh, const UE::Geometry::FDynamicMeshAABBTree3& AABBTree,
	FVector3d StartPoint, int TriangleID,
	EMeasureDirection Direction,
	UE::Geometry::FFrame3d& MeasureFrame);


FMeasureResult GS_API MeasurePartRadiusConnectedToTri(
	const UE::Geometry::FDynamicMesh3& Mesh, const UE::Geometry::FDynamicMeshAABBTree3& AABBTree,
	FVector3d StartPoint, int TriangleID,
	EMeasureDirection Direction,
	UE::Geometry::FFrame3d& MeasureFrame,
	TArray<FSegment3d>* SegmentsOut = nullptr,
	CalculationCache* TempBuffers = nullptr);



int GS_API NearestHit(
	const UE::Geometry::FDynamicMesh3& Mesh, 
	const UE::Geometry::FDynamicMeshAABBTree3& AABBTree, 
	const FRay3d& Ray, 
	UE::Geometry::FIntrRay3Triangle3d& Intersection);


FString GS_API MakeMeasurementString(
	const TCHAR* Prefix,
	double Value,
	int NumDecimals,
	const FString& Units,
	bool bIsArea = false);


}


#undef GS_API