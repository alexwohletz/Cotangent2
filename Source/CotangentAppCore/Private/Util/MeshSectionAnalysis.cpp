#include "Util/MeshSectionAnalysis.h"

// UE
#include "VectorUtil.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "DynamicSubmesh3.h"
#include "MeshQueries.h"
#include "Operations/MeshPlaneCut.h"
#include "Selections/MeshConnectedComponents.h"
#include "MeshRegionBoundaryLoops.h"
#include "Curve/PlanarComplex.h"
#include "ConstrainedDelaunay2.h"
#include "Util/CircleUtils.h"

// GS
#include "Containment/ContainCircle2.h"

using namespace GS;
using namespace UE::Geometry;


namespace local
{
	static void CollectSegments(TArray<FSegment2d>& SegmentsOut, const FPolygon2d& Polygon)
	{
		for (FSegment2d Seg : Polygon.Segments())
			SegmentsOut.Add(Seg);
	}
	static void CollectSegments(TArray<FSegment2d>& SegmentsOut, const FGeneralPolygon2d& Polygon)
	{
		CollectSegments(SegmentsOut, Polygon.GetOuter());
		for (auto& Hole : Polygon.GetHoles())
			CollectSegments(SegmentsOut, Hole);
	}
}


bool GS::ComputeSectionAnalysis(
	FDynamicMesh3& CutMesh,
	FTransformSRT3d WorldTransform,
	FFrame3d WorldCutPlane,
	FMeshSectionAnalysis& AnalysisOut)
{
	AnalysisOut.WorldTransform = WorldTransform;
	
	FTransformSRT3d InverseTransform = WorldTransform.InverseUnsafe();
	FFrame3d LocalCutPlane = WorldCutPlane;
	LocalCutPlane.Transform(InverseTransform);

	FMeshPlaneCut PlaneCut(&CutMesh, LocalCutPlane.Origin, LocalCutPlane.Z());
	if (!PlaneCut.Cut())
		return false;
	
	PlaneCut.HoleFill(ConstrainedDelaunayTriangulate<double>, false);
	auto* MaterialID = CutMesh.HasAttributes() ? CutMesh.Attributes()->GetMaterialID() : nullptr;

	for (int tid : CutMesh.TriangleIndicesItr())
		CutMesh.SetTriangleGroup(tid, 0);

	// unclear when we ever have more than one fill region...does not mean connected
	for (const TArray<int32>& fillRegion : PlaneCut.HoleFillTriangles)
	{
		if (MaterialID) {
			for (int tid : fillRegion)
				MaterialID->SetValue(tid, 1);
		}

		// extract fill region as a submesh and find connected components
		// (do we need to do that? couldn't we just do ROI-connected-components?)
		//FDynamicSubmesh3 SubmeshCalc(&CutMesh, fillRegion, (int)EMeshComponents::None, false);
		//FDynamicMesh3& Submesh = SubmeshCalc.GetSubmesh();
		//FMeshConnectedComponents Components(&Submesh);
		//Components.FindConnectedTriangles();
		FMeshConnectedComponents Components(&CutMesh);
		Components.FindConnectedTriangles(fillRegion);

		// process each component
		for (int ci = 0; ci < Components.Num(); ++ci) {
			const TArray<int>& RegionTris = Components[ci].Indices;

			for (int tid : RegionTris)
				CutMesh.SetTriangleGroup(tid, ci+1);

			// save the submesh
			FSectionRegion Region;
			Region.WorldPlane = WorldCutPlane;
			FDynamicSubmesh3 RegionSubmeshCalc(&CutMesh, RegionTris, (int)EMeshComponents::None, false);
			Region.Mesh = MoveTemp(RegionSubmeshCalc.GetSubmesh());

			// calc area in world space
			Region.WorldArea = 0;
			for (int tid : Region.Mesh.TriangleIndicesItr()) {
				FVector3d A, B, C;
				Region.Mesh.GetTriVertices(tid, A, B, C);
				Region.WorldArea += VectorUtil::Area(WorldTransform.TransformPosition(A), WorldTransform.TransformPosition(B), WorldTransform.TransformPosition(C));
			}

			// get boundary loops
			FMeshBoundaryLoops RegionBoundary(&Region.Mesh);
			Region.Loops = MoveTemp(RegionBoundary.Loops);

			// extract worldspace segments and in-plane polygons
			TArray<FPolygon2d> Polygons;
			Polygons.Reserve(Region.Loops.Num());
			for (const FEdgeLoop& Loop : Region.Loops) {
				FPolygon2d Polygon;
				for (int eid : Loop.Edges) {
					FVector3d A, B;
					Region.Mesh.GetEdgeV(eid, A, B);
					Region.WorldLoopSegments.Add(FSegment3d(WorldTransform.TransformPosition(A), WorldTransform.TransformPosition(B)));
				}
				for (int vid : Loop.Vertices)
					Polygon.AppendVertex(LocalCutPlane.ToPlaneUV(Region.Mesh.GetVertex(vid)));
				Polygons.Add(MoveTemp(Polygon));
			}

			// compute polygon nesting to determine interior holes
			FPlanarComplexd Planar;
			Planar.bTrustOrientations = false;
			Planar.Polygons = MoveTemp(Polygons);
			Planar.FindSolidRegions();
			TArray<FGeneralPolygon2d> Polys = Planar.ConvertOutputToGeneralPolygons();
			if (Polys.Num() == 0) {		// dumb that it returns empty...
				FGeneralPolygon2d Simple(Planar.Polygons[0]);
				Polys.Add(MoveTemp(Simple));
			}

			if (Polys.Num() > 0)
			{
				// we only had one component so how can we have multiple polygons??
				ensure(Polys.Num() == 1);
				Region.Polygon = MoveTemp(Polys[0]);

				TArray<FSegment2d> AllSegments;
				local::CollectSegments(AllSegments, Region.Polygon);
				TArray<GS::ContactCircle2> ContactCircles;
				Region.MaxInnerCircle = GS::MaxInscribedCircle2(AllSegments, 1e-5, &ContactCircles);
				for (auto& circ : ContactCircles) {
					Region.MedialCircles.Add(circ.Circle);
					Region.ContactPoints.Add(circ.ContactPoint);
				}

				// compute outer poly perimeter in worldspace
				Region.WorldPerimeter = 0;
				const FPolygon2d& Outer = Region.Polygon.GetOuter();
				for (FSegment2d Seg : Outer.Segments()) {
					FVector3d WorldA = WorldTransform.TransformPosition(LocalCutPlane.FromPlaneUV(Seg.StartPoint()));
					FVector3d WorldB = WorldTransform.TransformPosition(LocalCutPlane.FromPlaneUV(Seg.EndPoint()));
					Region.WorldPerimeter += FVector::Distance(WorldA, WorldB);
				}

				// compute min-containing circle
				// (todo: this is in local space...)
				GS::Circle2d RegionContCircle = GS::MinContainingCircle2(
					(const GS::Vector2d*)Outer.GetVertices().GetData(), Outer.GetVertices().Num());
				Region.MinContCircle = UE::Geometry::FCircle2d(RegionContCircle.Center, RegionContCircle.Radius);

				// process any holes
				Region.Holes.Reserve(Region.Polygon.GetHoles().Num());
				for (const FPolygon2d& HolePoly : Region.Polygon.GetHoles())
				{
					FSectionHole Hole;
					Hole.Boundary = HolePoly;  Hole.Boundary.Reverse();

					FPolygon2d WorldPoly;
					for (int i = 0; i < HolePoly.VertexCount(); ++i) {
						FVector3d WorldPos = WorldTransform.TransformPosition(LocalCutPlane.FromPlaneUV(HolePoly[i]));
						WorldPoly.AppendVertex(WorldCutPlane.ToPlaneUV(WorldPos));
					}

					// todo compute 3D area of hole poly in world space
					Hole.WorldArea = WorldPoly.Area();
					Hole.WorldPerimeter = WorldPoly.Perimeter();

					TArray<FSegment2d> DumbSegmentsCopy;
					for (FSegment2d Seg : HolePoly.Segments()) 
						DumbSegmentsCopy.Add(Seg);

					GS::Circle2d HoleContCircle = GS::MinContainingCircle2(
						(const GS::Vector2d*)HolePoly.GetVertices().GetData(), Outer.GetVertices().Num());
					Hole.MinContCircle = UE::Geometry::FCircle2d(HoleContCircle.Center, HoleContCircle.Radius);
					Hole.MaxInnerCircle = GS::MaxInscribedCircle2(DumbSegmentsCopy);

					Region.Holes.Add(MoveTemp(Hole));
				}
			}

			TSharedPtr<FSectionRegion> RgnPtr = MakeShared<FSectionRegion>();
			*RgnPtr = MoveTemp(Region);
			AnalysisOut.Regions.Add(RgnPtr);

		}	// end region-components loop
	}		// end region loop

	return (AnalysisOut.Regions.Num() > 0);
}