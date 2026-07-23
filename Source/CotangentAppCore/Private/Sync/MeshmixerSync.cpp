#include "Sync/MeshmixerSync.h"

#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "FrameworkUI/GSMenu.h"

#include "MeshmixerAPI.h"

#include "Tasks/Task.h"

using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "MeshimxerSync"

UGSMenu* CT::CreateMeshmixerSyncMenu()
{
	UGSMenu* Menu = NewObject<UGSMenu>();

	Menu->MenuName = TEXT("Sync");
	Menu->Items.Reserve(5);

	FGSMenuItem& ImportItemRoot = Menu->Items.Emplace_GetRef();
	ImportItemRoot.Name = TEXT("Import from MM");
	ImportItemRoot.IsEnabled = &CT::IsMeshmixerAvailable;
	ImportItemRoot.SubItems.Reserve(2);
	{
		FGSMenuItem& ImportAllItem = ImportItemRoot.SubItems.Emplace_GetRef();
		ImportAllItem.Name = TEXT("All Meshes");
		ImportAllItem.Tooltip = LOCTEXT("ImportAllMeshesMenu", "Import All Mesh objects from the active Meshmixer application");
		ImportAllItem.IsEnabled = &CT::IsMeshmixerAvailable;
		ImportAllItem.Action = []() { CT::ImportMeshmixerScene(false); };

		FGSMenuItem& ImportSelectedItem = ImportItemRoot.SubItems.Emplace_GetRef();
		ImportSelectedItem.Name = TEXT("Selected Meshes");
		ImportAllItem.Tooltip = LOCTEXT("ImportSelectedMeshesMenu", "Import Selected Mesh objects from the active Meshmixer application");
		ImportSelectedItem.IsEnabled = &CT::IsMeshmixerAvailable;
		ImportSelectedItem.Action = []() { CT::ImportMeshmixerScene(true); };
	}

	FGSMenuItem& SyncFromItem = Menu->Items.Emplace_GetRef();
	SyncFromItem.Name = TEXT("Sync From MM");
	SyncFromItem.Tooltip = LOCTEXT("SyncFromMMMenu", "Update Mesh Objects previously Imported from Meshmixer with current Meshmixer data");
	SyncFromItem.IsEnabled = &CT::CanSyncWithMeshmixer;
	SyncFromItem.Action = []() { CT::SyncFromMeshmixer(); };

	FGSMenuItem& SyncToItem = Menu->Items.Emplace_GetRef();
	SyncToItem.Name = TEXT("Sync To MM");
	SyncToItem.Tooltip = LOCTEXT("SyncToMMMenu", "Update Meshmixer with changes made to Mesh Objects previously Imported from Meshmixer");
	SyncToItem.IsEnabled = &CT::CanSyncWithMeshmixer;
	SyncToItem.Action = []() { CT::SyncToMeshmixer(); };

	return Menu;
}

namespace local
{
	static double AccumTime = 0;
	static double LastMMCheckTime = -1;
	static bool bMeshmixerRunning = false;

	FCriticalSection RemoteMMLock;
}

void CT::UpdateMeshmixerAvailableState(float deltaTime)
{
	local::AccumTime += deltaTime;
	double checkDelayS = (local::bMeshmixerRunning) ? 5.0 : 1.0;

	bool bCheck = (local::LastMMCheckTime == -1)
		|| (local::AccumTime - local::LastMMCheckTime > checkDelayS);
	if ( bCheck ) {
		local::LastMMCheckTime = local::AccumTime;

		UE::Tasks::Launch(TEXT("UpdateMeshmixerAvailableState"), [&]() {
			FScopeLock lock(&local::RemoteMMLock);
			local::bMeshmixerRunning = GS::MMAPI::IsMeshmixerRunning();
		});
	}
}
bool CT::IsMeshmixerAvailable()
{
	return local::bMeshmixerRunning;
}


