#include "MeshmixerAPI.h"
#include "mmapi/RemoteControl.h"
#include "mmapi/StoredCommands.h"
#include "mmapi/LiveMesh.h"

#include "GenericPlatform/GenericPlatformFile.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/MeshNormals.h"
#include "HAL/PlatformFile.h"

using namespace UE::Geometry;
using namespace mm;

#pragma UE_DISABLE_OPTIMIZATION

namespace local {

	static bool LogMMError(const FString msg)
	{
		UE_LOG(LogTemp, Error, TEXT("%s"), *msg);
		return false;
	}
	static void LogMMOnFailure(bool bTest, const FString msg)
	{
		if (!bTest)
			UE_LOG(LogTemp, Error, TEXT("%s"), *msg);
	}

	static bool GetTempFilename(FString& FilenameOut)
	{
		FString TempDir(FPaths::ProjectPersistentDownloadDir());
		TempDir = FPaths::ConvertRelativePathToFull(TempDir);
		if (!FPaths::DirectoryExists(TempDir)) {
			IFileManager& FileManager = IFileManager::Get();
			FileManager.MakeDirectory(*TempDir, true);
		}
		if (!FPaths::DirectoryExists(TempDir))
			return false;
		FilenameOut = FPaths::CreateTempFilename(*TempDir, TEXT("mmupload_"), TEXT(".bin"));
		return true;
	}


	static void ConvertToMM(const FDynamicMesh3& Mesh, mm::PackedLiveMesh& mmMesh)
	{
		//FAxisAlignedBox3d bounds = Mesh.GetBounds();
		//double ScaleToUnit = 1.0;

		TArray<int> MapV;
		MapV.Init(-1, Mesh.MaxVertexID());
		unsigned int k = 0;

		mmMesh.nVertices = Mesh.VertexCount();
		mmMesh.pVertices = new float[mmMesh.nVertices * 3];
		for (unsigned int vi : Mesh.VertexIndicesItr()) {
			FVector3d v = Mesh.GetVertex(vi);
			v = FVector3d(v.X, v.Z, -v.Y);		// flip to Zup
			v = FVector3d(v.X, v.Y, -v.Z);		// flip to RHS coordinate system
			//v *= ScaleToUnit;
			mmMesh.pVertices[3 * k] = (float)v.X;
			mmMesh.pVertices[3 * k + 1] = (float)v.Y;
			mmMesh.pVertices[3 * k + 2] = (float)v.Z;
			MapV[vi] = k++;
		}

		// optionally include colors
		//mesh.nFlagsV |= PackedLiveMesh_HasVertexColorsRGB;
		//mesh.pColors = new float[mesh.nVertices * 3];
		//for (unsigned int k = 0; k < mesh.nVertices * 3; ++k)
		//	mesh.pColors[k] = pColors[k];

		mmMesh.nTriangles = Mesh.TriangleCount();
		mmMesh.pTriangles = new unsigned int[3 * mmMesh.nTriangles];
		mmMesh.pGroups = new unsigned int[mmMesh.nTriangles];
		for (int ti : Mesh.TriangleIndicesItr()) {
			FIndex3i t = Mesh.GetTriangle(ti);
			mmMesh.pTriangles[3 * ti] = MapV[t.A];
			mmMesh.pTriangles[3 * ti + 1] = MapV[t.B];
			mmMesh.pTriangles[3 * ti + 2] = MapV[t.C];
			mmMesh.pGroups[ti] = Mesh.GetTriangleGroup(ti);
		}
	}

	static void ConvertFromMM(const mm::PackedLiveMesh& mmMesh, FDynamicMesh3& MeshOut)
	{
		for (int vi = 0; vi < (int)mmMesh.nVertices; ++vi) {
			float* v = &mmMesh.pVertices[3 * vi];
			FVector3d vert((double)v[0], (double)v[1], (double)v[2]);
			vert = FVector3d(vert.X, vert.Y, -vert.Z);		// flip to LHS coordinate system
			vert = FVector3d(vert.X, -vert.Z, vert.Y);		// flip to Zup
			MeshOut.AppendVertex(vert);
		}
		for (int ti = 0; ti < (int)mmMesh.nTriangles; ++ti) {
			unsigned int* t = &mmMesh.pTriangles[3 * ti];
			FIndex3i tri((int)t[0], (int)t[1], (int)t[2]);
			int gid = mmMesh.pGroups[ti];
			MeshOut.AppendTriangle(tri, gid);
		}

		// todo mmMesh.pNormals?

		MeshOut.EnableAttributes();
		FMeshNormals::InitializeOverlayToPerVertexNormals(MeshOut.Attributes()->PrimaryNormals(), false);
	}

