#pragma once

#include "SegmentTypes.h"
#include "BoxTypes.h"
#include "IntVectorTypes.h"

#define GS_API COTANGENTAPPCORE_API

namespace GS
{

struct GS_API PointQuantizer2i
{
	FVector2d Origin;
	double Scale;

	PointQuantizer2i(const UE::Geometry::FAxisAlignedBox2d& Bounds) {
		Initialize(Bounds);
	}

	void Initialize(const UE::Geometry::FAxisAlignedBox2d& Bounds) {
		Origin = Bounds.Center();
		Scale = (double)std::numeric_limits<int32>::max() / (double)Bounds.MaxDim();
		Scale *= 0.1;	// leave room for offsets/etc
	}

	UE::Geometry::FVector2i IntPoint(const FVector2d& RealPoint) const {
		int x = (int)((RealPoint.X - Origin.X) * Scale);
		int y = (int)((RealPoint.Y - Origin.Y) * Scale);
		return UE::Geometry::FVector2i(x, y);
	}

	FVector2d RealPoint(const UE::Geometry::FVector2i& IntPoint) const {
		double x = (double)IntPoint.X / Scale + Origin.X;
		double y = (double)IntPoint.Y / Scale + Origin.Y;
		return FVector2d(x, y);
	}
};

}

#undef GS_API