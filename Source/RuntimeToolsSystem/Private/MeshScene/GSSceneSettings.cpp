// Copyright Gradientspace Corp. All Rights Reserved.
#include "MeshScene/GSSceneSettings.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"

#define LOCTEXT_NAMESPACE "UGSSceneSettings"


#if WITH_EDITOR
FText UGSSceneSettings::GetSectionText() const
{
	return LOCTEXT("SettingsName", "Gradientspace Scene");
}
FText UGSSceneSettings::GetSectionDescription() const
{
	return LOCTEXT("SettingsDescription", "Gradientspace Scene Settings");
}
#endif


#define GET_SETTINGS_VALUE(MEMBERNAME, DEFAULTVALUE) \
		if (const UGSSceneSettings* Settings = GetDefault<UGSSceneSettings>()) \
			return Settings->MEMBERNAME; \
		return DEFAULTVALUE; 

#define SET_SETTINGS_VALUE(MEMBERNAME, NEWVALUE) \
	bool WAS_MODIFIED = false; \
	if (UGSSceneSettings* Settings = GetMutableDefault<UGSSceneSettings>()) { \
		if (Settings->MEMBERNAME != NEWVALUE) { \
			Settings->MEMBERNAME = NEWVALUE; \
			Settings->SaveConfig(); \
			WAS_MODIFIED = true; \
		} \
	} 



bool UGSSceneSettings::GetFlatShading()
{
	GET_SETTINGS_VALUE(bFlatShading, true);
}
void UGSSceneSettings::SetFlatShading(bool bEnabled)
{
	SET_SETTINGS_VALUE(bFlatShading, bEnabled);
	if (WAS_MODIFIED)
		UGSSceneSubsystem::Get()->OnMeshSceneSettingsChanged();
}


bool UGSSceneSettings::GetEnableWireframe() {
	GET_SETTINGS_VALUE(bShowWireframe, true);
}
void UGSSceneSettings::SetEnableWireframe(bool bEnabled) {
	SET_SETTINGS_VALUE(bShowWireframe, bEnabled);
	if (WAS_MODIFIED)
		UGSSceneSubsystem::Get()->OnMeshSceneSettingsChanged();
}

bool UGSSceneSettings::GetShowBoundaries() {
	GET_SETTINGS_VALUE(bShowBoundaries, true);
}
void UGSSceneSettings::SetShowBoundaries(bool bEnabled) {
	SET_SETTINGS_VALUE(bShowBoundaries, bEnabled);
	if (WAS_MODIFIED)
		UGSSceneSubsystem::Get()->OnMeshSceneSettingsChanged();
}



EGSMeshColorOverrideMode UGSSceneSettings::GetColorOverrideMode()
{
	if (const UGSSceneSettings* Settings = GetDefault<UGSSceneSettings>())
		return Settings->MeshColorOverrideMode;
	return EGSMeshColorOverrideMode::None;
}
void UGSSceneSettings::SetColorOverrideMode(EGSMeshColorOverrideMode NewMode)
{
	if (UGSSceneSettings* Settings = GetMutableDefault<UGSSceneSettings>())
	{
		if (Settings->MeshColorOverrideMode != NewMode) {
			Settings->MeshColorOverrideMode = NewMode;
			Settings->SaveConfig();
			UGSSceneSubsystem::Get()->OnMeshSceneSettingsChanged();
		}
	}
}




bool UGSSceneSettings::GetShowSelectedObjectsGizmo() {
	GET_SETTINGS_VALUE(bShowSelectedObjectsGizmo, true);
}
void UGSSceneSettings::SetShowSelectedObjectsGizmo(bool bEnabled) {
	SET_SETTINGS_VALUE(bShowSelectedObjectsGizmo, bEnabled);
	if (WAS_MODIFIED)
		URuntimeToolsFrameworkSubsystem::Get()->UpdateGizmoRelatedState();
}



EToolContextCoordinateSystem UGSSceneSettings::GetActiveGizmoCoordSystem()
{
	GET_SETTINGS_VALUE(ActiveGizmoCoordSystem, EToolContextCoordinateSystem::Local);
}
void UGSSceneSettings::SetActiveGizmoCoordSystem(EToolContextCoordinateSystem NewSystem)
{
	SET_SETTINGS_VALUE(ActiveGizmoCoordSystem, NewSystem);
	if (WAS_MODIFIED)
		URuntimeToolsFrameworkSubsystem::Get()->UpdateGizmoRelatedState();
}

bool UGSSceneSettings::GetShowGrid() {
	GET_SETTINGS_VALUE(bShowGrid, true);
}
void UGSSceneSettings::SetShowGrid(bool bEnabled) {
	SET_SETTINGS_VALUE(bShowGrid, bEnabled);
}


FString UGSSceneSettings::GetLastOpenSceneFolder()
{
	// do something about this later...
	FString DefaultRootFolder = "C:\\";
	if ( FPaths::DirectoryExists("C:\\scratch") )
		DefaultRootFolder = "C:\\scratch";

	UGSSceneSettings* Settings = GetMutableDefault<UGSSceneSettings>();
	if (!Settings)
		return DefaultRootFolder;

	if (Settings->LastSceneFolder.IsEmpty() || FPaths::DirectoryExists(Settings->LastSceneFolder) == false)
	{
		Settings->LastSceneFolder = DefaultRootFolder;

		// this is wrong if Documents folder is in OneDrive...argh
		//FString UserDir = FPlatformMisc::GetEnvironmentVariable(TEXT("USERPROFILE"));
		//FString DocumentsDir = FPaths::Combine(UserDir, "Documents");
		//Settings->LastSceneFolder = FPaths::DirectoryExists(DocumentsDir) ? DocumentsDir : DefaultRootFolder;
	}

	return Settings->LastSceneFolder;
}



TArray<FString> UGSSceneSettings::GetRecentFilesList()
{
	TArray<FString> ResultList;

	UGSSceneSettings* Settings = GetMutableDefault<UGSSceneSettings>();
	if (!Settings)
		return ResultList;

	for (FString FilePath : Settings->RecentFilesList) {
		if (FPaths::FileExists(FilePath))
			ResultList.Add(FilePath);
	}

	return ResultList;
}

void UGSSceneSettings::AddFileToRecentList(FString NewFile)
{
	const int MaxRecentFiles = 20;

	UGSSceneSettings* Settings = GetMutableDefault<UGSSceneSettings>();
	if (!Settings)
		return;

	int32 ExistingIndex = Settings->RecentFilesList.IndexOfByKey(NewFile);
	if (ExistingIndex == INDEX_NONE) {
		Settings->RecentFilesList.Insert(NewFile, 0);
		if (Settings->RecentFilesList.Num() > MaxRecentFiles)
			Settings->RecentFilesList.SetNum(MaxRecentFiles, EAllowShrinking::No);
	}
	else if ( ExistingIndex != 0 ) {
		Settings->RecentFilesList.RemoveAt(ExistingIndex, EAllowShrinking::No);
		Settings->RecentFilesList.Insert(NewFile, 0);
	}
}


#undef LOCTEXT_NAMESPACE