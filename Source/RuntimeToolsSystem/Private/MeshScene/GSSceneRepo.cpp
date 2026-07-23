#include "MeshScene/GSSceneRepo.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/GSSceneObject.h"

#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"
#include "GeometryBuffers/ToDynamicMesh.h"
#include "Core/gs_serializer.h"

#include "SQLiteDatabase.h"
#include "SQLitePreparedStatement.h"
#include "HAL/CriticalSection.h"

#include "Math/GSQuaternion.h"
#include "Math/GSVector3.h"
#include "Math/GSIndex4.h"

#include "Image/GSImage.h"
#include "ImageCore.h"

using namespace GS;


// Translation between UE's ERawImageFormat::Type (which is engine-versioned) and the stable
// GS::EGSPixelFormat we serialize. Centralized here so the SceneRepo file format stays
// independent of any reordering of the engine enum. Formats with no counterpart (BGRE8 on
// the UE side, RGBA8 on the GS side) round-trip as Invalid.
static GS::EGSPixelFormat ToGSPixelFormat(ERawImageFormat::Type UEFormat)
{
	switch (UEFormat)
	{
	case ERawImageFormat::G8:      return GS::EGSPixelFormat::G8;
	case ERawImageFormat::BGRA8:   return GS::EGSPixelFormat::BGRA8;
	case ERawImageFormat::G16:     return GS::EGSPixelFormat::G16;
	case ERawImageFormat::RGBA16:  return GS::EGSPixelFormat::RGBA16;
	case ERawImageFormat::RGBA16F: return GS::EGSPixelFormat::RGBA16F;
	case ERawImageFormat::RGBA32F: return GS::EGSPixelFormat::RGBA32F;
	// UE's R16F/R32F are byte-identical to a single-channel half/float; map to GS's
	// grayscale half/float since interpretation on read is the caller's concern.
	case ERawImageFormat::R16F:    return GS::EGSPixelFormat::G16F;
	case ERawImageFormat::R32F:    return GS::EGSPixelFormat::G32F;
	default:                       return GS::EGSPixelFormat::Invalid;
	}
}

static ERawImageFormat::Type FromGSPixelFormat(GS::EGSPixelFormat GSFormat)
{
	switch (GSFormat)
	{
	case GS::EGSPixelFormat::G8:      return ERawImageFormat::G8;
	case GS::EGSPixelFormat::BGRA8:   return ERawImageFormat::BGRA8;
	case GS::EGSPixelFormat::G16:     return ERawImageFormat::G16;
	case GS::EGSPixelFormat::RGBA16:  return ERawImageFormat::RGBA16;
	case GS::EGSPixelFormat::RGBA16F: return ERawImageFormat::RGBA16F;
	case GS::EGSPixelFormat::RGBA32F: return ERawImageFormat::RGBA32F;
	case GS::EGSPixelFormat::G16F:    return ERawImageFormat::R16F;
	case GS::EGSPixelFormat::G32F:    return ERawImageFormat::R32F;
	// GS::EGSPixelFormat::RGBA8 has no counterpart in ERawImageFormat (UE only carries BGRA8).
	default:                        return ERawImageFormat::Invalid;
	}
}

namespace GS
{
class SceneStorage
{
public:
	FString FilePath;
	FSQLiteDatabase Database;
	FSQLitePreparedStatement StoreMeshStatement;
	FSQLitePreparedStatement LoadMeshStatement;
	FSQLitePreparedStatement FindMeshStatement;
	FSQLitePreparedStatement FindAllMeshesStatement;
	FSQLitePreparedStatement ClearAllMeshesStatement;


	FSQLitePreparedStatement StoreSOStatement;
	FSQLitePreparedStatement LoadSOStatement;
	FSQLitePreparedStatement FindAllSOStatement;
	FSQLitePreparedStatement ClearAllSOsStatement;

	FSQLitePreparedStatement StoreImageStatement;
	FSQLitePreparedStatement FindAllImagesStatement;
	FSQLitePreparedStatement ClearAllImagesStatement;

	FSQLitePreparedStatement StoreMaterialStatement;
	FSQLitePreparedStatement FindAllMaterialsStatement;
	FSQLitePreparedStatement ClearAllMaterialsStatement;

	FCriticalSection DatabaseMutex;

	bool IsValid() const { return Database.IsValid(); }

	void CloseDatabase()
	{
		if (!IsValid()) return;

		DatabaseMutex.Lock();

		StoreMeshStatement.Destroy();
		LoadMeshStatement.Destroy();
		FindMeshStatement.Destroy();
		FindAllMeshesStatement.Destroy();
		ClearAllMeshesStatement.Destroy();
		StoreSOStatement.Destroy();
		LoadSOStatement.Destroy();
		FindAllSOStatement.Destroy();
		ClearAllSOsStatement.Destroy();
		StoreImageStatement.Destroy();
		FindAllImagesStatement.Destroy();
		ClearAllImagesStatement.Destroy();
		StoreMaterialStatement.Destroy();
		FindAllMaterialsStatement.Destroy();
		ClearAllMaterialsStatement.Destroy();
		bool bCloseOK = Database.Close();
		ensure(bCloseOK);		// if this fires, probably it's because a prepared statement was not destroyed..

		DatabaseMutex.Unlock();
	}
};
}


enum class EStoredMeshType : uint32_t
{
	GeometryBufferMesh = 0
};

#pragma pack(push, 8)
struct StoredMeshHeader
{
	EStoredMeshType MeshType = EStoredMeshType::GeometryBufferMesh;
};
#pragma pack(pop)


struct StoredSOInfoVersions
{
	static constexpr uint32_t Version1 = 1;
	static constexpr uint32_t Version2 = 2;
	// Version3 reuses the V1 struct layout for the prefix and appends a variable-length
	// MaterialSet description: [StoredSOInfoV1][int32 NumMaterials][int32 MaterialIDs...].
	// For SOs with no MaterialSet, NumMaterials==0 and no IDs follow.
	static constexpr uint32_t Version3 = 3;
	static constexpr uint32_t CurrentVersionNumber = Version3;
};

