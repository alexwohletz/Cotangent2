#pragma once

#include "DynamicMesh/DynamicMesh3.h"
#include "FrameTypes.h"
#include "SegmentTypes.h"

#define GS_API COTANGENTAPPCORE_API

namespace GS
{
using namespace UE::Geometry;

// line segment inside a triangle
struct GS_API FTriSegment {
	int TriangleID;
	FVector3d A, B;
};


struct GS_API CalculationCache 
{
	TArray<int> Buffer1;
	TArray<int> Buffer2;
	TSet<int> Set1;
	TSet<int> Set2;

	TArray<FVector2d> Points2D;
	TArray<FTriSegment> Segments2D;

	void Reset() {
		Buffer1.Reset();
		Buffer2.Reset();
		Set1.Reset();
		Set2.Reset();
		Points2D.Reset();
		Segments2D.Reset();
	}
};

}