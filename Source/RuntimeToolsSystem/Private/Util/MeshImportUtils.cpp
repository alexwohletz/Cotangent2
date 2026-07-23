// Copyright Gradientspace Corp. All Rights Reserved.
#include "Util/MeshImportUtils.h"

#include "Core/UEVersionCompat.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/Operations/MergeCoincidentMeshEdges.h"
#include "Polygroups/PolygroupsGenerator.h"
#include "CompGeom/PolygonTriangulation.h"
#include "Quaternion.h"

#include "MeshIO/OBJReader.h"
#include "MeshIO/MTLFormatData.h"

#include "MeshScene/GSMaterial.h"
#include "MeshScene/GSSceneSubsystem.h"

#include "GSToolsSystem.h"

#ifdef LoadImage
#undef LoadImage
#endif
#include "ImageUtils.h"
#include "ImageCore.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "Math/GSIndex2.h"
#include "Core/FunctionRef.h"

#include <array>
#include <string>
#include <utility>
#include <unordered_map>
#include <functional>


using namespace UE::Geometry;


namespace
{
	// Maps (source_attrib_index, vertex_index) -> overlay_element_index.
	// OBJ overlays share elements where the same source attribute index is reused
	// for the same mesh vertex, but split when a vertex's index varies across
	// faces (i.e. seams).
	struct GSAppTriVertexAttribBuilder
	{
		std::unordered_map<GS::Index2i, int> AttribVertMap;
		// Owns the callable (std::function, not GS::FunctionRef). The builder outlives the
		// constructor call that creates it, but the lambdas passed in are temporaries that die
		// at the end of that statement - a non-owning FunctionRef would dangle and (in optimized
		// builds, where the stack slot is reused) crash when invoked later from GetElementID.
		std::function<int(int)> AppendSourceAttribToOverlayFunc;

		GSAppTriVertexAttribBuilder(std::function<int(int)> AppendSourceAttribToOverlayFuncIn)
			: AppendSourceAttribToOverlayFunc(std::move(AppendSourceAttribToOverlayFuncIn)) {}

		int GetElementID(int SourceAttribIndex, int VertexIndex)
		{
			GS::Index2i Key(SourceAttribIndex, VertexIndex);
			auto found = AttribVertMap.find(Key);
			if (found != AttribVertMap.end())
				return found->second;

			int NewElementIndex = AppendSourceAttribToOverlayFunc(SourceAttribIndex);
			AttribVertMap.insert(
				std::pair<GS::Index2i, int>(GS::Index2i(SourceAttribIndex, VertexIndex), NewElementIndex));
			return NewElementIndex;
		}
	};
}