enum class EStoredSOType : uint32_t
{
	DynamicMesh = 0
};

#pragma pack(push, 8)
struct StoredSOInfoBase
{
	size_t PackedVersion;
};
#pragma pack(pop)

#pragma pack(push, 8)
struct StoredSOInfoV1
{
	// header of struct must maintain same layout as StoredSOInfoBase
	size_t PackedVersion;

	EStoredSOType SOType = EStoredSOType::DynamicMesh;
	int32_t ExtendedSOType = 0;		// type-dependent info

	// transform info
	GS::Quaterniond Rotation;
	GS::Vector3d Translation;
	GS::Vector3d Scale;

	// data indices
	GS::Index4i DataIDs;
};
#pragma pack(pop)


// Image record stored in 'images' table.
struct StoredImageInfoVersions
{
	static constexpr uint32_t Version1 = 1;
	static constexpr uint32_t CurrentVersionNumber = Version1;
};

#pragma pack(push, 8)
struct StoredImageInfoBase
{
	size_t PackedVersion;
};
#pragma pack(pop)

#pragma pack(push, 8)
struct StoredImageInfoV1
{
	// header layout must match StoredImageInfoBase
	size_t PackedVersion;

	int32_t Width = 0;
	int32_t Height = 0;
	int32_t NumSlices = 1;
	uint8_t Format = 0;            // GS::EGSPixelFormat
	uint8_t bSRGB = 0;             // 1 = sRGB gamma, 0 = Linear (Pow22 not supported)
	uint8_t Padding[6] = { 0,0,0,0,0,0 };
};
#pragma pack(pop)


// Material record stored in 'materials' table.
//
// V1 info_data layout: [StoredMaterialInfoV1][int32 NameByteLen][NameByteLen UTF-8 bytes]
// NameByteLen does not include a null terminator. NameByteLen==0 means no name.
struct StoredMaterialInfoVersions
{
	static constexpr uint32_t Version1 = 1;
	static constexpr uint32_t CurrentVersionNumber = Version1;
};

enum class EStoredMaterialType : uint32_t
{
	BaseColorOnly = 0
};

#pragma pack(push, 8)
struct StoredMaterialInfoBase
{
	size_t PackedVersion;
};
#pragma pack(pop)

#pragma pack(push, 8)
struct StoredMaterialInfoV1
{
	// header layout must match StoredMaterialInfoBase
	size_t PackedVersion;

	EStoredMaterialType MaterialType = EStoredMaterialType::BaseColorOnly;
	int32_t BaseColorImageID = -1;     // -1 if no BaseColor image

	float Metallic = 0.0f;
	float Roughness = 0.5f;
	float Specular = 0.5f;

	int32_t Reserved[4] = { 0,0,0,0 };
};
#pragma pack(pop)




