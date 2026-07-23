#pragma once

#include "CoreMinimal.h"
#include "ModelingOperators.h"

class FProgressCancel;
namespace UE::Geometry { class FDynamicMesh3; }


/**
 * FCTAutoUVOp generates a UV parameterization on the primary UV overlay of the input mesh using
 * FPatchBasedMeshUVGenerator. When bRegenerateUnsetOnly is true, it leaves existing UV triangles
 * alone and only fills in regions whose triangles have no UV assignment; each connected region of
 * unset triangles is parameterized independently with TargetPatchCount scaled by the region's
 * fraction of total mesh area (floored at 3).
 */
class COTANGENTAPPCORE_API FCTAutoUVOp : public UE::Geometry::FDynamicMeshOperator
{
public:
	virtual ~FCTAutoUVOp() {}

	TSharedPtr<const UE::Geometry::FDynamicMesh3, ESPMode::ThreadSafe> SourceMesh;

	int32 TargetPatchCount = 100;
	double PatchNormalWeight = 1.0;
	int32 NormalSmoothingRounds = 5;
	double NormalSmoothingAlpha = 0.25;
	double MergingThreshold = 1.5;
	double MaxNormalDeviationDeg = 45.0;
	bool bRegenerateUnsetOnly = false;

	const UE::Geometry::FDynamicMesh3* GetResultMesh() const { return ResultMesh.Get(); }

	virtual void CalculateResult(FProgressCancel* Progress) override;
	virtual bool CalculateResultInPlace(UE::Geometry::FDynamicMesh3& EditMesh, FProgressCancel* Progress);
};
