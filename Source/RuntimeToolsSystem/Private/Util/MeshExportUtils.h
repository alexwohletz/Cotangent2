// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

// Free-standing helpers used by the GLB export path in UGSAppExportMeshesTool.
// Everything here is independent of the tool's state -- they take an
// FDynamicMesh3 + UGSMaterialSet directly -- so they live outside the tool .cpp
// to keep that file focused on tool plumbing.

#include "CoreMinimal.h"

#include "MeshIO/GLTFFormatData.h"

#include <cstdint>
#include <vector>


class UGSMaterialSet;
struct FImage;
namespace UE::Geometry { class FDynamicMesh3; }
namespace GS { class GSErrorSet; }


namespace GSMeshExportUtils
{
	// In-memory bundle of a parsed/built glTF document plus its single binary blob.
	// Matches the (Root, BinaryBlob) pair that GS::GLBWriter::WriteGLB accepts.
	struct FGLTFScene
	{
		GS::GLTFFormatData::Root Root;
		std::vector<uint8_t> Bin;
	};

	enum class EExportImageFormat : uint8
	{
		PNG,
		JPEG
	};

	struct FMeshToGLTFOptions
	{
		// When true and MaterialSet is non-null, triangles are grouped into one
		// Primitive per MaterialID and each used UGSMaterial is emitted as a glTF
		// Material with PBR factors + an embedded base-color texture.
		bool bIncludeMaterials = true;

		// Encoding used when embedding base-color textures inside the GLB. JPEG is
		// much smaller for photographic albedos; PNG is lossless.
		EExportImageFormat ImageFormat = EExportImageFormat::JPEG;
	};


	// Per-corner vertex record produced by BuildExportMeshBuffersFromDynamicMesh.
	// Positions/normals/UVs are pre-split across UV and normal seams: triangles
	// that meet at a seam reference distinct FExportVertex entries so per-corner
	// attribute values survive into formats (like glTF) that do not allow split
	// attributes on a shared index.
	struct FExportVertex
	{
		FVector3f Position = FVector3f::ZeroVector;
		FVector3f Normal = FVector3f(0, 0, 1);
		FVector2f UV = FVector2f::ZeroVector;
	};

	struct FExportMeshBuffers
	{
		// Unique per-corner vertices (positions + per-corner normals/UVs).
		TArray<FExportVertex> Vertices;
		// Triangle index list, 3 indices per triangle, indexing into Vertices.
		TArray<uint32> Indices;
		// One per triangle (same order as Indices/3). -1 if the source mesh has
		// no MaterialID attribute.
		TArray<int32> TriMaterialIDs;
	};


	// Encode a UE FImage to PNG or JPEG bytes using the engine's ImageWrapper module.
	// Returns false on empty input or compression failure. The input is normalized
	// to BGRA8 sRGB before encoding.
	bool EncodeFImage(const FImage& InImage, EExportImageFormat Format, std::vector<uint8_t>& OutBytes);

	// glTF MIME string ("image/png" / "image/jpeg") for an encoded image format.
	const char* GetImageMimeType(EExportImageFormat Format);


	// Walk InMesh's triangles and split vertices wherever the per-corner overlay
	// attribute (PrimaryNormals, UV Channel 0) differs from a previously emitted
	// reference to the same source vertex. Equivalent in spirit to
	// GS::InitializeRenderBuffersFromMesh_LocalOptimize, but consumes FDynamicMesh3
	// directly (no DenseMesh round-trip) and uses a hash map keyed on
	// (sourceVID, normalElemID, uvElemID) to get correct seam handling without
	// relying on an LRU window.
	//
	// Corners that fall on a triangle the overlay hasn't tagged (IsSetTriangle==false)
	// get a synthesized face-normal / zero-UV fallback; those fallback vertices are
	// kept unique per triangle so they don't merge unrelated face normals.
	void BuildExportMeshBuffersFromDynamicMesh(
		const UE::Geometry::FDynamicMesh3& InMesh,
		FExportMeshBuffers& OutBuffers);


	// Convert an FDynamicMesh3 (with optional UGSMaterialSet) into a glTF Root +
	// matching binary blob. Vertices are un-shared across UV/normal seams via
	// BuildExportMeshBuffersFromDynamicMesh. Triangles are grouped into one
	// Primitive per MaterialID when Options.bIncludeMaterials is set.
	//
	// Returns false (and appends to Errors) if the mesh is empty. Material/texture
	// failures are non-fatal -- they downgrade to per-material warnings.
	bool ConvertMeshToGLTFScene(
		const UE::Geometry::FDynamicMesh3& InMesh,
		const UGSMaterialSet* MaterialSet,
		const FMeshToGLTFOptions& Options,
		FGLTFScene& OutScene,
		GS::GSErrorSet& Errors);


	// Write an already-built FGLTFScene out as a self-contained .glb file. Wraps
	// GS::GLBWriter::WriteGLB.
	bool WriteGLTFSceneToGLB(const FGLTFScene& Scene, const FString& OutPath);
}
