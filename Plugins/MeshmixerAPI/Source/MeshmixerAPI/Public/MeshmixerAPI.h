#pragma once

namespace UE::Geometry{	class FDynamicMesh3; }


namespace GS::MMAPI
{

MESHMIXERAPI_API
bool TestMeshmixer();

MESHMIXERAPI_API
bool IsMeshmixerRunning();

MESHMIXERAPI_API 
bool SendMeshToMeshmixer(const UE::Geometry::FDynamicMesh3& Mesh, bool bClearScene);

MESHMIXERAPI_API
bool SyncMeshToMeshmixer(const UE::Geometry::FDynamicMesh3& Mesh, int ObjectID, int& NewObjectID);

MESHMIXERAPI_API
bool ReadFromMeshmixer(
	TArray<UE::Geometry::FDynamicMesh3>& Meshes,
	TArray<int>& MMObjectIDs,
	TArray<FString>& MMObjectNames,
	bool bOnlySelected = false,
	int OnlySpecificObjectID = -1);



}