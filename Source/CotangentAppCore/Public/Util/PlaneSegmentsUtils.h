#pragma once

#include "SegmentTypes.h"
#include "Polygon2.h"

#define GS_API COTANGENTAPPCORE_API

namespace GS
{

using namespace UE::Geometry;

double GS_API SegmentWindingIntegral2d(TArrayView<FSegment2d> Segments, const FVector2d& QueryPoint);

int GS_API SegmentsWindingNumber(TArrayView<FSegment2d> Segments, const FVector2d& QueryPoint);


// note: not fully working, for debug/testing only
void GS_API SegmentsToPolygons(TArrayView<FSegment2d> Segments, TArray<FPolygon2d>& PolygonsOut);


}

#undef GS_API