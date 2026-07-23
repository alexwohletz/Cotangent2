// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "Engine/DeveloperSettings.h"
#include "ToolContextInterfaces.h"
#include "GSSceneSettings.generated.h"

// need runtime and editor versions of this?

UENUM()
enum class EGSMeshColorOverrideMode : uint8
{
	None = 0,
	FaceGroups = 1
};


//UCLASS(config=GradientspaceToolCore, MinimalAPI, DefaultConfig)		// what does DefaultConfig do here?
UCLASS(config=GradientspaceSceneSettings, MinimalAPI)		// will be stored in GradientspaceSceneSettings.ini in /Saved/Config/
class UGSSceneSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:

	// UDeveloperSettings 
	virtual FName GetContainerName() const override { return FName("Project"); }
	virtual FName GetCategoryName() const override { return FName("Plugins"); }
	virtual FName GetSectionName() const override { return FName("Gradientspace Scene"); }

#if WITH_EDITOR
	virtual FText GetSectionText() const override;
	virtual FText GetSectionDescription() const override;
#endif

protected:
	UPROPERTY(config)
	bool bFlatShading = true;

	UPROPERTY(config)
	EGSMeshColorOverrideMode MeshColorOverrideMode = EGSMeshColorOverrideMode::None;

	UPROPERTY(config)
	bool bShowWireframe = true;

	UPROPERTY(config)
	bool bShowBoundaries = true;

public:
	static RUNTIMETOOLSSYSTEM_API
	bool GetFlatShading();
	static RUNTIMETOOLSSYSTEM_API
	void SetFlatShading(bool bEnabled);

	static RUNTIMETOOLSSYSTEM_API
	bool GetEnableWireframe();
	static RUNTIMETOOLSSYSTEM_API
	void SetEnableWireframe(bool bEnabled);

	static RUNTIMETOOLSSYSTEM_API
	bool GetShowBoundaries();
	static RUNTIMETOOLSSYSTEM_API
	void SetShowBoundaries(bool bEnabled);

	static RUNTIMETOOLSSYSTEM_API
	EGSMeshColorOverrideMode GetColorOverrideMode();
	static RUNTIMETOOLSSYSTEM_API
	void SetColorOverrideMode(EGSMeshColorOverrideMode NewMode);


protected:
	UPROPERTY(config)
	bool bShowSelectedObjectsGizmo = false;

	UPROPERTY(config)
	EToolContextCoordinateSystem ActiveGizmoCoordSystem = EToolContextCoordinateSystem::Local;

public:

	static RUNTIMETOOLSSYSTEM_API
	bool GetShowSelectedObjectsGizmo();
	static RUNTIMETOOLSSYSTEM_API
	void SetShowSelectedObjectsGizmo(bool bEnabled);

	static RUNTIMETOOLSSYSTEM_API
	EToolContextCoordinateSystem GetActiveGizmoCoordSystem();
	static RUNTIMETOOLSSYSTEM_API
	void SetActiveGizmoCoordSystem(EToolContextCoordinateSystem NewSystem);



protected:
	UPROPERTY(config)
	bool bShowGrid = true;
public:
	static RUNTIMETOOLSSYSTEM_API
	bool GetShowGrid();
	static RUNTIMETOOLSSYSTEM_API
	void SetShowGrid(bool bEnabled);





protected:
	UPROPERTY(config)
	FString	LastSceneFolder = TEXT("");
public:
	static RUNTIMETOOLSSYSTEM_API
	FString GetLastOpenSceneFolder();

	static RUNTIMETOOLSSYSTEM_API
	void SetLastOpenSceneFolder(FString NewFolder);


protected:
	UPROPERTY(config)
	TArray<FString> RecentFilesList;
public:
	static RUNTIMETOOLSSYSTEM_API
	TArray<FString> GetRecentFilesList();

	static RUNTIMETOOLSSYSTEM_API
	void AddFileToRecentList(FString NewFile);


};