// File-local helpers used by CommitSceneState / RestoreSceneState. These live in the .cpp
// so that the header doesn't need to know about UGSMaterial, UGSSceneObject, FImage, etc.
namespace
{

// First-pass result of walking the scene's SOs to figure out which UGSMaterials and which
// BaseColor images need to be persisted. Built once, then consumed by the image/material
// commit steps and finally by the SO commit step (which needs MaterialToID to translate
// each SO's MaterialSet into a list of stored material IDs).
struct FCommitMaterialPlan
{
	TMap<UGSMaterial*, int32> MaterialToID;
	TArray<UGSMaterial*> OrderedMaterials;
	TArray<int32> MaterialImageIDs;     // parallel to OrderedMaterials, -1 if no image
	TArray<UGSMaterial*> OrderedImages; // GSMaterials whose BaseColor we'll write
};

void GatherMaterialsForCommit(const TArray<UGSSceneObject*>& SceneSOs, FCommitMaterialPlan& OutPlan)
{
	for (UGSSceneObject* SO : SceneSOs)
	{
		UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(SO);
		if (!MeshSO) continue;
		UGSMaterialSet* MatSet = MeshSO->GetMaterialSet();
		if (!MatSet) continue;
		for (UGSMaterial* GSMat : MatSet->Materials)
		{
			if (!GSMat) continue;
			if (OutPlan.MaterialToID.Contains(GSMat)) continue;
			int32 NewMatID = OutPlan.OrderedMaterials.Num();
			OutPlan.MaterialToID.Add(GSMat, NewMatID);
			OutPlan.OrderedMaterials.Add(GSMat);

			int32 ImageID = -1;
			if (GSMat->BaseColor.GetWidth() > 0 && GSMat->BaseColor.GetHeight() > 0
				&& GSMat->BaseColor.RawData.Num() > 0)
			{
				ImageID = OutPlan.OrderedImages.Num();
				OutPlan.OrderedImages.Add(GSMat);
			}
			OutPlan.MaterialImageIDs.Add(ImageID);
		}
	}
}

bool CommitImageRecords(GS::SceneStorage& Storage, const TArray<UGSMaterial*>& OrderedImages)
{
	bool bOK = true;
	for (int32 ImageID = 0; ImageID < OrderedImages.Num(); ++ImageID)
	{
		const FImage& Img = OrderedImages[ImageID]->BaseColor;
		const int64 PixelBytes64 = Img.RawData.Num();
		if (PixelBytes64 > (int64)TNumericLimits<int32>::Max())
		{
			UE_LOG(LogTemp, Warning, TEXT("[SceneRepo::CommitSceneState] image %d size %lld exceeds 2GB blob limit; skipping"), ImageID, PixelBytes64);
			bOK = false;
			continue;
		}
		const int32 PixelBytes = (int32)PixelBytes64;

		StoredImageInfoV1 ImageInfo;
		ImageInfo.PackedVersion = GS::SerializationVersion(StoredImageInfoVersions::CurrentVersionNumber).Packed;
		ImageInfo.Width = Img.SizeX;
		ImageInfo.Height = Img.SizeY;
		ImageInfo.NumSlices = Img.NumSlices;
		ImageInfo.Format = (uint8_t)ToGSPixelFormat(Img.Format);
		ImageInfo.bSRGB = (Img.GammaSpace == EGammaSpace::sRGB) ? 1 : 0;

		Storage.StoreImageStatement.ClearBindings();
		Storage.StoreImageStatement.SetBindingValueByIndex(1, ImageID);
		Storage.StoreImageStatement.SetBindingValueByIndex(2, (int32)sizeof(ImageInfo));
		Storage.StoreImageStatement.SetBindingValueByIndex(3, &ImageInfo, (int32)sizeof(ImageInfo), false);
		Storage.StoreImageStatement.SetBindingValueByIndex(4, PixelBytes);
		Storage.StoreImageStatement.SetBindingValueByIndex(5, Img.RawData.GetData(), PixelBytes, /*bCopy=*/false);

		bool bImageStoreOK = Storage.StoreImageStatement.Execute();
		if (!bImageStoreOK) {
			FString ExecuteError = Storage.Database.GetLastError();
			UE_LOG(LogTemp, Warning, TEXT("[SceneRepo::CommitSceneState] error storing image %d: %s"), ImageID, *ExecuteError);
			bOK = false;
		}
		Storage.StoreImageStatement.ClearBindings();
	}
	return bOK;
}

bool CommitMaterialRecords(GS::SceneStorage& Storage, const TArray<UGSMaterial*>& OrderedMaterials, const TArray<int32>& MaterialImageIDs)
{
	bool bOK = true;
	for (int32 MatID = 0; MatID < OrderedMaterials.Num(); ++MatID)
	{
		UGSMaterial* GSMat = OrderedMaterials[MatID];

		FTCHARToUTF8 NameUtf8(*GSMat->Name);
		const int32 NameByteLen = NameUtf8.Length();

		TArray<uint8> InfoBuffer;
		InfoBuffer.SetNumUninitialized(sizeof(StoredMaterialInfoV1) + sizeof(int32_t) + NameByteLen);

		StoredMaterialInfoV1* MatInfo = (StoredMaterialInfoV1*)InfoBuffer.GetData();
		*MatInfo = StoredMaterialInfoV1{};
		MatInfo->PackedVersion = GS::SerializationVersion(StoredMaterialInfoVersions::CurrentVersionNumber).Packed;
		MatInfo->MaterialType = EStoredMaterialType::BaseColorOnly;
		MatInfo->BaseColorImageID = MaterialImageIDs[MatID];
		MatInfo->Metallic = GSMat->Metallic;
		MatInfo->Roughness = GSMat->Roughness;
		MatInfo->Specular = GSMat->Specular;

		*(int32_t*)(InfoBuffer.GetData() + sizeof(StoredMaterialInfoV1)) = NameByteLen;
		if (NameByteLen > 0)
		{
			FMemory::Memcpy(
				InfoBuffer.GetData() + sizeof(StoredMaterialInfoV1) + sizeof(int32_t),
				(const ANSICHAR*)NameUtf8.Get(), NameByteLen);
		}

		Storage.StoreMaterialStatement.ClearBindings();
		Storage.StoreMaterialStatement.SetBindingValueByIndex(1, MatID);
		Storage.StoreMaterialStatement.SetBindingValueByIndex(2, InfoBuffer.Num());
		Storage.StoreMaterialStatement.SetBindingValueByIndex(3, InfoBuffer.GetData(), InfoBuffer.Num(), false);

		bool bMatStoreOK = Storage.StoreMaterialStatement.Execute();
		if (!bMatStoreOK) {
			FString ExecuteError = Storage.Database.GetLastError();
			UE_LOG(LogTemp, Warning, TEXT("[SceneRepo::CommitSceneState] error storing material %d: %s"), MatID, *ExecuteError);
			bOK = false;
		}
		Storage.StoreMaterialStatement.ClearBindings();
	}
	return bOK;
}

bool CommitSceneState_Materials(GS::SceneStorage& Storage, const TArray<UGSSceneObject*>& SceneSOs, TMap<UGSMaterial*, int32>& OutMaterialToID)
{
	FCommitMaterialPlan Plan;
	GatherMaterialsForCommit(SceneSOs, Plan);

	bool bOK = true;
	bOK &= CommitImageRecords(Storage, Plan.OrderedImages);
	bOK &= CommitMaterialRecords(Storage, Plan.OrderedMaterials, Plan.MaterialImageIDs);

	OutMaterialToID = MoveTemp(Plan.MaterialToID);
	return bOK;
}

bool CommitSceneState_Meshes(GS::SceneStorage& Storage, const TArray<UGSSceneObject*>& SceneSOs, const TMap<UGSMaterial*, int32>& MaterialToID)
{
	bool bOK = true;
	int MeshID_Counter = 0;	// todo: assign these up front?

	for (UGSSceneObject* SO : SceneSOs)
	{
		UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(SO);
		if (!MeshSO) continue;
		const int MeshID = MeshID_Counter++;

		// todo could do these in parallel or async?
		TArray<uint8> MeshDataBuffer;
		UDynamicMeshComponent* DMC = Cast<UDynamicMeshComponent>(MeshSO->GetMeshComponent());
		DMC->ProcessMesh([&](const UE::Geometry::FDynamicMesh3& Mesh) {
			bool bWasCompacted = false;
			GeometryBuffers::DynamicMeshToBuffer(Mesh, MeshDataBuffer, bWasCompacted);
		});
		if (MeshDataBuffer.Num() == 0)
			continue;

		StoredMeshHeader Header;
		Header.MeshType = EStoredMeshType::GeometryBufferMesh;

		// StoreMeshStatement = (MeshKey, header_bytes, header, meshdata_bytes, meshdata)
		Storage.StoreMeshStatement.ClearBindings();
		Storage.StoreMeshStatement.SetBindingValueByIndex(1, MeshID);
		Storage.StoreMeshStatement.SetBindingValueByIndex(2, sizeof(Header));
		Storage.StoreMeshStatement.SetBindingValueByIndex(3, &Header, sizeof(Header), false);
		Storage.StoreMeshStatement.SetBindingValueByIndex(4, MeshDataBuffer.Num());
		Storage.StoreMeshStatement.SetBindingValueByIndex(5, &MeshDataBuffer[0], MeshDataBuffer.Num(), /*bCopy=*/false);

		bool bMeshStoreOK = Storage.StoreMeshStatement.Execute();
		if (!bMeshStoreOK) {
			FString ExecuteError = Storage.Database.GetLastError();
			UE_LOG(LogTemp, Warning, TEXT("[SceneRepo::CommitSceneState] error storing mesh %d): %s"), MeshID, *ExecuteError);
			bOK = false;
		}
		Storage.StoreMeshStatement.ClearBindings();

		if (!bMeshStoreOK)
			continue;

		// V3 info_data layout: [StoredSOInfoV1 prefix][int32 NumMaterials][int32 MaterialIDs...]
		// NumMaterials is always written (==0 for SOs with no MaterialSet).
		UGSMaterialSet* MatSet = MeshSO->GetMaterialSet();
		const int32 NumMaterials = MatSet ? MatSet->Materials.Num() : 0;

		TArray<uint8> InfoBuffer;
		InfoBuffer.SetNumUninitialized(sizeof(StoredSOInfoV1) + sizeof(int32_t) + NumMaterials * sizeof(int32_t));

		StoredSOInfoV1* SOInfo = (StoredSOInfoV1*)InfoBuffer.GetData();
		*SOInfo = StoredSOInfoV1{};
		SOInfo->PackedVersion = GS::SerializationVersion(StoredSOInfoVersions::CurrentVersionNumber).Packed;
		SOInfo->SOType = EStoredSOType::DynamicMesh;
		SOInfo->ExtendedSOType = 0;
		FTransform CurTransform = MeshSO->GetTransform();
		SOInfo->Rotation = (GS::Quaterniond)CurTransform.GetRotation();
		SOInfo->Translation = (GS::Vector3d)CurTransform.GetTranslation();
		SOInfo->Scale = (GS::Vector3d)CurTransform.GetScale3D();
		SOInfo->DataIDs = GS::Index4i(MeshID, 0, 0, 0);

		int32_t* NumMaterialsField = (int32_t*)(InfoBuffer.GetData() + sizeof(StoredSOInfoV1));
		*NumMaterialsField = NumMaterials;

		if (NumMaterials > 0)
		{
			int32_t* IDs = (int32_t*)(InfoBuffer.GetData() + sizeof(StoredSOInfoV1) + sizeof(int32_t));
			for (int32 k = 0; k < NumMaterials; ++k)
			{
				UGSMaterial* GSMat = MatSet->Materials[k];
				int32 FoundID = -1;
				if (GSMat)
				{
					if (const int32* P = MaterialToID.Find(GSMat))
						FoundID = *P;
				}
				IDs[k] = FoundID;
			}
		}

		const int ObjectID = MeshSO->GetObjectID();
		FString StoredName = MeshSO->GetObjectName().ToSerializationString();

		//ObjectKey INTEGER, name STRING, info_bytes INTEGER, info_data BLOB NOT NULL, extended_bytes INTEGER, extended_data BLOB
		Storage.StoreSOStatement.ClearBindings();
		Storage.StoreSOStatement.SetBindingValueByIndex(1, ObjectID);
		Storage.StoreSOStatement.SetBindingValueByIndex(2, StoredName);
		Storage.StoreSOStatement.SetBindingValueByIndex(3, InfoBuffer.Num());
		Storage.StoreSOStatement.SetBindingValueByIndex(4, InfoBuffer.GetData(), InfoBuffer.Num(), false);
		Storage.StoreSOStatement.SetBindingValueByIndex(5, 0);
		Storage.StoreSOStatement.SetBindingValueByIndex(6, nullptr, 0, /*bCopy=*/false);

		bool bStoreObjectOK = Storage.StoreSOStatement.Execute();
		if (!bStoreObjectOK) {
			FString ExecuteError = Storage.Database.GetLastError();
			UE_LOG(LogTemp, Warning, TEXT("[SceneRepo::CommitSceneState] error storing object %d): %s"), ObjectID, *ExecuteError);
			bOK = false;
		}
		Storage.StoreSOStatement.ClearBindings();
	}
	return bOK;
}


// ---- Restore helpers ----

void RestoreImageRecords(GS::SceneStorage& Storage, TMap<int32, FImage>& OutImages)
{
	Storage.FindAllImagesStatement.Execute([&](const FSQLitePreparedStatement& Callback) {

		int64 ImageKey = -1;
		bool bIDOK = Callback.GetColumnValueByName(TEXT("ImageKey"), ImageKey);

		TArray<uint8> InfoBuffer;
		bool InfoOK = Callback.GetColumnValueByName(TEXT("info_data"), InfoBuffer);

		TArray<uint8> PixelBuffer;
		bool PixelsOK = Callback.GetColumnValueByName(TEXT("pixels"), PixelBuffer);

		if (ensure(bIDOK && InfoOK && PixelsOK) && InfoBuffer.Num() >= (int32)sizeof(StoredImageInfoBase))
		{
			const StoredImageInfoBase* BaseInfo = (const StoredImageInfoBase*)InfoBuffer.GetData();
			GS::SerializationVersion VersionInfo = (GS::SerializationVersion)BaseInfo->PackedVersion;
			if (VersionInfo.Version <= (uint32_t)StoredImageInfoVersions::CurrentVersionNumber
				&& InfoBuffer.Num() >= (int32)sizeof(StoredImageInfoV1))
			{
				const StoredImageInfoV1* ImageInfo = (const StoredImageInfoV1*)InfoBuffer.GetData();
				const ERawImageFormat::Type UEFormat = FromGSPixelFormat((GS::EGSPixelFormat)ImageInfo->Format);
				if (ImageInfo->Width > 0 && ImageInfo->Height > 0
					&& UEFormat != ERawImageFormat::Invalid)
				{
					FImage Img;
					Img.SizeX = ImageInfo->Width;
					Img.SizeY = ImageInfo->Height;
					Img.NumSlices = (ImageInfo->NumSlices > 0) ? ImageInfo->NumSlices : 1;
					Img.Format = UEFormat;
					Img.GammaSpace = (ImageInfo->bSRGB != 0) ? EGammaSpace::sRGB : EGammaSpace::Linear;
					Img.RawData.SetNumUninitialized(PixelBuffer.Num());
					if (PixelBuffer.Num() > 0)
						FMemory::Memcpy(Img.RawData.GetData(), PixelBuffer.GetData(), PixelBuffer.Num());
					OutImages.Add((int32)ImageKey, MoveTemp(Img));
				}
			}
		}

		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});
}

void RestoreMaterialRecords(GS::SceneStorage& Storage, UObject* Outer, const TMap<int32, FImage>& Images, TMap<int32, UGSMaterial*>& OutMaterials)
{
	Storage.FindAllMaterialsStatement.Execute([&](const FSQLitePreparedStatement& Callback) {

		int64 MaterialKey = -1;
		bool bIDOK = Callback.GetColumnValueByName(TEXT("MaterialKey"), MaterialKey);

		TArray<uint8> InfoBuffer;
		bool InfoOK = Callback.GetColumnValueByName(TEXT("info_data"), InfoBuffer);

		if (ensure(bIDOK && InfoOK) && InfoBuffer.Num() >= (int32)sizeof(StoredMaterialInfoBase))
		{
			const StoredMaterialInfoBase* BaseInfo = (const StoredMaterialInfoBase*)InfoBuffer.GetData();
			GS::SerializationVersion VersionInfo = (GS::SerializationVersion)BaseInfo->PackedVersion;
			if (VersionInfo.Version <= (uint32_t)StoredMaterialInfoVersions::CurrentVersionNumber
				&& InfoBuffer.Num() >= (int32)(sizeof(StoredMaterialInfoV1) + sizeof(int32_t)))
			{
				const StoredMaterialInfoV1* MatInfo = (const StoredMaterialInfoV1*)InfoBuffer.GetData();
				UGSMaterial* GSMat = NewObject<UGSMaterial>(Outer);
				GSMat->MaterialType = EGSMaterialType::BaseColorOnly;
				GSMat->Metallic = MatInfo->Metallic;
				GSMat->Roughness = MatInfo->Roughness;
				GSMat->Specular = MatInfo->Specular;
				if (MatInfo->BaseColorImageID >= 0)
				{
					if (const FImage* FoundImg = Images.Find(MatInfo->BaseColorImageID))
						GSMat->BaseColor = *FoundImg;
				}

				const int32_t NameByteLen = *(const int32_t*)(InfoBuffer.GetData() + sizeof(StoredMaterialInfoV1));
				const int32 ExpectedSize = (int32)sizeof(StoredMaterialInfoV1) + (int32)sizeof(int32_t) + NameByteLen;
				if (NameByteLen > 0 && InfoBuffer.Num() >= ExpectedSize)
				{
					const ANSICHAR* NameBytes = (const ANSICHAR*)(InfoBuffer.GetData() + sizeof(StoredMaterialInfoV1) + sizeof(int32_t));
					GSMat->Name = FString(FUTF8ToTCHAR(NameBytes, NameByteLen));
				}

				OutMaterials.Add((int32)MaterialKey, GSMat);
			}
		}

		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});
}

// Aggregated per-SO data read out of scene_objects in the first restore pass.
struct FRestoredSORecord
{
	StoredSOInfoV1 Info;
	int32 ObjectID = -1;
	FString EncodedName;
	TArray<int32> MaterialIDs;	// empty = no MaterialSet
};

void RestoreSORecords(GS::SceneStorage& Storage, TArray<FRestoredSORecord>& OutRecords)
{
	Storage.FindAllSOStatement.Execute([&](const FSQLitePreparedStatement& Callback) {

		int64 ObjectID;
		bool bIDOK = Callback.GetColumnValueByName(TEXT("ObjectKey"), ObjectID);

		FString EncodedName;
		bool NameOK = Callback.GetColumnValueByName(TEXT("name"), EncodedName);

		TArray<uint8> InfoBuffer;
		bool BufferOK = Callback.GetColumnValueByName(TEXT("info_data"), InfoBuffer);

		if (ensure(bIDOK && BufferOK && NameOK) && InfoBuffer.Num() >= (int32)sizeof(StoredSOInfoV1))
		{
			const StoredSOInfoBase* BaseInfo = (const StoredSOInfoBase*)&InfoBuffer[0];
			GS::SerializationVersion VersionInfo = (GS::SerializationVersion)BaseInfo->PackedVersion;
			if (VersionInfo.Version <= (uint32_t)StoredSOInfoVersions::CurrentVersionNumber)
			{
				FRestoredSORecord Rec;
				// V1/V2/V3 share the same prefix layout, so the V1 cast is valid for all of them.
				Rec.Info = *(const StoredSOInfoV1*)&InfoBuffer[0];
				Rec.ObjectID = (int32)ObjectID;
				Rec.EncodedName = EncodedName;

				// V3 appends [int32 NumMaterials][int32 MaterialIDs...] after the V1 prefix.
				if (VersionInfo.Version == StoredSOInfoVersions::Version3
					&& InfoBuffer.Num() >= (int32)(sizeof(StoredSOInfoV1) + sizeof(int32_t)))
				{
					const int32_t NumMaterials = *(const int32_t*)(InfoBuffer.GetData() + sizeof(StoredSOInfoV1));
					const int32 ExpectedSize = (int32)sizeof(StoredSOInfoV1) + (int32)sizeof(int32_t) + NumMaterials * (int32)sizeof(int32_t);
					if (NumMaterials > 0 && InfoBuffer.Num() >= ExpectedSize)
					{
						const int32_t* IDs = (const int32_t*)(InfoBuffer.GetData() + sizeof(StoredSOInfoV1) + sizeof(int32_t));
						Rec.MaterialIDs.SetNumUninitialized(NumMaterials);
						for (int32 k = 0; k < NumMaterials; ++k)
							Rec.MaterialIDs[k] = IDs[k];
					}
				}

				OutRecords.Add(MoveTemp(Rec));
			}
		}

		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});
}

bool LoadStoredMesh(GS::SceneStorage& Storage, int MeshID, TSharedPtr<UE::Geometry::FDynamicMesh3>& OutMesh)
{
	using FDynamicMesh3 = UE::Geometry::FDynamicMesh3;

	Storage.LoadMeshStatement.ClearBindings();
	Storage.LoadMeshStatement.SetBindingValueByIndex(1, MeshID);
	Storage.LoadMeshStatement.Execute([&](const FSQLitePreparedStatement& Callback) {

		TArray<uint8_t> HeaderBytes;
		HeaderBytes.Reserve(sizeof(StoredMeshHeader));
		// todo: would be possible to avoid the intermediate TArray here...sqlite can return memory ptr directly
		bool bHeaderOK = Callback.GetColumnValueByName(TEXT("header"), HeaderBytes);
		StoredMeshHeader* Header = (bHeaderOK) ? (StoredMeshHeader*)&HeaderBytes[0] : nullptr;
		if (!ensure(bHeaderOK) || Header->MeshType != EStoredMeshType::GeometryBufferMesh)
			return ESQLitePreparedStatementExecuteRowResult::Stop;

		TArray<uint8_t> MeshBlobData;
		// todo: can reserve based on bytes?
		// todo: would be possible to avoid the intermediate TArray here...sqlite can return memory ptr directly
		bool bMeshBufferOK = Callback.GetColumnValueByName(TEXT("meshdata"), MeshBlobData);
		if (!ensure(bMeshBufferOK) || MeshBlobData.Num() == 0)
			return ESQLitePreparedStatementExecuteRowResult::Stop;

		FDynamicMesh3 ReadMesh;
		bool bMeshOK = GeometryBuffers::ToDynamicMesh(&MeshBlobData[0], ReadMesh);
		if (!ensure(bMeshOK))
			return ESQLitePreparedStatementExecuteRowResult::Stop;

		OutMesh = MakeShared<FDynamicMesh3>();
		*OutMesh = MoveTemp(ReadMesh);

		// should only ever be one result
		return ESQLitePreparedStatementExecuteRowResult::Stop;
	});
	Storage.LoadMeshStatement.ClearBindings();

	return OutMesh.IsValid() && OutMesh->TriangleCount() > 0;
}

bool RestoreSceneState_Materials(GS::SceneStorage& Storage, UObject* Outer, TMap<int32, UGSMaterial*>& OutMaterials)
{
	TMap<int32, FImage> LoadedImages;
	RestoreImageRecords(Storage, LoadedImages);
	RestoreMaterialRecords(Storage, Outer, LoadedImages, OutMaterials);
	return true;
}

int RestoreSceneState_Meshes(GS::SceneStorage& Storage, UGSSceneSubsystem* SceneSubsystem, const TMap<int32, UGSMaterial*>& Materials)
{
	using FDynamicMesh3 = UE::Geometry::FDynamicMesh3;

	TArray<FRestoredSORecord> Records;
	RestoreSORecords(Storage, Records);
	if (Records.Num() == 0)
		return 0;

	int NumLoaded = 0;
	for (const FRestoredSORecord& Rec : Records)
	{
		if (Rec.Info.SOType != EStoredSOType::DynamicMesh) {
			ensure(false);
			continue;
		}

		const int MeshID = Rec.Info.DataIDs.A;
		TSharedPtr<FDynamicMesh3> LoadedMesh;
		if (!LoadStoredMesh(Storage, MeshID, LoadedMesh))
		{
			UE_LOG(LogTemp, Warning, TEXT("[SceneRepo::RestoreSceneState] : MeshID %d failed to load or contains no triangles"), MeshID);
			continue;
		}

		int ExistingObjectID = Rec.ObjectID;
		FGSObjectName ObjectName = FGSObjectName::Parse(Rec.EncodedName);

		const uint32_t SOVersion = GS::SerializationVersion(Rec.Info.PackedVersion).Version;
		if (SOVersion == StoredSOInfoVersions::Version1) {
			ExistingObjectID = -1;	// ObjectIDs did not exist in V1 files; let CreateNewMeshSceneObject assign one
		}

		UWorld* TargetWorld = SceneSubsystem->TargetWorld;
		const StoredSOInfoV1& SOInfo = Rec.Info;
		UDynamicMeshSO* NewMeshSO = SceneSubsystem->CreateNewMeshSceneObject([&](UDynamicMeshSO& NewSO) {
			NewSO.Initialize(TargetWorld, MoveTemp(*LoadedMesh));

			FTransform SOTransform(
				(FQuat)SOInfo.Rotation,
				(FVector)SOInfo.Translation,
				(FVector)SOInfo.Scale);

			NewSO.SetTransform(SOTransform);

			NewSO.EditName([&](FGSObjectName& Name) {
				Name = ObjectName;
			});
		}, ExistingObjectID);

		if (NewMeshSO)
		{
			if (Rec.MaterialIDs.Num() > 0)
			{
				UGSMaterialSet* MatSet = NewObject<UGSMaterialSet>(SceneSubsystem);
				MatSet->Materials.Reserve(Rec.MaterialIDs.Num());
				for (int32 MatID : Rec.MaterialIDs)
				{
					UGSMaterial* const* Found = (MatID >= 0) ? Materials.Find(MatID) : nullptr;
					MatSet->Materials.Add(Found ? *Found : nullptr);
				}
				NewMeshSO->SetMaterialSet(MatSet);
			}
			++NumLoaded;
		}
	}
	return NumLoaded;
}

}	// anonymous namespace


