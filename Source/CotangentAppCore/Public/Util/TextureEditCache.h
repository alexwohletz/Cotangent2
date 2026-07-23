#pragma once

#include "CoreMinimal.h"

#include "InteractiveToolChange.h"

#include "Sampling/SurfaceTexelSampling.h"
#include "Spatial/SparseDynamicPointOctree3.h"
#include "IntVectorTypes.h"

namespace UE { namespace Geometry { class FDynamicMesh3; } }
namespace GS { class SubGridMask2; }


/**
 * Per-target cache built once per stroke session: UV-space topology, surface texel sampling,
 * 3D point octree of texel positions, and a triangle->UVIsland map. Mirrors FSurfaceTexelCache
 * from the editor tool. When FilterMaterialID is non-negative, triangles whose mesh MaterialID
 * doesn't match are excluded from the sampling (so that paint into the active slot's texture
 * doesn't bleed UVs from other material slots).
 */
class COTANGENTAPPCORE_API FCTTexturePaintSurfaceCache
{
public:
	GS::SurfaceTexelSampling Sampling;

	const UE::Geometry::FDynamicMesh3* Mesh = nullptr;
	UE::Geometry::FSparseDynamicPointOctree3 Octree;
	TArray<int32> TriUVIslandIndex;

	int Initialize(const UE::Geometry::FDynamicMesh3* MeshIn, UE::Geometry::FVector2i ImageSize, int UVLayerIndex, int FilterMaterialID = -1);

	void ProcessTexelsInRadius(GS::Vector3d Center, double Radius,
		TFunctionRef<void(int PointIndex, const GS::TexelPoint3d& Point)> ProcessPointFunc,
		TArray<int32>& TmpQueryBuffer,
		TArray<const UE::Geometry::FSparsePointOctreeCell*>& TmpOctreeQueryCache) const;
};


/**
 * Composite cache for runtime texture-edit tools. Bundles the surface-texel/UV-island
 * acceleration structure (SurfaceCache), the texel color cache used for stroke deltas
 * (ColorCache), and a per-tile dirty-mask used to push CPU->GPU updates (UpdateTracker).
 * One Initialize() call rebuilds all three from the active paint state; Reset() clears them.
 */
class COTANGENTAPPCORE_API FTextureEditCache
{
public:
	FTextureEditCache();
	~FTextureEditCache();

	TSharedPtr<FCTTexturePaintSurfaceCache> SurfaceCache;
	TSharedPtr<GS::SurfaceTexelColorCache> ColorCache;
	TSharedPtr<GS::SubGridMask2> UpdateTracker;

	//! Build all three caches from the active paint state. Returns < 0 on failure
	//! (mirrors FCTTexturePaintSurfaceCache::Initialize), in which case the caches are
	//! reset and the caller should treat the target as un-editable until the next call.
	//! SourceTextureBuffer is assumed to be a row-major BGRA byte buffer of size
	//! ImageDimensions; each pixel is converted to linear via bSourceIsSRGB to seed
	//! ColorCache. UpdateTrackerCellSize controls the dirty-mask tile size.
	int Initialize(
		const UE::Geometry::FDynamicMesh3* Mesh,
		UE::Geometry::FVector2i ImageDimensions,
		const TArray<FColor>& SourceTextureBuffer,
		bool bSourceIsSRGB,
		int FilterMaterialID = -1,
		int UVLayerIndex = 0,
		int UpdateTrackerCellSize = 64);

	void Reset();
};


/**
 * Per-edit record of (texel point ID, before color, after color) for every texel touched
 * by a single texture-edit operation. The delta is sufficient to reproduce or revert the
 * color edit against an FTextureEditCache + the matching CPU texture buffer; it does not
 * carry the surface/UV cache state itself, which is owned by the tool.
 */
class COTANGENTAPPCORE_API FTextureEditDelta
{
public:
	struct FPointEdit
	{
		int PointID;
		FLinearColor InitialColor;
		FLinearColor FinalColor;
	};
	TArray<FPointEdit> Edits;

	bool IsEmpty() const { return Edits.Num() == 0; }
	int Num() const { return Edits.Num(); }
	void Reserve(int N) { Edits.Reserve(N); }

	void RecordEdit(int PointID, const FLinearColor& InitialColor, const FLinearColor& FinalColor);

	//! Replay the delta into Cache.ColorCache and TextureBuffer. When bRevert is true,
	//! restores InitialColor at each point; otherwise restores FinalColor. Caller is
	//! responsible for pushing GPU updates after (e.g. PushFullImageUpdate).
	void Apply(FTextureEditCache& Cache, TArray<FColor>& TextureBuffer,
		int TextureWidth, bool bIsSRGB, bool bRevert) const;
};


/**
 * FToolCommandChange wrapper for FTextureEditDelta. Dispatches Apply/Revert against
 * a UCTRuntimeBaseTextureEditTool target, which forwards to its
 * UCTRuntimeBaseTextureEditTool::ApplyTextureEditDelta() override.
 */
class COTANGENTAPPCORE_API FTextureEditChange : public FToolCommandChange
{
public:
	FTextureEditDelta Delta;

	virtual void Apply(UObject* Object) override;
	virtual void Revert(UObject* Object) override;
	virtual FString ToString() const override { return TEXT("FTextureEditChange"); }
};