void CT::ImportMeshmixerScene(bool bOnlySelected)
{
	FScopeLock lock(&local::RemoteMMLock);

	// disconnect existing objects from meshmixer
	UGSSceneSubsystem::Get()->EnumerateObjectsOfType<UDynamicMeshSO>([](UDynamicMeshSO* MeshSO) {
		MeshSO->ExternalObjectID = -1;
	});

	TArray<FDynamicMesh3> Meshes;
	TArray<int> ObjectIDs;
	TArray<FString> ObjectNames;
	if (!GS::MMAPI::ReadFromMeshmixer(Meshes, ObjectIDs, ObjectNames, bOnlySelected))
		return;

	for (int i = 0; i < Meshes.Num(); ++i)
	{
		FDynamicMesh3 Mesh = MoveTemp(Meshes[i]);
		int ObjectID = ObjectIDs[i];
		FString Name = ObjectNames[i];
		UDynamicMeshSO* SceneObject = UGSSceneSubsystem::Get()->CreateNewMeshSceneObject(
			[&Mesh, ObjectID, Name](UDynamicMeshSO& NewMeshSO) mutable {
				NewMeshSO.Initialize(UGSSceneSubsystem::Get()->TargetWorld, MoveTemp(Mesh));
				NewMeshSO.ExternalObjectID = ObjectID;
				if ( Name.Len() > 0 ) {
					NewMeshSO.EditName([&](FGSObjectName& ObjName) {
						ObjName.BaseName = Name;
					});
				}
			}
		);
	}
}


namespace local
{
	static double CanSyncAccumTime = 0;
	static double LastCanSyncCheckTime = -1;
	static bool bCanSync = false;
}

void CT::UpdateMeshmixerSyncState(float deltaTime)
{
	local::CanSyncAccumTime += deltaTime;
	bool bCheck = (local::LastCanSyncCheckTime == -1)
		|| (local::CanSyncAccumTime - local::LastCanSyncCheckTime > 1);
	if (bCheck) {
		local::LastCanSyncCheckTime = local::CanSyncAccumTime;
		int CountSyncable = 0;
		UGSSceneSubsystem::Get()->EnumerateObjectsOfType<UDynamicMeshSO>([&](UDynamicMeshSO* MeshSO) {
			if (MeshSO->ExternalObjectID >= 0)
				CountSyncable++;
		});
		local::bCanSync = (CountSyncable > 0);
	}
}
bool CT::CanSyncWithMeshmixer()
{
	return CT::IsMeshmixerAvailable() && local::bCanSync;
}


void CT::SyncFromMeshmixer()
{
	FScopeLock lock(&local::RemoteMMLock);

	UGSSceneSubsystem::Get()->EnumerateObjectsOfType<UDynamicMeshSO>([](UDynamicMeshSO* MeshSO) {
		if (MeshSO->ExternalObjectID < 0)
			return;
		TArray<FDynamicMesh3> Mesh; TArray<int> ID; TArray<FString> Name;
		if (!GS::MMAPI::ReadFromMeshmixer(Mesh, ID, Name, false, MeshSO->ExternalObjectID))
			return;
		if (Mesh.Num() == 1) {
			MeshSO->EditMesh([&](FDynamicMesh3& WriteMesh) {
				WriteMesh = MoveTemp(Mesh[0]);
			});
		}
	});
}

void CT::SyncToMeshmixer()
{
	FScopeLock lock(&local::RemoteMMLock);

	UGSSceneSubsystem::Get()->EnumerateObjectsOfType<UDynamicMeshSO>([](UDynamicMeshSO* MeshSO) {
		if (MeshSO->ExternalObjectID < 0)
			return;
		FDynamicMesh3 Mesh = MeshSO->GetMeshCopy();
		int NewID = -1;
		if (GS::MMAPI::SyncMeshToMeshmixer(Mesh, MeshSO->ExternalObjectID, NewID))
			MeshSO->ExternalObjectID = NewID;
	});
}


#undef LOCTEXT_NAMESPACE