SceneRepo::SceneRepo()
{
	Storage = MakePimpl<GS::SceneStorage>();
}

SceneRepo::~SceneRepo()
{
	CloseActiveStorageFile();
}

FString SceneRepo::GetFilePath() const
{
	return Storage.IsValid() ? Storage->FilePath : FString();
}

bool SceneRepo::SetActiveStorageFile(FString FilePath)
{
	Storage->FilePath = FilePath;

	bool bSuccess = Storage->Database.Open(*FilePath, ESQLiteDatabaseOpenMode::ReadWriteCreate);
	if (!bSuccess) {
		UE_LOG(LogTemp, Warning, TEXT("[SceneRepo] error opening/creating database at path %s"), *FilePath);
		return false;
	}

	FString CreateMeshesTableStatement = TEXT("CREATE TABLE IF NOT EXISTS meshes (MeshKey INTEGER, header_bytes INTEGER, header BLOB NOT NULL, meshdata_bytes INTEGER, meshdata BLOB NOT NULL, PRIMARY KEY (MeshKey) ON CONFLICT REPLACE);");
	bSuccess &= Storage->Database.Execute(*CreateMeshesTableStatement);
	if (!bSuccess)
	{
		FString CreateTableError = Storage->Database.GetLastError();
		UE_LOG(LogTemp, Warning, TEXT("[SceneRepo] error creating meshes table: %s"), *CreateTableError);
		Storage->Database.Close();
		return false;
	}

	FString CreateObjectsTableStatement = TEXT("CREATE TABLE IF NOT EXISTS scene_objects (ObjectKey INTEGER, name TEXT, info_bytes INTEGER, info_data BLOB NOT NULL, extended_bytes INTEGER, extended_data BLOB, PRIMARY KEY (ObjectKey) ON CONFLICT REPLACE);");
	bSuccess &= Storage->Database.Execute(*CreateObjectsTableStatement);
	if (!bSuccess)
	{
		FString CreateTableError = Storage->Database.GetLastError();
		UE_LOG(LogTemp, Warning, TEXT("[SceneRepo] error creating scene_objects table: %s"), *CreateTableError);
		Storage->Database.Close();
		return false;
	}

	FString CreateImagesTableStatement = TEXT("CREATE TABLE IF NOT EXISTS images (ImageKey INTEGER, info_bytes INTEGER, info_data BLOB NOT NULL, pixels_bytes INTEGER, pixels BLOB NOT NULL, PRIMARY KEY (ImageKey) ON CONFLICT REPLACE);");
	bSuccess &= Storage->Database.Execute(*CreateImagesTableStatement);
	if (!bSuccess)
	{
		FString CreateTableError = Storage->Database.GetLastError();
		UE_LOG(LogTemp, Warning, TEXT("[SceneRepo] error creating images table: %s"), *CreateTableError);
		Storage->Database.Close();
		return false;
	}

	FString CreateMaterialsTableStatement = TEXT("CREATE TABLE IF NOT EXISTS materials (MaterialKey INTEGER, info_bytes INTEGER, info_data BLOB NOT NULL, PRIMARY KEY (MaterialKey) ON CONFLICT REPLACE);");
	bSuccess &= Storage->Database.Execute(*CreateMaterialsTableStatement);
	if (!bSuccess)
	{
		FString CreateTableError = Storage->Database.GetLastError();
		UE_LOG(LogTemp, Warning, TEXT("[SceneRepo] error creating materials table: %s"), *CreateTableError);
		Storage->Database.Close();
		return false;
	}



	Storage->StoreMeshStatement.Create(Storage->Database, TEXT("INSERT INTO meshes (MeshKey, header_bytes, header, meshdata_bytes, meshdata) VALUES (?1,?2,?3,?4,?5);"), ESQLitePreparedStatementFlags::Persistent);
	bool bStoreMeshValid = Storage->StoreMeshStatement.IsValid();
	ensure(bStoreMeshValid);

	Storage->LoadMeshStatement.Create(Storage->Database, TEXT("SELECT * FROM meshes WHERE MeshKey=?1"), ESQLitePreparedStatementFlags::Persistent);
	bool bLoadMeshValid = Storage->LoadMeshStatement.IsValid();
	ensure(bLoadMeshValid);

	Storage->FindMeshStatement.Create(Storage->Database, TEXT("SELECT MeshKey, meshdata_bytes FROM meshes WHERE MeshKey=?1;"), ESQLitePreparedStatementFlags::Persistent);
	bool bFindMeshValid = Storage->FindMeshStatement.IsValid();
	ensure(bFindMeshValid);

	Storage->FindAllMeshesStatement.Create(Storage->Database, TEXT("SELECT MeshKey FROM meshes;"), ESQLitePreparedStatementFlags::Persistent);
	bool bFindAllMeshesValid = Storage->FindAllMeshesStatement.IsValid();
	ensure(bFindAllMeshesValid);

	Storage->ClearAllMeshesStatement.Create(Storage->Database, TEXT("DELETE FROM meshes;"), ESQLitePreparedStatementFlags::Persistent);
	bool bClearAllMeshesValid = Storage->ClearAllMeshesStatement.IsValid();
	ensure(bClearAllMeshesValid);

	if (bStoreMeshValid == false || bLoadMeshValid == false || bFindMeshValid == false || bFindAllMeshesValid == false || bClearAllMeshesValid == false) {
		UE_LOG(LogTemp, Warning, TEXT("[SceneRepo] error creating one of the mesh table query statements"), *FilePath);
		Storage->Database.Close();
		return false;
	}



	Storage->StoreSOStatement.Create(Storage->Database, TEXT("INSERT INTO scene_objects (ObjectKey, name, info_bytes, info_data, extended_bytes, extended_data) VALUES (?1,?2,?3,?4,?5,?6);"), ESQLitePreparedStatementFlags::Persistent);
	bool bStoreSOValid = Storage->StoreSOStatement.IsValid();
	ensure(bStoreSOValid);

	Storage->LoadSOStatement.Create(Storage->Database, TEXT("SELECT * FROM scene_objects WHERE ObjectKey=?1"), ESQLitePreparedStatementFlags::Persistent);
	bool bLoadSOValid = Storage->LoadSOStatement.IsValid();
	ensure(bLoadSOValid);

	Storage->FindAllSOStatement.Create(Storage->Database, TEXT("SELECT * FROM scene_objects;"), ESQLitePreparedStatementFlags::Persistent);
	bool bFindAllObjectsValid = Storage->FindAllSOStatement.IsValid();
	ensure(bFindAllObjectsValid);

	Storage->ClearAllSOsStatement.Create(Storage->Database, TEXT("DELETE FROM scene_objects;"), ESQLitePreparedStatementFlags::Persistent);
	bool bClearAllSOsValid = Storage->ClearAllSOsStatement.IsValid();
	ensure(bClearAllSOsValid);

	if (bStoreSOValid == false || bLoadSOValid == false || bFindAllObjectsValid == false || bClearAllSOsValid == false) {
		UE_LOG(LogTemp, Warning, TEXT("[SceneRepo] error creating one of the scene_objects table query statements"), *FilePath);
		Storage->Database.Close();
		return false;
	}


	Storage->StoreImageStatement.Create(Storage->Database, TEXT("INSERT INTO images (ImageKey, info_bytes, info_data, pixels_bytes, pixels) VALUES (?1,?2,?3,?4,?5);"), ESQLitePreparedStatementFlags::Persistent);
	bool bStoreImageValid = Storage->StoreImageStatement.IsValid();
	ensure(bStoreImageValid);

	Storage->FindAllImagesStatement.Create(Storage->Database, TEXT("SELECT * FROM images;"), ESQLitePreparedStatementFlags::Persistent);
	bool bFindAllImagesValid = Storage->FindAllImagesStatement.IsValid();
	ensure(bFindAllImagesValid);

	Storage->ClearAllImagesStatement.Create(Storage->Database, TEXT("DELETE FROM images;"), ESQLitePreparedStatementFlags::Persistent);
	bool bClearAllImagesValid = Storage->ClearAllImagesStatement.IsValid();
	ensure(bClearAllImagesValid);

	if (bStoreImageValid == false || bFindAllImagesValid == false || bClearAllImagesValid == false) {
		UE_LOG(LogTemp, Warning, TEXT("[SceneRepo] error creating one of the images table query statements"), *FilePath);
		Storage->Database.Close();
		return false;
	}


	Storage->StoreMaterialStatement.Create(Storage->Database, TEXT("INSERT INTO materials (MaterialKey, info_bytes, info_data) VALUES (?1,?2,?3);"), ESQLitePreparedStatementFlags::Persistent);
	bool bStoreMaterialValid = Storage->StoreMaterialStatement.IsValid();
	ensure(bStoreMaterialValid);

	Storage->FindAllMaterialsStatement.Create(Storage->Database, TEXT("SELECT * FROM materials;"), ESQLitePreparedStatementFlags::Persistent);
	bool bFindAllMaterialsValid = Storage->FindAllMaterialsStatement.IsValid();
	ensure(bFindAllMaterialsValid);

	Storage->ClearAllMaterialsStatement.Create(Storage->Database, TEXT("DELETE FROM materials;"), ESQLitePreparedStatementFlags::Persistent);
	bool bClearAllMaterialsValid = Storage->ClearAllMaterialsStatement.IsValid();
	ensure(bClearAllMaterialsValid);

	if (bStoreMaterialValid == false || bFindAllMaterialsValid == false || bClearAllMaterialsValid == false) {
		UE_LOG(LogTemp, Warning, TEXT("[SceneRepo] error creating one of the materials table query statements"), *FilePath);
		Storage->Database.Close();
		return false;
	}

	return true;
}

