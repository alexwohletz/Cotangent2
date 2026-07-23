#pragma once

#include "DynamicMesh/DynamicMesh3.h"
#include "FrameTypes.h"
#include "CircleTypes.h"
#include "SegmentTypes.h"
#include "Polygon2.h"
#include "Curve/GeneralPolygon2.h"
#include "EdgeLoop.h"
#include "TransformTypes.h"
#include "Util/UtilTypes.h"

#define GS_API COTANGENTAPPCORE_API

namespace GS
{
using namespace UE::Geometry;


struct GS_API FSectionHole
{
	FPolygon2d Boundary;
	double WorldArea = 0;
	double WorldPerimeter = 0;

	FCircle2d MinContCircle;
	FCircle2d MaxInnerCircle;
};

struct GS_API FSectionRegion
{
	FFrame3d WorldPlane;

	FDynamicMesh3 Mesh;			// local-space triangulated section contours
	TArray<FEdgeLoop> Loops;	// boundary loops of .Mesh

	TArray<FSegment3d> WorldLoopSegments;	// edges of Loops transformed to World
	double WorldArea = 0;
	double WorldPerimeter = 0;

	FGeneralPolygon2d Polygon;

	FCircle2d MinContCircle;
	FCircle2d MaxInnerCircle;

	TArray<FCircle2d> MedialCircles;
	TArray<FVector2d> ContactPoints;

	TArray<FSectionHole> Holes;
};



struct GS_API FMeshSectionAnalysis
{
	FTransformSRT3d WorldTransform;
	TArray<TSharedPtr<FSectionRegion>> Regions;
};


bool GS_API ComputeSectionAnalysis(
	FDynamicMesh3& CutMesh, 
	FTransformSRT3d WorldTransform, 
	FFrame3d WorldCutPlane,
	FMeshSectionAnalysis& AnalysisOut);



}

#undef GS_API
