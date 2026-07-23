// Copyright Gradientspace Corp. All Rights Reserved.
#include "Util/MeshExportUtils.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"

#include "MeshScene/GSMaterial.h"

#include "MeshIO/GLBWriter.h"
#include "Core/GSError.h"

#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>

// for PNG encoding of base-color textures embedded in GLB
#ifdef LoadImage
#undef LoadImage
#endif
#include "ImageCore.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"


using namespace UE::Geometry;
using namespace GS;


const char* GSMeshExportUtils::GetImageMimeType(EExportImageFormat Format)
{
	switch (Format) {
	case EExportImageFormat::JPEG: return "image/jpeg";
	case EExportImageFormat::PNG:
	default:                       return "image/png";
	}
}


bool GSMeshExportUtils::EncodeFImage(const FImage& InImage, EExportImageFormat Format, std::vector<uint8_t>& OutBytes)
{
	OutBytes.clear();
	if (InImage.GetWidth() <= 0 || InImage.GetHeight() <= 0)
		return false;

	// Normalize to BGRA8 sRGB so ImageWrapper's encoders are happy.
	FImage Normalized;
	InImage.CopyTo(Normalized, ERawImageFormat::BGRA8, EGammaSpace::sRGB);

	IImageWrapperModule& IWMod =
		FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
	const EImageFormat WrapperFormat = (Format == EExportImageFormat::JPEG) ? EImageFormat::JPEG : EImageFormat::PNG;
	TSharedPtr<IImageWrapper> Wrapper = IWMod.CreateImageWrapper(WrapperFormat);
	if (!Wrapper.IsValid()) return false;

	if (!Wrapper->SetRaw(Normalized.RawData.GetData(), Normalized.RawData.Num(),
		Normalized.GetWidth(), Normalized.GetHeight(), ERGBFormat::BGRA, 8))
	{
		return false;
	}
	// Quality is irrelevant for PNG (lossless). For JPEG 90 is a good albedo
	// sweet-spot -- visually indistinguishable, ~5x smaller than lossless PNG.
	const int Quality = (Format == EExportImageFormat::JPEG) ? 90 : 100;
	const TArray64<uint8>& Compressed = Wrapper->GetCompressed(Quality);
	if (Compressed.Num() <= 0) return false;

	OutBytes.resize((size_t)Compressed.Num());
	std::memcpy(OutBytes.data(), Compressed.GetData(), (size_t)Compressed.Num());
	return true;
}


