// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

// Free-standing helpers used by the GLTF/GLB paths in UGSAppImportMeshTool.
// Everything here is independent of the tool's state -- they take their inputs
// (Root, buffer blobs, FDynamicMesh3) as parameters -- so they live outside
// the tool .cpp to keep that file focused on tool plumbing.

#include "CoreMinimal.h"
#include "MatrixTypes.h"

#include "MeshIO/GLTFFormatData.h"

#include <vector>
#include <cstdint>


class UObject;
class UGSMaterial;
class UGSMaterialSet;
class UMaterialInterface;
namespace UE::Geometry { class FDynamicMesh3; }
namespace GS { struct OBJFormatData; }


namespace GSMeshImportUtils
{
	using FMatrix3d = UE::Geometry::FMatrix3d;


	// Resolve a GLTF accessor + bufferView into a typed pointer + element count.
	// Returns nullptr on validation failure or if the source bufferView uses
	// interleaved storage we don't currently support.
	template<typename ElemType>
	const ElemType* GetTypedAccessorPtr(
		const GS::GLTFFormatData::Root& InRoot,
		const std::vector<std::vector<uint8_t>>& Buffers,
		const GS::GLTFFormatData::Accessor& InAccessor,
		int ExpectedComponents,
		size_t& OutElementCount)
	{
		OutElementCount = 0;
		if (InAccessor.bufferView < 0 || InAccessor.bufferView >= (int)InRoot.bufferViews.size())
			return nullptr;
		const GS::GLTFFormatData::BufferView& BV = InRoot.bufferViews[InAccessor.bufferView];
		if (BV.buffer < 0 || BV.buffer >= (int)Buffers.size())
			return nullptr;
		const std::vector<uint8_t>& Buf = Buffers[BV.buffer];

		int ElemBytes = InAccessor.GetElementByteCount();
		if (ElemBytes != (int)sizeof(ElemType) * ExpectedComponents)
			return nullptr;
		if (BV.byteStride != 0 && BV.byteStride != ElemBytes)
			return nullptr;

		size_t StartOffset = (size_t)BV.byteOffset + (size_t)InAccessor.byteOffset;
		size_t TotalBytes = (size_t)InAccessor.count * (size_t)ElemBytes;
		if (StartOffset + TotalBytes > Buf.size())
			return nullptr;

		OutElementCount = (size_t)InAccessor.count;
		return reinterpret_cast<const ElemType*>(Buf.data() + StartOffset);
	}


	// Affine transform composed from a Node's matrix or TRS fields. Linear is
	// rotation+scale; Translation is the post-translation. Multiplication composes
	// "parent then child", matching the way scene-graph DFS accumulates state.
	struct GLTFAffine
	{
		FMatrix3d Linear = FMatrix3d::Identity();
		FVector3d Translation = FVector3d::Zero();

		FVector3d TransformPoint(const FVector3d& P) const { return Linear * P + Translation; }
		FVector3d TransformDirection(const FVector3d& V) const { return Linear * V; }

		GLTFAffine operator*(const GLTFAffine& Other) const
		{
			GLTFAffine R;
			R.Linear = Linear * Other.Linear;
			R.Translation = Linear * Other.Translation + Translation;
			return R;
		}
	};


	GLTFAffine NodeLocalTransform(const GS::GLTFFormatData::Node& N);

	// Find the first node in the active scene that references a mesh; return its
	// world transform and the resolved mesh index. Falls back to meshes[0] with
	// identity transform if no scene/node references a mesh.
	bool FindFirstMeshInstance(
		const GS::GLTFFormatData::Root& InRoot,
		int& OutMeshIdx,
		GLTFAffine& OutWorld);

	// Resolve a GLTF image to its raw encoded bytes (PNG/JPEG payload). Returns
	// false if the source can't be located. Handles bufferView (typical for GLB)
	// and external URI file references. data: URIs for images are not decoded
	// inline (would require base64 in the JSON path).
	bool LoadGLTFImageBytes(
		const GS::GLTFFormatData::Root& Root,
		const std::vector<std::vector<uint8_t>>& Buffers,
		const GS::GLTFFormatData::Image& Img,
		TArray64<uint8>& OutBytes);

	UGSMaterial* GLTFMaterialToGSMaterial(
		const GS::GLTFFormatData::Root& Root,
		const std::vector<std::vector<uint8_t>>& Buffers,
		const GS::GLTFFormatData::Material& Mat,
		UObject* Outer);

	// Build a GSMaterialSet from GLTF materials plus a per-MaterialID
	// UMaterialInterface array suitable for ConfigureMaterials. Returns null if
	// no usable materials. The mesh's MaterialID attribute is used to determine
	// which Root.materials entries are actually referenced.
	UGSMaterialSet* BuildMaterialsForImport_GLTF(
		const GS::GLTFFormatData::Root& R,
		const std::vector<std::vector<uint8_t>>& Buffers,
		const UE::Geometry::FDynamicMesh3& Mesh,
		UObject* Outer,
		TArray<UMaterialInterface*>& PreviewMaterialsOut);


	// How polygroups should be derived for an OBJ build. PerPolygon assigns one
	// group per source face; ConnectedComponents and UVIslands re-derive groups
	// from the resulting mesh after build. Numeric values are kept stable so the
	// tool's public EGSAppImportMeshGroupLayerType can cast directly to this.
	enum class EOBJGroupLayerMode : uint8
	{
		FromFile = 0,
		PerPolygon = 1,
		ConnectedComponents = 2,
		UVIslands = 3
	};

	struct OBJBuildOptions
	{
		bool bWeldVertices = false;
		EOBJGroupLayerMode GroupMode = EOBJGroupLayerMode::FromFile;
	};

	struct GLTFBuildOptions
	{
		bool bIgnoreColors = false;
		bool bIgnoreNormals = false;
		bool bIgnoreUVs = false;
		bool bWeldVertices = false;
	};


	// Convert a fully-loaded GS::OBJFormatData into an FDynamicMesh3 in UE units.
	// Applies VertexScale to each appended position. Returns false only if the
	// input is structurally unusable; an empty mesh is still a success.
	bool BuildDynamicMeshFromOBJ(
		const GS::OBJFormatData& OBJData,
		double VertexScale,
		const OBJBuildOptions& Opts,
		UE::Geometry::FDynamicMesh3& OutMesh);

	// Convert primitives of the chosen GLTF mesh into an FDynamicMesh3. World
	// transform from the scene-graph DFS is applied to vertices/normals during
	// build; VertexScale is folded in at the same time. Returns false if MeshIdx
	// is out of range or the mesh has no usable primitives.
	bool BuildDynamicMeshFromGLTFMesh(
		const GS::GLTFFormatData::Root& Root,
		const std::vector<std::vector<uint8_t>>& Buffers,
		int MeshIdx,
		const GLTFAffine& WorldXForm,
		double VertexScale,
		const GLTFBuildOptions& Opts,
		UE::Geometry::FDynamicMesh3& OutMesh);

} // namespace GSMeshImportUtils