	static bool GetMeshFromMeshmixer(RemoteControl& Remote, int nObjectID, FDynamicMesh3& MeshOut)
	{
		FString TempFilename;
		if (!local::GetTempFilename(TempFilename))
			return false;
		std::string stdStringFilePath(TCHAR_TO_UTF8(*TempFilename));

		bool bExportOK = false;
		if (Remote.IsConnected() && nObjectID >= 0) {
			mm::StoredCommands sc;
			mm::StoredCommands::Key k = sc.AppendSceneCommand_ExportAsPackedMeshFile(stdStringFilePath.c_str(), nObjectID);
			bExportOK = Remote.Send(&sc);
			ensure(bExportOK);
			bExportOK = sc.GetSceneCommandResult_IsOK(k);
			ensure(bExportOK);
		}

		bool bMeshOK = false;
		if (bExportOK) {
			PackedLiveMesh mmMesh;
			bool bReadOK = mm::LiveMeshUtil::ReadPackedLiveMesh(stdStringFilePath, mmMesh);
			if (bReadOK) {
				MeshOut = FDynamicMesh3();
				local::ConvertFromMM(mmMesh, MeshOut);
				bMeshOK = true;
			}
		}

		if (bExportOK)
			IFileManager::Get().Delete(*TempFilename, false, true, true);
		return bMeshOK;
	}

}


bool GS::MMAPI::SendMeshToMeshmixer(const FDynamicMesh3& Mesh, bool bClearScene)
{
	IFileManager& FileManager = IFileManager::Get();

	FString TempFilename;
	if (! local::GetTempFilename(TempFilename) )
		return false;
	std::string stdStringFilePath(TCHAR_TO_UTF8(*TempFilename));

	RemoteControl Remote;
	bool bConnectOK = Remote.Connect(0xAFCF, 0xAFDF);		// these are the standard MM ports
	if (!bConnectOK)
		return local::LogMMError("[SendMeshToMeshmixer] Failed to connect to Meshmixer");

	// create temp file
	mm::PackedLiveMesh mmMesh;
	local::ConvertToMM(Mesh, mmMesh);

	// write to disk
	bool bWriteOK = mm::LiveMeshUtil::WritePackedLiveMesh(stdStringFilePath, mmMesh);
	if (!bWriteOK)
		return local::LogMMError("[SendMeshToMeshmixer] Failed to WritePackedLiveMesh");

	int nObjectID = -1;
	bool bSendOK = false;
	if (bConnectOK) {
		mm::StoredCommands sc;

		if (bClearScene)
			sc.AppendSceneCommand_Clear();

		mm::StoredCommands::Key k = sc.AppendSceneCommand_AppendPackedMeshFile(stdStringFilePath.c_str());
		bSendOK = Remote.Send(&sc);
		ensure(bSendOK);
		bSendOK &= sc.GetSceneCommandResult_AppendPackedMeshFile(k, nObjectID);
	}
	local::LogMMOnFailure(bSendOK, TEXT("[SendMeshToMeshmixer] AppendSceneCommand_AppendPackedMeshFile failed"));

	Remote.Disconnect();
	FileManager.Delete(*TempFilename, false, true, true);
	return bSendOK;
}


bool GS::MMAPI::SyncMeshToMeshmixer(const UE::Geometry::FDynamicMesh3& Mesh, int ObjectID, int& NewObjectID)
{
	IFileManager& FileManager = IFileManager::Get();

	FString TempFilename;
	if (!local::GetTempFilename(TempFilename))
		return false;
	std::string stdStringFilePath(TCHAR_TO_UTF8(*TempFilename));

	RemoteControl Remote;
	bool bConnectOK = Remote.Connect(0xAFCF, 0xAFDF);		// these are the standard MM ports
	if (!bConnectOK)
		return local::LogMMError("[SyncMeshToMeshmixer] Failed to connect to Meshmixer");

	// create temp file
	mm::PackedLiveMesh mmMesh;
	local::ConvertToMM(Mesh, mmMesh);

	// write to disk
	bool bWriteOK = mm::LiveMeshUtil::WritePackedLiveMesh(stdStringFilePath, mmMesh);
	if (!bWriteOK)
		return local::LogMMError("[SyncMeshToMeshmixer] Failed to WritePackedLiveMesh");

	int nObjectID = -1;
	bool bSendOK = false;
	if (bConnectOK) {
		mm::StoredCommands sc;

		std::vector<int> objects = { ObjectID };
		sc.AppendSceneCommand_SelectObjects(objects);
		sc.AppendSceneCommand_DeleteSelectedObjects();

		mm::StoredCommands::Key k = sc.AppendSceneCommand_AppendPackedMeshFile(stdStringFilePath.c_str());
		bSendOK = Remote.Send(&sc);
		ensure(bSendOK);
		bSendOK &= sc.GetSceneCommandResult_AppendPackedMeshFile(k, nObjectID);
		if ( bSendOK )
			NewObjectID = nObjectID;
	}
	local::LogMMOnFailure(bSendOK, TEXT("[SyncMeshToMeshmixer] failed to update meshmixer"));

	Remote.Disconnect();
	FileManager.Delete(*TempFilename, false, true, true);
	return bSendOK;
}


