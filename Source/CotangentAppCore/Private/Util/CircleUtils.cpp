#include "Util/CircleUtils.h"
#include "Util/QuantizationUtils2D.h"
#include "Util/PlaneSegmentsUtils.h"

#pragma warning(push)
#pragma warning(disable: 5055)
#include "voronoi.hpp"
#include "segment_data.hpp"
#pragma warning(pop)

using namespace UE::Geometry;
using namespace GS;

FCircle2d GS::MaxInscribedCircle2(TArrayView<FSegment2d> Segments, double epsilon, TArray<ContactCircle2>* AllCircles)
{
	int NumSegments = Segments.Num();
	if (NumSegments < 3)
		return FCircle2d();

	FAxisAlignedBox2d Bounds = FAxisAlignedBox2d::Empty();
	for (FSegment2d Seg : Segments) {
		Bounds.Contain(Seg.StartPoint());
		Bounds.Contain(Seg.EndPoint());
	}
	GS::PointQuantizer2i Quantizer(Bounds);
	FVector2d BoundsCenter = Bounds.Center();


	// what to do:
	//    - need to extract section polygons, not section segments!
	//    - Polygon2i quantization (handle degen segments, etc)

	namespace bpg = boost::polygon;
	typedef bpg::point_data<int> bpg_point;
	typedef bpg::segment_data<int> bpg_segment;
	std::vector<bpg_segment> segments;

	for (FSegment2d seg : Segments)
	{
		FVector2i QA = Quantizer.IntPoint(seg.StartPoint());
		FVector2i QB = Quantizer.IntPoint(seg.EndPoint());
		segments.push_back(bpg_segment({ QA.X, QA.Y }, { QB.X, QB.Y }));
	}

	bpg::voronoi_diagram<double> vd;
	bpg::construct_voronoi(segments.begin(), segments.end(), &vd);

	TArray<FVector2i> IntegerSites;

	for (bpg::voronoi_diagram<double>::const_vertex_iterator it = vd.vertices().begin(); it != vd.vertices().end(); ++it) {
		const bpg::voronoi_diagram<double>::vertex_type& vertex = *it;

		bool bExterior = false;
		const bpg::voronoi_diagram<double>::edge_type* edge = vertex.incident_edge();
		do {
			if (edge->is_infinite() || edge->is_secondary())
				bExterior = true;
			edge = edge->rot_next();
		} while (edge != vertex.incident_edge() && !bExterior);

		if (bExterior)
			continue;

		IntegerSites.AddUnique(FVector2i(vertex.x(), vertex.y()));
	}

	TArray<FVector2d> Sites;
	for (FVector2i Coord : IntegerSites) {
		FVector2d Site = Quantizer.RealPoint(Coord);

		double Winding = GS::SegmentWindingIntegral2d(Segments, Site);
		if (FMathd::Abs(Winding) > 0.9)
			Sites.Add(Site);
	}

	// find site w/ maximal min-distance to segments
	double MaxMinDistSqr = 0;
	FVector2d MaxSite;
	for (FVector2d Site : Sites) {

		double MinDistSqr = FMathd::MaxReal;
		FVector2d NearestSegPoint = FVector2d::Zero();
		for (FSegment2d Seg : Segments) {
			double SegParamT;
			double DistSqr = Seg.DistanceSquared(Site, SegParamT);
			if (DistSqr < MinDistSqr) {
				MinDistSqr = DistSqr;
				NearestSegPoint = Seg.PointAt(SegParamT);
			}
		}
		if (MinDistSqr == FMathd::MaxReal)
			continue;

		if (AllCircles != nullptr) {
			FCircle2d Circ(Site, FMathd::Sqrt(MinDistSqr));
			AllCircles->Add({ Circ, NearestSegPoint });
		}

		if (MinDistSqr > MaxMinDistSqr) {
			MaxMinDistSqr = MinDistSqr;
			MaxSite = Site;
		}
	}

	return FCircle2d(MaxSite, FMathd::Sqrt(MaxMinDistSqr));
}