void GSMeshExportUtils::BuildExportMeshBuffersFromDynamicMesh(
	const FDynamicMesh3& InMesh,
	FExportMeshBuffers& OutBuffers)
{
	OutBuffers.Vertices.Reset();
	OutBuffers.Indices.Reset();
	OutBuffers.TriMaterialIDs.Reset();

	const FDynamicMeshAttributeSet* Attribs = InMesh.HasAttributes() ? InMesh.Attributes() : nullptr;
	const FDynamicMeshNormalOverlay* NormalOverlay = Attribs ? Attribs->PrimaryNormals() : nullptr;
	const FDynamicMeshUVOverlay* UVOverlay = Attribs ? Attribs->GetUVLayer(0) : nullptr;
	const FDynamicMeshMaterialAttribute* MaterialIDs = Attribs ? Attribs->GetMaterialID() : nullptr;

	const int NumTris = InMesh.TriangleCount();
	OutBuffers.Indices.Reserve(NumTris * 3);
	OutBuffers.TriMaterialIDs.Reserve(NumTris);
	OutBuffers.Vertices.Reserve(InMesh.VertexCount());

	// Unique-vertex key: (source vertex ID, normal overlay element ID, UV overlay
	// element ID). When the overlay is unset on a corner, we synthesize a unique
	// fallback key from -tid so face-normal fallbacks at the same source vid but
	// different triangles never accidentally merge.
	struct FVertKey
	{
		int32 Vid;
		int32 NormalElem;
		int32 UVElem;
		bool operator==(const FVertKey& O) const {
			return Vid == O.Vid && NormalElem == O.NormalElem && UVElem == O.UVElem;
		}
	};
	struct FVertKeyHash
	{
		size_t operator()(const FVertKey& K) const noexcept {
			// Splittable 64-bit mix of three int32s; std::hash<int> on MSVC is identity,
			// so without a mix collisions cluster on small IDs.
			uint64_t h = (uint64_t)(uint32_t)K.Vid * 0x9E3779B185EBCA87ull;
			h ^= (uint64_t)(uint32_t)K.NormalElem * 0xC2B2AE3D27D4EB4Full;
			h ^= (uint64_t)(uint32_t)K.UVElem * 0x165667B19E3779F9ull;
			h ^= h >> 33;
			return (size_t)h;
		}
	};
	std::unordered_map<FVertKey, uint32, FVertKeyHash> VertCache;
	VertCache.reserve((size_t)InMesh.VertexCount() * 2);

	for (int tid : InMesh.TriangleIndicesItr())
	{
		FIndex3i Tri = InMesh.GetTriangle(tid);

		// Overlay element indices for this triangle's three corners (-1 when unset).
		FIndex3i NTri(-1, -1, -1);
		if (NormalOverlay != nullptr && NormalOverlay->IsSetTriangle(tid))
			NTri = NormalOverlay->GetTriangle(tid);
		FIndex3i UTri(-1, -1, -1);
		if (UVOverlay != nullptr && UVOverlay->IsSetTriangle(tid))
			UTri = UVOverlay->GetTriangle(tid);

		// Lazy face-normal fallback for triangles whose normal overlay is unset.
		FVector3f FaceNormal(0, 0, 1);
		bool bFaceNormalReady = false;
		auto EnsureFaceNormal = [&]() {
			if (bFaceNormalReady) return;
			FVector3d A = InMesh.GetVertex(Tri.A);
			FVector3d B = InMesh.GetVertex(Tri.B);
			FVector3d C = InMesh.GetVertex(Tri.C);
			FVector3d N = (B - A).Cross(C - A);
			double Len = N.Length();
			if (Len > 1e-12) N /= Len; else N = FVector3d(0, 0, 1);
			FaceNormal = (FVector3f)N;
			bFaceNormalReady = true;
		};

		FIndex3i OutIdx(-1, -1, -1);
		for (int j = 0; j < 3; ++j)
		{
			int Vid = Tri[j];

			int NormalElem = NTri[j];
			int UVElem = UTri[j];

			// -tid - 2 keeps fallback keys distinct from any valid overlay element ID
			// (which are >= 0) and distinct per-triangle so face normals don't merge.
			FVertKey Key {
				Vid,
				(NormalElem >= 0) ? NormalElem : (-tid - 2),
				(UVElem >= 0) ? UVElem : -1
			};
			auto It = VertCache.find(Key);
			if (It != VertCache.end()) {
				OutIdx[j] = (int)It->second;
				continue;
			}

			FExportVertex V;
			V.Position = (FVector3f)InMesh.GetVertex(Vid);
			if (NormalElem >= 0) {
				V.Normal = NormalOverlay->GetElement(NormalElem);
			} else {
				EnsureFaceNormal();
				V.Normal = FaceNormal;
			}
			if (UVElem >= 0) {
				V.UV = UVOverlay->GetElement(UVElem);
			} else {
				V.UV = FVector2f::ZeroVector;
			}

			uint32 NewIdx = (uint32)OutBuffers.Vertices.Num();
			OutBuffers.Vertices.Add(V);
			VertCache.emplace(Key, NewIdx);
			OutIdx[j] = (int)NewIdx;
		}

		OutBuffers.Indices.Add((uint32)OutIdx[0]);
		OutBuffers.Indices.Add((uint32)OutIdx[1]);
		OutBuffers.Indices.Add((uint32)OutIdx[2]);
		int MatID = (MaterialIDs != nullptr) ? MaterialIDs->GetValue(tid) : -1;
		OutBuffers.TriMaterialIDs.Add(MatID);
	}
}