bool GS::MMAPI::ReadFromMeshmixer(
	TArray<UE::Geometry::FDynamicMesh3>& Meshes,
	TArray<int>& MMObjectIDs,
	TArray<FString>& MMObjectNames,
	bool bOnlySelected,
	int OnlySpecificObjectID)
{
	IFileManager& FileManager = IFileManager::Get();

	RemoteControl Remote;
	bool bConnectOK = Remote.Connect(0xAFCF, 0xAFDF);		// these are the standard MM ports
	if (!bConnectOK)
		return local::LogMMError("[ReadFromMeshmixer] Failed to connect to Meshmixer");

	MMObjectIDs.Reset();
	if ( OnlySpecificObjectID >= 0 ) {
		MMObjectIDs.Add(OnlySpecificObjectID);
	} else {
		mm::StoredCommands listObjectsCmd;
		mm::StoredCommands::Key listObjectsKey = (bOnlySelected) ?
			listObjectsCmd.AppendSceneCommand_ListSelectedObjects() :
			listObjectsCmd.AppendSceneCommand_ListObjects();
		bool bListOK = Remote.Send(&listObjectsCmd);
		ensure(bListOK);
		local::LogMMOnFailure(bListOK, TEXT("[ReadFromMeshmixer] ListSelectedObjects failed"));
		std::vector<int> objectIDs;
		listObjectsCmd.GetSceneCommandResult_ListSelectedObjects(listObjectsKey, objectIDs);

		for (int i = 0; i < objectIDs.size(); ++i) {
			mm::StoredCommands objectTypeCmd;
			mm::StoredCommands::Key typeKey = objectTypeCmd.AppendSceneCommand_GetObjectType(objectIDs[i]);
			mm::StoredCommands::Key nameKey = objectTypeCmd.AppendSceneCommand_GetObjectName(objectIDs[i]);
			bool bTypeOK = Remote.Send(&objectTypeCmd);
			ensure(bTypeOK);
			mm::any_result any;
			if (objectTypeCmd.GetSceneCommandResult_GetObjectType(typeKey, any)) {
				if (any.type == 1 && any.i == 1 /*Mesh*/) {
					MMObjectIDs.Add(objectIDs[i]);

					FString MeshName = "";
					std::vector<unsigned char> nameBuf;
					if (objectTypeCmd.GetSceneCommandResult_GetObjectName(nameKey, nameBuf)) {
						MeshName = ANSI_TO_TCHAR(reinterpret_cast<const char*>(nameBuf.data()));
					}
					MMObjectNames.Add(MeshName);
				}
			}
		}
	}
	local::LogMMOnFailure(MMObjectIDs.Num() > 0, TEXT("[ReadFromMeshmixer] no available objects in Meshmixer"));

	int NumFailedMeshes = 0;
	Meshes.SetNum(MMObjectIDs.Num());
	for ( int i = 0; i < MMObjectIDs.Num(); ++i ) {
		FDynamicMesh3 TmpMesh;
		if (local::GetMeshFromMeshmixer(Remote, MMObjectIDs[i], TmpMesh))
			Meshes[i] = MoveTemp(TmpMesh);
		else
			NumFailedMeshes++;
	}
	local::LogMMOnFailure((NumFailedMeshes==0), TEXT("[ReadFromMeshmixer] failure extracting some Meshes from Meshmixer"));

	// cleanup
	Remote.Disconnect();
	return (MMObjectIDs.Num() - NumFailedMeshes) > 0;
}


bool GS::MMAPI::IsMeshmixerRunning()
{
	return RemoteControl::CheckIfMMAvailable();

	//RemoteControl Remote;
	//bool bConnectOK = Remote.Connect(0xAFCF, 0xAFDF);		// these are the standard MM ports
	//if (!bConnectOK)
	//	return false;
	//mm::StoredCommands cmd;
	//auto key = cmd.CameraControl_QueryCamera();
	//bool bQueryOK = Remote.Send(&cmd);
	//if (bQueryOK) {
	//	mm::frame3f f; mm::vec3f target; mm::camera_info caminfo;
	//	bQueryOK = cmd.CameraControl_QueryCameraResult(key, f, target, caminfo);
	//}
	//Remote.Disconnect();
	//return bQueryOK;
}

bool GS::MMAPI::TestMeshmixer()
{
	return true;
}

#pragma UE_ENABLE_OPTIMIZATION