void SceneRepo::CloseActiveStorageFile()
{
	if (Storage->IsValid())
		Storage->CloseDatabase();
}


namespace
{
	void TryClear(FSQLitePreparedStatement& Stmt, FSQLiteDatabase& Database, const TCHAR* Label)
	{
		if (!Stmt.Execute())
		{
			FString ExecuteError = Database.GetLastError();
			UE_LOG(LogTemp, Warning, TEXT("[SceneRepo::CommitSceneState] error clearing %s: %s"), Label, *ExecuteError);
		}
	}
}

bool SceneRepo::CommitSceneState()
{
	if (Storage->IsValid() == false)
		return false;

	FScopeLock DBLock(&Storage->DatabaseMutex);

	TryClear(Storage->ClearAllMeshesStatement,    Storage->Database, TEXT("stored meshes"));
	TryClear(Storage->ClearAllSOsStatement,       Storage->Database, TEXT("stored objects"));
	TryClear(Storage->ClearAllImagesStatement,    Storage->Database, TEXT("stored images"));
	TryClear(Storage->ClearAllMaterialsStatement, Storage->Database, TEXT("stored materials"));

	TArray<UGSSceneObject*> SceneSOs = UGSSceneSubsystem::Get()->GetAllObjects();

	TMap<UGSMaterial*, int32> MaterialToID;
	bool bSaveOK = true;
	bSaveOK &= CommitSceneState_Materials(*Storage, SceneSOs, MaterialToID);
	bSaveOK &= CommitSceneState_Meshes(*Storage, SceneSOs, MaterialToID);
	return bSaveOK;
}

bool SceneRepo::RestoreSceneState()
{
	if (Storage->IsValid() == false)
		return false;

	FScopeLock DBLock(&Storage->DatabaseMutex);

	UGSSceneSubsystem* SceneSubsystem = UGSSceneSubsystem::Get();

	TMap<int32, UGSMaterial*> LoadedMaterials;
	RestoreSceneState_Materials(*Storage, SceneSubsystem, LoadedMaterials);

	const int NumLoaded = RestoreSceneState_Meshes(*Storage, SceneSubsystem, LoadedMaterials);
	return NumLoaded > 0;
}