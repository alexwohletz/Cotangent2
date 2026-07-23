#pragma once

#include "CoreMinimal.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "FrameTypes.h"

namespace UE { namespace Geometry {
	template<class PointSetType> class TMeshLocalParam;
	struct FDynamicSubmesh3;
}}

namespace GS
{

//! Builds a submesh "decal" patch around a point on a base mesh. The patch is the
//! connected triangle ROI whose ExpMap UVs intersect the inscribed UV square of the
//! disc-of-radius-R, with UV0 on the resulting submesh mapping that square onto [0,1]^2.
//! Retains the local-param and submesh extractor so callers can later project per-pixel
//! data back to the source mesh.
class COTANGENTAPPCORE_API FMeshDecalROI
{
public:
	//! Submesh of the decal patch. UV0 covers the inscribed square as [0,1]^2.
	//! Vertex positions are copies of source-mesh positions (no offset applied).
	UE::Geometry::FDynamicMesh3 ROIMesh;

	//! Local ExpMap parameterization centered on the seed frame. Retained so callers
	//! can query UVs at any source-mesh vertex without recomputing.
	TSharedPtr<UE::Geometry::TMeshLocalParam<UE::Geometry::FDynamicMesh3>> Param;

	//! Submesh extractor that produced ROIMesh. Retained for the source<->submesh
	//! vid/tid maps used when projecting stamp data back to the source mesh.
	TSharedPtr<UE::Geometry::FDynamicSubmesh3> Submesh;

	//! Radius used for the latest Compute() call, in source-mesh units.
	double Radius = 0;

	//! Build the decal ROI around SeedTriID with the given pre-oriented SeedFrame.
	//! InRadius is in source-mesh units; the caller is responsible for any world<->local
	//! scale conversion. Returns true on success and populates the members above; on
	//! false the members are left in their reset state.
	bool Compute(
		const UE::Geometry::FDynamicMesh3& Mesh,
		int SeedTriID,
		const UE::Geometry::FFrame3d& SeedFrame,
		double InRadius);

	void Reset();
};

}