bool GSMeshExportUtils::ConvertMeshToGLTFScene(
	const FDynamicMesh3& InMesh,
	const UGSMaterialSet* MaterialSet,
	const FMeshToGLTFOptions& Options,
	FGLTFScene& OutScene,
	GS::GSErrorSet& Errors)
{
	using namespace GS::GLTFFormatData;

	OutScene = FGLTFScene{};
	Root& R = OutScene.Root;
	std::vector<uint8_t>& Bin = OutScene.Bin;

	FExportMeshBuffers Buffers;
	BuildExportMeshBuffersFromDynamicMesh(InMesh, Buffers);

	const int NumVerts = Buffers.Vertices.Num();
	const int NumTris = Buffers.TriMaterialIDs.Num();
	if (NumVerts == 0 || NumTris == 0) {
		Errors.AppendError(0, GS::EGSErrorLevel::Error, "Mesh is empty, nothing to export");
		return false;
	}

	// Flatten the un-shared vertex array into the float layout glTF expects.
	std::vector<float> Positions((size_t)NumVerts * 3);
	std::vector<float> Normals((size_t)NumVerts * 3);
	std::vector<float> UVs((size_t)NumVerts * 2);
	float MinX = std::numeric_limits<float>::max(), MinY = MinX, MinZ = MinX;
	float MaxX = std::numeric_limits<float>::lowest(), MaxY = MaxX, MaxZ = MaxX;
	for (int vi = 0; vi < NumVerts; ++vi) {
		const FExportVertex& V = Buffers.Vertices[vi];
		Positions[3*vi]     = V.Position.X;
		Positions[3*vi + 1] = V.Position.Y;
		Positions[3*vi + 2] = V.Position.Z;
		Normals[3*vi]     = V.Normal.X;
		Normals[3*vi + 1] = V.Normal.Y;
		Normals[3*vi + 2] = V.Normal.Z;
		UVs[2*vi]     = V.UV.X;
		UVs[2*vi + 1] = V.UV.Y;
		if (V.Position.X < MinX) MinX = V.Position.X;
		if (V.Position.Y < MinY) MinY = V.Position.Y;
		if (V.Position.Z < MinZ) MinZ = V.Position.Z;
		if (V.Position.X > MaxX) MaxX = V.Position.X;
		if (V.Position.Y > MaxY) MaxY = V.Position.Y;
		if (V.Position.Z > MaxZ) MaxZ = V.Position.Z;
	}

	// Group triangles by MaterialID (when materials are being included), else
	// dump everything into a single -1 bucket.
	const bool bGroupByMaterial = Options.bIncludeMaterials && (MaterialSet != nullptr) && (MaterialSet->Materials.Num() > 0);
	std::unordered_map<int, std::vector<uint32_t>> IndicesByMat;
	IndicesByMat.reserve(8);
	for (int ti = 0; ti < NumTris; ++ti) {
		int MatID = bGroupByMaterial ? Buffers.TriMaterialIDs[ti] : -1;
		auto& Bucket = IndicesByMat[MatID];
		Bucket.push_back(Buffers.Indices[3*ti]);
		Bucket.push_back(Buffers.Indices[3*ti + 1]);
		Bucket.push_back(Buffers.Indices[3*ti + 2]);
	}

	R.asset.generator = "GSAppExportMeshesTool";

	auto append_bytes = [](std::vector<uint8_t>& Dst, const void* Src, size_t Bytes) -> size_t {
		size_t Off = Dst.size();
		Dst.resize(Off + Bytes);
		if (Bytes > 0) std::memcpy(Dst.data() + Off, Src, Bytes);
		return Off;
	};
	auto pad_to_4 = [](std::vector<uint8_t>& Buf) {
		size_t Rem = Buf.size() % 4;
		if (Rem != 0) Buf.insert(Buf.end(), 4 - Rem, (uint8_t)0);
	};
	auto add_view = [&](const void* data, size_t bytes, std::optional<EBufferViewTarget> target) {
		BufferView BV;
		BV.buffer = 0;
		BV.byteOffset = (int)append_bytes(Bin, data, bytes);
		BV.byteLength = (int)bytes;
		BV.target = target;
		int idx = (int)R.bufferViews.size();
		R.bufferViews.push_back(BV);
		pad_to_4(Bin);
		return idx;
	};

	// Vertex attributes -- shared across primitives.
	int PosViewIdx = add_view(Positions.data(), Positions.size() * sizeof(float), EBufferViewTarget::ARRAY_BUFFER);
	Accessor PosAcc;
	PosAcc.bufferView = PosViewIdx;
	PosAcc.componentType = GS::GLTFFormatData::EComponentType::Float;
	PosAcc.count = NumVerts;
	PosAcc.type = GetElementTypeString(GS::GLTFFormatData::EElementType::Vec3);
	PosAcc.min = std::vector<float>{ MinX, MinY, MinZ };
	PosAcc.max = std::vector<float>{ MaxX, MaxY, MaxZ };
	int PosAccIdx = (int)R.accessors.size();
	R.accessors.push_back(PosAcc);

	int NormAccIdx = -1;
	{
		int V = add_view(Normals.data(), Normals.size() * sizeof(float), EBufferViewTarget::ARRAY_BUFFER);
		Accessor A;
		A.bufferView = V; A.componentType = GS::GLTFFormatData::EComponentType::Float;
		A.count = NumVerts; A.type = GetElementTypeString(GS::GLTFFormatData::EElementType::Vec3);
		NormAccIdx = (int)R.accessors.size();
		R.accessors.push_back(A);
	}

	int UVAccIdx = -1;
	{
		int V = add_view(UVs.data(), UVs.size() * sizeof(float), EBufferViewTarget::ARRAY_BUFFER);
		Accessor A;
		A.bufferView = V; A.componentType = GS::GLTFFormatData::EComponentType::Float;
		A.count = NumVerts; A.type = GetElementTypeString(GS::GLTFFormatData::EElementType::Vec2);
		UVAccIdx = (int)R.accessors.size();
		R.accessors.push_back(A);
	}

	// Materials + textures (embedded PNG). MaterialID -> glTF Material index.
	std::unordered_map<int, int> MatIDToGltfMat;
	if (bGroupByMaterial)
	{
		// One Sampler shared by every embedded image (linear-mipmap-linear, repeat).
		int SamplerIdx = -1;
		auto EnsureSampler = [&]() -> int {
			if (SamplerIdx >= 0) return SamplerIdx;
			Sampler S;
			S.magFilter = (int)ESamplerMagFilter::LINEAR;
			S.minFilter = (int)ESamplerMinFilter::LINEAR_MIPMAP_LINEAR;
			S.wrapS = (int)EWrapMode::REPEAT;
			S.wrapT = (int)EWrapMode::REPEAT;
			SamplerIdx = (int)R.samplers.size();
			R.samplers.push_back(std::move(S));
			return SamplerIdx;
		};

		for (const auto& Kv : IndicesByMat) {
			int MatID = Kv.first;
			if (MatID < 0 || MatID >= MaterialSet->Materials.Num()) continue;
			const UGSMaterial* SrcMat = MaterialSet->Materials[MatID];
			if (SrcMat == nullptr) continue;

			Material M;
			if (!SrcMat->Name.IsEmpty())
				M.name = std::string(TCHAR_TO_UTF8(*SrcMat->Name));

			PBRMetallicRoughness PBR;
			PBR.metallicFactor = (double)SrcMat->Metallic;
			PBR.roughnessFactor = (double)SrcMat->Roughness;

			if (SrcMat->BaseColor.GetWidth() > 0 && SrcMat->BaseColor.GetHeight() > 0)
			{
				std::vector<uint8_t> ImageBytes;
				if (EncodeFImage(SrcMat->BaseColor, Options.ImageFormat, ImageBytes) && !ImageBytes.empty())
				{
					int ImgViewIdx = add_view(ImageBytes.data(), ImageBytes.size(), std::nullopt);

					Image Img;
					Img.bufferView = ImgViewIdx;
					Img.mimeType = std::string(GetImageMimeType(Options.ImageFormat));
					if (!SrcMat->Name.IsEmpty())
						Img.name = std::string(TCHAR_TO_UTF8(*SrcMat->Name));
					int ImgIdx = (int)R.images.size();
					R.images.push_back(std::move(Img));

					Texture Tex;
					Tex.source = ImgIdx;
					Tex.sampler = EnsureSampler();
					int TexIdx = (int)R.textures.size();
					R.textures.push_back(std::move(Tex));

					TextureInfo TI;
					TI.index = TexIdx;
					TI.texCoord = 0;
					PBR.baseColorTexture = TI;
				}
				else
				{
					Errors.AppendError(0, GS::EGSErrorLevel::Warning,
						TCHAR_TO_UTF8(*FString::Printf(TEXT("Failed to encode base-color texture for material %s"), *SrcMat->Name)));
				}
			}

			M.pbrMetallicRoughness = PBR;
			int MIdx = (int)R.materials.size();
			R.materials.push_back(std::move(M));
			MatIDToGltfMat[MatID] = MIdx;
		}
	}

	// Build primitives -- one per IndicesByMat bucket.
	GLTFFormatData::Mesh GLTFMesh;
	for (auto& Kv : IndicesByMat) {
		int MatID = Kv.first;
		std::vector<uint32_t>& Idx = Kv.second;
		if (Idx.empty()) continue;

		int IdxViewIdx = add_view(Idx.data(), Idx.size() * sizeof(uint32_t), EBufferViewTarget::ELEMENT_ARRAY_BUFFER);
		Accessor IndAcc;
		IndAcc.bufferView = IdxViewIdx;
		IndAcc.componentType = GS::GLTFFormatData::EComponentType::UnsignedInt;
		IndAcc.count = (int)Idx.size();
		IndAcc.type = GetElementTypeString(GS::GLTFFormatData::EElementType::Scalar);
		int IndAccIdx = (int)R.accessors.size();
		R.accessors.push_back(IndAcc);

		Primitive Prim;
		Prim.indices = IndAccIdx;
		Prim.mode = EPrimitiveMode::Triangles;
		Prim.attributes[MeshAttribute_Position] = PosAccIdx;
		Prim.attributes[MeshAttribute_Normal] = NormAccIdx;
		Prim.attributes[std::string(MeshAttribute_UVPrefix) + "0"] = UVAccIdx;

		auto MatIt = MatIDToGltfMat.find(MatID);
		if (MatIt != MatIDToGltfMat.end())
			Prim.material = MatIt->second;

		GLTFMesh.primitives.push_back(std::move(Prim));
	}

	pad_to_4(Bin);

	Buffer Buf;
	Buf.byteLength = (int)Bin.size();
	R.buffers.push_back(Buf);

	int MeshIdx = (int)R.meshes.size();
	R.meshes.push_back(std::move(GLTFMesh));

	Node N;
	N.mesh = MeshIdx;
	int NodeIdx = (int)R.nodes.size();
	R.nodes.push_back(std::move(N));

	Scene S;
	S.nodes.push_back(NodeIdx);
	R.scenes.push_back(std::move(S));
	R.scene = 0;

	return true;
}


bool GSMeshExportUtils::WriteGLTFSceneToGLB(const FGLTFScene& Scene, const FString& OutPath)
{
	std::string StdOut(TCHAR_TO_UTF8(*OutPath));
	return GS::GLBWriter::WriteGLB(StdOut, Scene.Root, Scene.Bin);
}
