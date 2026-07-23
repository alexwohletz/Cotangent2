#pragma once

#include "DynamicMesh/DynamicMesh3.h"
#include "FrameTypes.h"
#include "Util/UtilTypes.h"

#define GS_API COTANGENTAPPCORE_API

namespace GS
{

void GS_API FindPlaneCutSegmentsConnectedToTri(const UE::Geometry::FDynamicMesh3& Mesh,
	int ConnectedToTriID,
	UE::Geometry::FFrame3d CutFrame,
	TArray<FTriSegment>& SegmentsOut,
	bool bIncludePlanarTriangles = false,	// include all 3 edges of coplanar triangles
	bool bReverseOrientation = false,		// reverse the orientation of loops
	TArray<int>* pTempBuffer = nullptr,
	TSet<int>* pTempSet = nullptr,
	double OnPlaneTolerance = FMathf::ZeroTolerance);


}

#undef GS_API

