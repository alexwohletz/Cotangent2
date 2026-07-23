#pragma once

#include "Containers/Array.h"
#include "FrameTypes.h"

class UObject;
class UPreviewMesh;
class UWorld;
namespace UE::Geometry { class FDynamicMesh3; }

namespace GS
{
	COTANGENTAPPCORE_API
	UPreviewMesh* MakeIndicatorSphereMesh(UObject* Parent, UWorld* World);

	struct COTANGENTAPPCORE_API FBrushROICache
	{
		TArray<int> ROIVertices;
		TArray<FVector2d> ROIVertexUVs;

		TSet<int> ROIVertexSet;
		TSet<int> ROITriangleSet;

		TSet<int> ScratchSpace;

		void UpdateVertexSet();
	};

	COTANGENTAPPCORE_API
	void ComputeStampROIVertices_Sphere(
		const UE::Geometry::FDynamicMesh3& Mesh,
		int SeedTriID, FVector3d SeedPoint, double StampRadius,
		TArray<int>& ROIVerticesOut);

	COTANGENTAPPCORE_API
	void ComputeStampROIVertices_Unwrap(
		const UE::Geometry::FDynamicMesh3& Mesh, 
		TArray<FVector>& VertexNormals,
		int SeedTriID, const UE::Geometry::FFrame3d& SeedFrame, double StampRadius,
		TArray<int>& ROIVerticesOut,
		TArray<FVector2d>& ROIUVsOut,
		bool bUsePlanarProjection = false);


	COTANGENTAPPCORE_API
	void ComputeROITriangles(
		const UE::Geometry::FDynamicMesh3& Mesh, 
		const TSet<int>& ROIVertices,
		TSet<int>& ROITriangles,
		TSet<int>& Scratch,
		bool bStrict = false);

	COTANGENTAPPCORE_API
	void FilterROITriangles_All(
		const UE::Geometry::FDynamicMesh3& Mesh, 
		TSet<int>& ROITriangles,
		TSet<int>& Scratch,
		TFunctionRef<bool(const UE::Geometry::FDynamicMesh3& Mesh, int tid)> FilterFunc
	);

	COTANGENTAPPCORE_API
	void FilterROITriangles_Connected(
		const UE::Geometry::FDynamicMesh3& Mesh, 
		TSet<int>& ROITriangles,
		int SeedTriID,
		TSet<int>& Scratch,
		TFunctionRef<bool(const UE::Geometry::FDynamicMesh3& Mesh, int tid)> FilterNbrFunc
	);



	//! Barycentric-interpolate a per-vertex normal across triangle TriangleID at HitPoint.
	//! When bUseNormalsOverlay is true and the mesh's primary normals overlay has the
	//! triangle set, the overlay's per-element normals are used; otherwise the per-vertex
	//! one-ring averaged normals are used. If interpolation produces a degenerate vector
	//! the triangle's flat normal is returned instead.
	COTANGENTAPPCORE_API
	FVector3d ComputeInterpolatedTriNormal(
		const UE::Geometry::FDynamicMesh3& Mesh,
		int TriangleID,
		const FVector3d& HitPoint,
		bool bUseNormalsOverlay = true);


	//! Given a point Position whose UV is unknown and a neighbor with known UV & Frame, 
	//! compute a UV for Position by projecting into the neighbor's tangent plane and rotating
	//! to the seed frame. Used to fill UVs at points that ExpMap front didn't reach.
	COTANGENTAPPCORE_API
	FVector2d PropagateUVFromNeighbor(
		const FVector3d& Position,
		const FVector2d& NbrUV, const UE::Geometry::FFrame3d& NbrFrame,
		const UE::Geometry::FFrame3d& SeedFrameIn);

}