namespace GSMeshImportUtils
{

GLTFAffine NodeLocalTransform(const GS::GLTFFormatData::Node& N)
{
	GLTFAffine T;
	if (N.matrix.has_value()) {
		const std::array<double, 16>& M = *N.matrix;
		// glTF stores 4x4 column-major; rows are M[col*4 + row]
		T.Linear = FMatrix3d(
			M[0], M[4], M[8],
			M[1], M[5], M[9],
			M[2], M[6], M[10]);
		T.Translation = FVector3d(M[12], M[13], M[14]);
		return T;
	}
	FMatrix3d S = FMatrix3d::Identity();
	if (N.scale.has_value()) {
		const std::array<double, 3>& Sc = *N.scale;
		S = FMatrix3d(FVector3d(Sc[0], 0, 0), FVector3d(0, Sc[1], 0), FVector3d(0, 0, Sc[2]), false);
	}
	FMatrix3d R = FMatrix3d::Identity();
	if (N.rotation.has_value()) {
		const std::array<double, 4>& Q = *N.rotation;
		FQuaterniond Quat(Q[0], Q[1], Q[2], Q[3]);
		Quat.Normalize();
		R = Quat.ToRotationMatrix();
	}
	T.Linear = R * S;
	if (N.translation.has_value()) {
		const std::array<double, 3>& Tr = *N.translation;
		T.Translation = FVector3d(Tr[0], Tr[1], Tr[2]);
	}
	return T;
}


bool FindFirstMeshInstance(
	const GS::GLTFFormatData::Root& InRoot,
	int& OutMeshIdx,
	GLTFAffine& OutWorld)
{
	OutMeshIdx = -1;
	OutWorld = GLTFAffine{};

	if (!InRoot.scenes.empty() && !InRoot.meshes.empty()) {
		int SceneIdx = InRoot.scene.value_or(0);
		if (SceneIdx < 0 || SceneIdx >= (int)InRoot.scenes.size()) SceneIdx = 0;

		// Iterative DFS so deeply-nested scene graphs can't blow the stack.
		// We push (NodeIndex, AccumulatedWorld) and pop in LIFO order, walking
		// children in source order by reversing them on push.
		std::vector<std::pair<int, GLTFAffine>> Stack;
		for (auto it = InRoot.scenes[SceneIdx].nodes.rbegin();
			 it != InRoot.scenes[SceneIdx].nodes.rend(); ++it) {
			Stack.emplace_back(*it, GLTFAffine{});
		}
		while (!Stack.empty()) {
			int NodeIndex = Stack.back().first;
			GLTFAffine Parent = Stack.back().second;
			Stack.pop_back();
			if (NodeIndex < 0 || NodeIndex >= (int)InRoot.nodes.size()) continue;
			const GS::GLTFFormatData::Node& N = InRoot.nodes[NodeIndex];
			GLTFAffine World = Parent * NodeLocalTransform(N);
			if (N.mesh.has_value()) {
				int MeshIdx = *N.mesh;
				if (MeshIdx >= 0 && MeshIdx < (int)InRoot.meshes.size()) {
					OutMeshIdx = MeshIdx;
					OutWorld = World;
					return true;
				}
			}
			for (auto it = N.children.rbegin(); it != N.children.rend(); ++it) {
				Stack.emplace_back(*it, World);
			}
		}
	}

	// Fall back to first mesh in the table when there's no scene graph.
	if (!InRoot.meshes.empty()) {
		OutMeshIdx = 0;
		return true;
	}
	return false;
}


bool LoadGLTFImageBytes(
	const GS::GLTFFormatData::Root& Root,
	const std::vector<std::vector<uint8_t>>& Buffers,
	const GS::GLTFFormatData::Image& Img,
	TArray64<uint8>& OutBytes)
{
	OutBytes.Reset();

	// Preferred: image data lives inside a bufferView. Common for GLB and
	// for embedded gltf data URIs already decoded by the reader.
	if (Img.bufferView.has_value())
	{
		int BVIdx = *Img.bufferView;
		if (BVIdx >= 0 && BVIdx < (int)Root.bufferViews.size())
		{
			const GS::GLTFFormatData::BufferView& BV = Root.bufferViews[BVIdx];
			if (BV.buffer >= 0 && BV.buffer < (int)Buffers.size())
			{
				const std::vector<uint8_t>& Buf = Buffers[BV.buffer];
				size_t Start = (size_t)BV.byteOffset;
				size_t End = Start + (size_t)BV.byteLength;
				if (End <= Buf.size())
				{
					OutBytes.SetNumUninitialized((int64)BV.byteLength);
					FMemory::Memcpy(OutBytes.GetData(), Buf.data() + Start, BV.byteLength);
					return true;
				}
			}
		}
		return false;
	}

	// Otherwise the image references an external file via URI (or a base64
	// data URI). Only handle the external-file case here -- data URIs in
	// .gltf JSON are uncommon for images, and would require base64 decoding
	// inline; leave that as a follow-up.
	if (Img.uri.has_value())
	{
		const std::string& URI = *Img.uri;
		if (URI.rfind("data:", 0) == 0)
			return false;
		FString URIStr = UTF8_TO_TCHAR(URI.c_str());
		FString RootDir = UTF8_TO_TCHAR(Root.RootPath.c_str());
		FString FullPath = FPaths::IsRelative(URIStr) ? FPaths::Combine(RootDir, URIStr) : URIStr;
		return FFileHelper::LoadFileToArray(OutBytes, *FullPath);
	}

	return false;
}


UGSMaterial* GLTFMaterialToGSMaterial(
	const GS::GLTFFormatData::Root& Root,
	const std::vector<std::vector<uint8_t>>& Buffers,
	const GS::GLTFFormatData::Material& Mat,
	UObject* Outer)
{
	using namespace GS::GLTFFormatData;
	UGSMaterial* GSMat = NewObject<UGSMaterial>(Outer);
	GSMat->Name = Mat.name.has_value() ? FString(UTF8_TO_TCHAR(Mat.name->c_str())) : FString();
	GSMat->MaterialType = EGSMaterialType::BaseColorOnly;

	if (Mat.pbrMetallicRoughness.has_value())
	{
		const PBRMetallicRoughness& PBR = *Mat.pbrMetallicRoughness;
		GSMat->Metallic = (float)PBR.metallicFactor.value_or(1.0);   // glTF default = 1
		GSMat->Roughness = (float)PBR.roughnessFactor.value_or(1.0); // glTF default = 1

		// Load the base color texture, if any. baseColorFactor (RGBA tint)
		// is currently not modulated in -- GSMaterial has no tint field,
		// and the texture's own colors typically dominate.
		if (PBR.baseColorTexture.has_value())
		{
			int TexIdx = PBR.baseColorTexture->index;
			if (TexIdx >= 0 && TexIdx < (int)Root.textures.size())
			{
				const Texture& Tex = Root.textures[TexIdx];
				if (Tex.source.has_value())
				{
					int ImgIdx = *Tex.source;
					if (ImgIdx >= 0 && ImgIdx < (int)Root.images.size())
					{
						TArray64<uint8> ImageBytes;
						if (LoadGLTFImageBytes(Root, Buffers, Root.images[ImgIdx], ImageBytes)
							&& ImageBytes.Num() > 0)
						{
							FImageUtils::DecompressImage(ImageBytes.GetData(), ImageBytes.Num(), GSMat->BaseColor);
						}
					}
				}
			}
		}
	}
	return GSMat;
}


UGSMaterialSet* BuildMaterialsForImport_GLTF(
	const GS::GLTFFormatData::Root& R,
	const std::vector<std::vector<uint8_t>>& Buffers,
	const FDynamicMesh3& Mesh,
	UObject* Outer,
	TArray<UMaterialInterface*>& PreviewMaterialsOut)
{
	PreviewMaterialsOut.Reset();
	if (R.materials.empty())
		return nullptr;

	const FDynamicMeshMaterialAttribute* MatIDAttrib =
		Mesh.HasAttributes() ? Mesh.Attributes()->GetMaterialID() : nullptr;
	if (!MatIDAttrib)
		return nullptr;

	// Collect MaterialIDs actually used by the mesh (matches OBJ path).
	TSet<int32> UsedMatIDs;
	int32 MaxMatID = -1;
	for (int tid : Mesh.TriangleIndicesItr())
	{
		int32 MID = MatIDAttrib->GetValue(tid);
		if (MID >= 0)
		{
			UsedMatIDs.Add(MID);
			if (MID > MaxMatID) MaxMatID = MID;
		}
	}
	if (UsedMatIDs.Num() == 0 || MaxMatID < 0)
		return nullptr;

	// Convert each used GLTF material into a GSMaterial entry; MID maps
	// 1:1 onto Root.materials, so no name-based dedup is needed.
	UGSMaterialSet* MaterialSet = NewObject<UGSMaterialSet>(Outer);
	TMap<int32, int32> GLTFIdxToGSIdx;
	TArray<UMaterialInterface*> GSMaterialInstances;
	for (int32 MID : UsedMatIDs)
	{
		if (MID < 0 || MID >= (int32)R.materials.size())
			continue;
		UGSMaterial* GSMat = GLTFMaterialToGSMaterial(R, Buffers, R.materials[MID], MaterialSet);
		int32 GSIdx = MaterialSet->Materials.Add(GSMat);
		GLTFIdxToGSIdx.Add(MID, GSIdx);
		UMaterialInterface* MInst = UGSSceneSubsystem::Get()->CreateMaterialInstance(GSMat);
		GSMaterialInstances.Add(MInst ? MInst : GS::GetDefaultMeshMaterial());
	}
	if (MaterialSet->Materials.Num() == 0)
		return nullptr;

	// Cover [0..MaxMatID] with default-material slots, then fill the ones we
	// know about. PreviewMesh indexes by MaterialID directly.
	UMaterialInterface* DefaultMat = GS::GetDefaultMeshMaterial();
	PreviewMaterialsOut.Init(DefaultMat, MaxMatID + 1);
	for (const TPair<int32, int32>& Pair : GLTFIdxToGSIdx)
	{
		PreviewMaterialsOut[Pair.Key] = GSMaterialInstances[Pair.Value];
	}

	return MaterialSet;
}


bool BuildDynamicMeshFromOBJ(
	const GS::OBJFormatData& OBJData,
	double VertexScale,
	const OBJBuildOptions& Opts,
	FDynamicMesh3& OutMesh)
{
	using namespace GS;

	FDynamicMesh3 Mesh;
	Mesh.EnableTriangleGroups();

	Mesh.EnableAttributes();
	FDynamicMeshUVOverlay* UVLayer = Mesh.Attributes()->GetUVLayer(0);
	FDynamicMeshNormalOverlay* NormalLayer = Mesh.Attributes()->PrimaryNormals();

	const bool bHaveColors = (OBJData.VertexColors.size() == OBJData.VertexPositions.size());
	if (bHaveColors)
		Mesh.Attributes()->EnablePrimaryColors();

	Mesh.Attributes()->EnableMaterialID();
	FDynamicMeshMaterialAttribute* MaterialIDAttrib = Mesh.Attributes()->GetMaterialID();

	const int NumVertices = (int)OBJData.VertexPositions.size();
	for (Vector3d v : OBJData.VertexPositions)
	{
		Mesh.AppendVertex(VertexScale * v);
	}

	const int NumNormals = (int)OBJData.Normals.size();
	const bool bHaveNormals = (NumNormals > 0);
	GSAppTriVertexAttribBuilder NormalBuilder(
		[&](int SourceAttribIndex) {
			if (SourceAttribIndex < 0 || SourceAttribIndex >= NumNormals) return -1;
			Vector3d n = OBJData.Normals[SourceAttribIndex];
			return NormalLayer->AppendElement((Vector3f)n);
	});

	const int NumUVs = (int)OBJData.UVs.size();
	const bool bHaveUVs = (NumUVs > 0);
	GSAppTriVertexAttribBuilder UVBuilder(
		[&](int SourceAttribIndex) {
			if (SourceAttribIndex < 0 || SourceAttribIndex >= NumUVs) return -1;
			Vector2d uv = OBJData.UVs[SourceAttribIndex];
			return UVLayer->AppendElement((Vector2f)uv);
	});

	std::vector<int> NormalElements, UVElements;
	NormalElements.reserve(64); UVElements.reserve(64);
	TArray<FVector3d> Polygon;
	Polygon.Reserve(64);
	TArray<FIndex3i> PolygonTris;
	PolygonTris.Reserve(64);

	int FaceIndex = 0;
	for (const OBJFace& FaceInfo : OBJData.FaceStream)
	{
		const int* Positions = nullptr;
		const int* Normals = nullptr;
		const int* UVs = nullptr;
		int NV = 0;
		if (FaceInfo.FaceType == 0)
		{
			const OBJTriangle& TriData = OBJData.Triangles[FaceInfo.FaceIndex];
			Positions = TriData.Positions.AsPointer();
			Normals = TriData.Normals.AsPointer();
			UVs = TriData.UVs.AsPointer();
			NV = 3;
		}
		else if (FaceInfo.FaceType == 1)
		{
			const OBJQuad& QuadData = OBJData.Quads[FaceInfo.FaceIndex];
			Positions = QuadData.Positions.AsPointer();
			Normals = QuadData.Normals.AsPointer();
			UVs = QuadData.UVs.AsPointer();
			NV = 4;
		}
		else if (FaceInfo.FaceType == 2)
		{
			const OBJPolygon& PolyData = OBJData.Polygons[FaceInfo.FaceIndex];
			Positions = (const int*)&PolyData.Positions[0];
			Normals = (const int*)&PolyData.Normals[0];
			UVs = (const int*)&PolyData.UVs[0];
			NV = (int)PolyData.Positions.size();
		}

		bool bPositionsOK = true;
		for (int j = 0; j < NV && bPositionsOK; ++j)
			bPositionsOK = bPositionsOK && Mesh.IsVertex(Positions[j]);
		if (!bPositionsOK) continue;

		NormalElements.resize(NV);
		bool bNormalsOK = bHaveNormals;
		for (int j = 0; j < NV && bNormalsOK; ++j)
		{
			NormalElements[j] = NormalBuilder.GetElementID(Normals[j], Positions[j]);
			bNormalsOK = bNormalsOK && NormalElements[j] >= 0;
		}

		UVElements.resize(NV);
		bool bUVsOK = bHaveUVs;
		for (int j = 0; j < NV && bUVsOK; ++j)
		{
			UVElements[j] = UVBuilder.GetElementID(UVs[j], Positions[j]);
			bUVsOK = bUVsOK && UVElements[j] >= 0;
		}

		const int UseGroupID = (Opts.GroupMode == EOBJGroupLayerMode::PerPolygon) ? FaceIndex : FaceInfo.GroupID;
		const int32 UseMaterialID = FMath::Clamp(FaceInfo.MaterialID, 0, 64);

		if (NV == 3)
		{
			int tid = Mesh.AppendTriangle(FIndex3i(Positions[0], Positions[1], Positions[2]), UseGroupID);
			if (tid >= 0)
			{
				if (bNormalsOK)
					NormalLayer->SetTriangle(tid, FIndex3i(NormalElements[0], NormalElements[1], NormalElements[2]));
				if (bUVsOK)
					UVLayer->SetTriangle(tid, FIndex3i(UVElements[0], UVElements[1], UVElements[2]));
				MaterialIDAttrib->SetValue(tid, UseMaterialID);
			}
		}
		else if (NV == 4)
		{
			int ta = Mesh.AppendTriangle(FIndex3i(Positions[0], Positions[1], Positions[2]), UseGroupID);
			if (ta >= 0)
			{
				if (bNormalsOK)
					NormalLayer->SetTriangle(ta, FIndex3i(NormalElements[0], NormalElements[1], NormalElements[2]));
				if (bUVsOK)
					UVLayer->SetTriangle(ta, FIndex3i(UVElements[0], UVElements[1], UVElements[2]));
				MaterialIDAttrib->SetValue(ta, UseMaterialID);
			}
			int tb = Mesh.AppendTriangle(FIndex3i(Positions[0], Positions[2], Positions[3]), UseGroupID);
			if (tb >= 0)
			{
				if (bNormalsOK)
					NormalLayer->SetTriangle(tb, FIndex3i(NormalElements[0], NormalElements[2], NormalElements[3]));
				if (bUVsOK)
					UVLayer->SetTriangle(tb, FIndex3i(UVElements[0], UVElements[2], UVElements[3]));
				MaterialIDAttrib->SetValue(tb, UseMaterialID);
			}
		}
		else if (NV > 4)
		{
			GSUE::TArraySetNum(Polygon, NV, false);
			for (int i = 0; i < NV; ++i)
				Polygon[i] = Mesh.GetVertex(Positions[i]);

			PolygonTris.Reset();
			PolygonTriangulation::TriangulateSimplePolygon<double>(Polygon, PolygonTris, false);
			const int NT = PolygonTris.Num();
			for (int ti = 0; ti < NT; ++ti)
			{
				FIndex3i PolygonTri = PolygonTris[ti];

				FIndex3i MeshTri(Positions[PolygonTri.A], Positions[PolygonTri.B], Positions[PolygonTri.C]);
				int tid = Mesh.AppendTriangle(MeshTri, UseGroupID);
				if (tid >= 0)
				{
					if (bNormalsOK)
						NormalLayer->SetTriangle(tid, FIndex3i(NormalElements[PolygonTri.A], NormalElements[PolygonTri.B], NormalElements[PolygonTri.C]));
					if (bUVsOK)
						UVLayer->SetTriangle(tid, FIndex3i(UVElements[PolygonTri.A], UVElements[PolygonTri.B], UVElements[PolygonTri.C]));
					MaterialIDAttrib->SetValue(tid, UseMaterialID);
				}
			}
		}

		FaceIndex++;
	}

	// colors are per-vertex so they can be mapped directly
	if (bHaveColors)
	{
		FDynamicMeshColorOverlay* PrimaryColors = Mesh.Attributes()->PrimaryColors();
		for (int k = 0; k < NumVertices; ++k)
			PrimaryColors->AppendElement((FVector3f)OBJData.VertexColors[k]);
		for (int tid : Mesh.TriangleIndicesItr())
		{
			FIndex3i Tri = Mesh.GetTriangle(tid);
			PrimaryColors->SetTriangle(tid, Tri);
		}
	}

	if (Opts.bWeldVertices)
	{
		FMergeCoincidentMeshEdges Welder(&Mesh);
		Welder.bWeldAttrsOnMergedEdges = true;
		Welder.Apply();
		Mesh.CompactInPlace();
	}

	// Regenerate polygroups for the modes that need a finished mesh to derive from.
	if (Opts.GroupMode != EOBJGroupLayerMode::FromFile && Opts.GroupMode != EOBJGroupLayerMode::PerPolygon)
	{
		FPolygroupsGenerator Generator(&Mesh);
		Generator.bApplyPostProcessing = false;
		if (Opts.GroupMode == EOBJGroupLayerMode::ConnectedComponents)
		{
			Generator.FindPolygroupsFromConnectedTris();
		}
		else if (Opts.GroupMode == EOBJGroupLayerMode::UVIslands)
		{
			if (bHaveUVs)
				Generator.FindPolygroupsFromUVIslands(0);
			else
				Generator.FindPolygroupsFromConnectedTris();
		}
	}

	OutMesh = MoveTemp(Mesh);
	return true;
}


bool BuildDynamicMeshFromGLTFMesh(
	const GS::GLTFFormatData::Root& Root,
	const std::vector<std::vector<uint8_t>>& Buffers,
	int MeshIdx,
	const GLTFAffine& WorldXForm,
	double VertexScale,
	const GLTFBuildOptions& Opts,
	FDynamicMesh3& OutMesh)
{
	// Don't bring in the entire GLTFFormatData namespace -- its `Mesh` type name
	// would collide with the local FDynamicMesh3 variable below.
	using GS::GLTFFormatData::Primitive;
	using GS::GLTFFormatData::Accessor;
	using GS::GLTFFormatData::EPrimitiveMode;
	using GS::GLTFFormatData::EComponentType;
	using GS::GLTFFormatData::EElementType;
	using GS::GLTFFormatData::MeshAttribute_Position;
	using GS::GLTFFormatData::MeshAttribute_Normal;
	using GS::GLTFFormatData::MeshAttribute_UVPrefix;
	using GS::GLTFFormatData::MeshAttribute_ColorPrefix;
	using GLTFMeshType = GS::GLTFFormatData::Mesh;

	if (MeshIdx < 0 || MeshIdx >= (int)Root.meshes.size())
		return false;

	FDynamicMesh3 Mesh;
	Mesh.EnableTriangleGroups();
	Mesh.EnableAttributes();
	FDynamicMeshUVOverlay* UVLayer = Mesh.Attributes()->GetUVLayer(0);
	FDynamicMeshNormalOverlay* NormalLayer = Mesh.Attributes()->PrimaryNormals();

	Mesh.Attributes()->EnableMaterialID();
	FDynamicMeshMaterialAttribute* MaterialIDAttrib = Mesh.Attributes()->GetMaterialID();

	bool bAnyColors = false;

	// Per-primitive bookkeeping. Records the vertex range each primitive actually
	// contributed (zero-length if the primitive was rejected). Used by the color
	// overlay pass below so it stays in sync with the vertex layout produced by
	// the main loop.
	struct PrimRecord
	{
		int VertexBase = 0;
		int VertexCount = 0;
		const float* ColorBuf = nullptr;
		int ColorComponents = 0;
	};
	std::vector<PrimRecord> PrimRecords;

	const GLTFMeshType& GLTFMesh = Root.meshes[MeshIdx];
	PrimRecords.resize(GLTFMesh.primitives.size());

	// Walk all primitives in the chosen mesh, appending each into the output
	// FDynamicMesh3. PrimitiveIndex doubles as the Polygroup ID so each prim
	// is a separate group.
	int PrimitiveIndex = 0;
	for (const Primitive& Prim : GLTFMesh.primitives)
	{
		if (Prim.mode != EPrimitiveMode::Triangles) {
			++PrimitiveIndex;
			continue; // unsupported topology, skip
		}

		auto position_it = Prim.attributes.find(MeshAttribute_Position);
		if (position_it == Prim.attributes.end()) { ++PrimitiveIndex; continue; }
		int PosAccIdx = position_it->second;
		if (PosAccIdx < 0 || PosAccIdx >= (int)Root.accessors.size()) { ++PrimitiveIndex; continue; }
		const Accessor& PosA = Root.accessors[PosAccIdx];
		size_t NumVerts = 0;
		const float* PosBuf = GetTypedAccessorPtr<float>(Root, Buffers, PosA, 3, NumVerts);
		if (PosBuf == nullptr) { ++PrimitiveIndex; continue; }

		const float* NormalBuf = nullptr;
		if (!Opts.bIgnoreNormals) {
			auto it = Prim.attributes.find(MeshAttribute_Normal);
			if (it != Prim.attributes.end()) {
				int Idx = it->second;
				if (Idx >= 0 && Idx < (int)Root.accessors.size()) {
					size_t NN = 0;
					const float* NB = GetTypedAccessorPtr<float>(Root, Buffers, Root.accessors[Idx], 3, NN);
					if (NB != nullptr && NN == NumVerts) NormalBuf = NB;
				}
			}
		}

		const float* UVBuf = nullptr;
		if (!Opts.bIgnoreUVs) {
			std::string UV0 = std::string(MeshAttribute_UVPrefix) + "0";
			auto it = Prim.attributes.find(UV0);
			if (it != Prim.attributes.end()) {
				int Idx = it->second;
				if (Idx >= 0 && Idx < (int)Root.accessors.size()) {
					size_t NU = 0;
					const float* UB = GetTypedAccessorPtr<float>(Root, Buffers, Root.accessors[Idx], 2, NU);
					if (UB != nullptr && NU == NumVerts) UVBuf = UB;
				}
			}
		}

		// COLOR_0 may be VEC3 or VEC4, in float or normalized 8/16-bit. We only
		// handle the float VEC3/VEC4 cases here -- DynamicMesh stores RGB, and
		// alpha is ignored.
		const float* ColorBuf = nullptr;
		int ColorComponents = 0;
		if (!Opts.bIgnoreColors) {
			std::string COLOR0 = std::string(MeshAttribute_ColorPrefix) + "0";
			auto it = Prim.attributes.find(COLOR0);
			if (it != Prim.attributes.end()) {
				int Idx = it->second;
				if (Idx >= 0 && Idx < (int)Root.accessors.size()) {
					const Accessor& CA = Root.accessors[Idx];
					if (CA.componentType == EComponentType::Float) {
						size_t NC = 0;
						EElementType ET = CA.GetElementType();
						int Comp = (ET == EElementType::Vec4) ? 4 : (ET == EElementType::Vec3 ? 3 : 0);
						if (Comp > 0) {
							const float* CB = GetTypedAccessorPtr<float>(Root, Buffers, CA, Comp, NC);
							if (CB != nullptr && NC == NumVerts) {
								ColorBuf = CB;
								ColorComponents = Comp;
							}
						}
					}
				}
			}
		}

		// Materials are referenced by index. Use the primitive's material as
		// the MaterialID for every triangle in this primitive. A primitive
		// without a material gets MaterialID -1 (sentinel for "default").
		const int32 PrimMaterialID = Prim.material.value_or(-1);

		// Pre-append all vertices (transform by node world transform, then scale).
		const int VertexBase = Mesh.MaxVertexID();
		for (size_t vi = 0; vi < NumVerts; ++vi) {
			FVector3d Local(PosBuf[3*vi], PosBuf[3*vi+1], PosBuf[3*vi+2]);
			FVector3d World = WorldXForm.TransformPoint(Local);
			Mesh.AppendVertex(VertexScale * World);
		}
		PrimRecords[PrimitiveIndex].VertexBase = VertexBase;
		PrimRecords[PrimitiveIndex].VertexCount = (int)NumVerts;
		PrimRecords[PrimitiveIndex].ColorBuf = ColorBuf;
		PrimRecords[PrimitiveIndex].ColorComponents = ColorComponents;

		if (!Prim.indices.has_value()) { ++PrimitiveIndex; continue; }
		int IndAccIdx = *Prim.indices;
		if (IndAccIdx < 0 || IndAccIdx >= (int)Root.accessors.size()) { ++PrimitiveIndex; continue; }
		const Accessor& IndA = Root.accessors[IndAccIdx];

		size_t NumIndices = 0;
		const uint32_t* IndU32 = nullptr;
		const uint16_t* IndU16 = nullptr;
		const uint8_t* IndU8 = nullptr;
		if (IndA.componentType == EComponentType::UnsignedInt)
			IndU32 = GetTypedAccessorPtr<uint32_t>(Root, Buffers, IndA, 1, NumIndices);
		else if (IndA.componentType == EComponentType::UnsignedShort)
			IndU16 = GetTypedAccessorPtr<uint16_t>(Root, Buffers, IndA, 1, NumIndices);
		else if (IndA.componentType == EComponentType::UnsignedByte)
			IndU8 = GetTypedAccessorPtr<uint8_t>(Root, Buffers, IndA, 1, NumIndices);
		if ((IndU32 == nullptr && IndU16 == nullptr && IndU8 == nullptr) || (NumIndices % 3) != 0) {
			++PrimitiveIndex; continue;
		}

		const int NumTris = (int)(NumIndices / 3);
		for (int ti = 0; ti < NumTris; ++ti) {
			uint32_t a, b, c;
			if (IndU32) {
				a = IndU32[3*ti]; b = IndU32[3*ti+1]; c = IndU32[3*ti+2];
			} else if (IndU16) {
				a = (uint32_t)IndU16[3*ti]; b = (uint32_t)IndU16[3*ti+1]; c = (uint32_t)IndU16[3*ti+2];
			} else {
				a = (uint32_t)IndU8[3*ti]; b = (uint32_t)IndU8[3*ti+1]; c = (uint32_t)IndU8[3*ti+2];
			}
			FIndex3i TriV(VertexBase + (int)a, VertexBase + (int)b, VertexBase + (int)c);
			int tid = Mesh.AppendTriangle(TriV, PrimitiveIndex);
			if (tid < 0) continue;

			if (NormalBuf != nullptr) {
				FIndex3i NIdx;
				for (int j = 0; j < 3; ++j) {
					uint32_t vid = (j == 0) ? a : (j == 1 ? b : c);
					FVector3d Local((double)NormalBuf[3*vid], (double)NormalBuf[3*vid+1], (double)NormalBuf[3*vid+2]);
					FVector3d World = WorldXForm.TransformDirection(Local);
					double Len = World.Length();
					if (Len > 1e-12) World /= Len;
					NIdx[j] = NormalLayer->AppendElement((FVector3f)World);
				}
				NormalLayer->SetTriangle(tid, NIdx);
			}

			if (UVBuf != nullptr) {
				FIndex3i UIdx;
				for (int j = 0; j < 3; ++j) {
					uint32_t vid = (j == 0) ? a : (j == 1 ? b : c);
					UIdx[j] = UVLayer->AppendElement(FVector2f(UVBuf[2*vid], UVBuf[2*vid+1]));
				}
				UVLayer->SetTriangle(tid, UIdx);
			}

			MaterialIDAttrib->SetValue(tid, FMath::Clamp(PrimMaterialID, 0, 64));
		}

		if (ColorBuf != nullptr) {
			bAnyColors = true;
		}

		++PrimitiveIndex;
	}

	// Per-vertex colors are appended after triangles (matching the OBJ path)
	// so the overlay covers the full vertex range. We use the per-primitive
	// records built during the main loop so the layout stays consistent
	// with the actual vertices that ended up in the mesh.
	if (bAnyColors && !Opts.bIgnoreColors)
	{
		Mesh.Attributes()->EnablePrimaryColors();
		FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();

		for (const PrimRecord& Rec : PrimRecords) {
			for (int vi = 0; vi < Rec.VertexCount; ++vi) {
				FVector3f Col(0.8f, 0.8f, 0.8f);
				if (Rec.ColorBuf) {
					const int C = Rec.ColorComponents;
					Col = FVector3f(Rec.ColorBuf[C*vi], Rec.ColorBuf[C*vi+1], C >= 3 ? Rec.ColorBuf[C*vi+2] : 0.0f);
				}
				Colors->AppendElement(Col);
			}
		}
		for (int tid : Mesh.TriangleIndicesItr()) {
			FIndex3i Tri = Mesh.GetTriangle(tid);
			Colors->SetTriangle(tid, Tri);
		}
	}

	if (Opts.bWeldVertices) {
		FMergeCoincidentMeshEdges Welder(&Mesh);
		Welder.bWeldAttrsOnMergedEdges = true;
		Welder.Apply();
		Mesh.CompactInPlace();
	}

	OutMesh = MoveTemp(Mesh);
	return true;
}

} // namespace GSMeshImportUtils
