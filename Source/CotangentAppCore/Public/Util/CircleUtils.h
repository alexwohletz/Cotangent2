#pragma once

#include "SegmentTypes.h"
#include "CircleTypes.h"
#include "IntVectorTypes.h"

#define GS_API COTANGENTAPPCORE_API

namespace GS
{
using namespace UE::Geometry;


struct GS_API ContactCircle2
{
	FCircle2d Circle;
	FVector2d ContactPoint;
};

FCircle2d GS_API
MaxInscribedCircle2(TArrayView<FSegment2d> Segments, double epsilon = 1e-05,
	TArray<ContactCircle2>* AllCircles = nullptr);

}

#undef GS_API