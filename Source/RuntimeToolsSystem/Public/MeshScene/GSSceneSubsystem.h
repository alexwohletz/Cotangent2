#pragma once

//#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "InteractiveToolsContext.h"

#include "MeshScene/GSSceneObject.h"

#include "GSSceneSubsystem.generated.h"

class FMeshSceneSelectionChange;
class FAddRemoveSceneObjectChange;
class UDynamicMeshSO;
class UModelGridSO;
class UMaterialInstanceDynamic;
class UGSMaterial;

namespace GS { class SceneRepo; }

/**
 * UGSSceneSubsystem manages a "Scene" of "SceneObjects", currently only URuntimeMeshSceneObject (SO).
 *
 * Use CreateNewSceneObject() to create a new SO, and the various Delete functions to remove them.
 * These changes will be undo-able, ie they will send Change events to the USceneHistoryManager instance.
 * 
 * An active Selection Set is tracked, and there are API functions for modifying this Selection set, also undo-able.
 * 
 * Cast rays into the scene using FindNearestHitObject()
 */
UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSSceneSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static void InitializeSingleton(UGSSceneSubsystem* Subsystem);
	static UGSSceneSubsystem* Get();
protected:
	static UGSSceneSubsystem* InstanceSingleton;

public:
	// UGameInstanceSubsystem API
	virtual void Deinitialize() override;

	// UGSSceneSubsystem API
	virtual void InitializeToolsContext(UWorld* TargetWorld, IToolsContextTransactionsAPI* TransactionsAPI);


public:
	UPROPERTY()
	UWorld* TargetWorld;

	UPROPERTY()
	UMaterialInstanceDynamic* StandardMeshMaterial;

	UPROPERTY()
	UMaterialInstanceDynamic* StandardModelGridMaterial;

	UPROPERTY()
	UMaterialInstanceDynamic* SelectedMaterial;

	UPROPERTY()
	UMaterialInstanceDynamic* MeshSelectionMaterial;

	UPROPERTY()
	UMaterialInstanceDynamic* SectionPlaneMaterial;

	UPROPERTY()
	UMaterialInterface* WireframeMaterial;


	//! Get-or-create a shared MID for Source. Returns the same MID on subsequent calls with
	//! the same Source. Returns nullptr if Source is null or the parent material fails to load.
	UMaterialInterface* CreateMaterialInstance(UGSMaterial* Source);

	//! Create a new MID populated from Source. Each call returns a distinct MID; intended for
	//! callers that need to override per-instance parameters such as BaseColor. Caller must
	//! release via DestroyDerivedMaterial(). Returns nullptr on failure.
	UMaterialInstanceDynamic* CreateDerivedMaterial(UGSMaterial* Source);

	//! Release a MID previously returned by CreateDerivedMaterial(). Safe to call with nullptr.
	void DestroyDerivedMaterial(UMaterialInstanceDynamic* MID);

	//! Re-apply Source's current BaseColor / scalar parameters onto the cached MID returned
	//! by CreateMaterialInstance(Source). Use this after mutating the GSMaterial's data
	//! (e.g., committing a painted FImage back to BaseColor) so that all live references to
	//! the cached MID — including non-active slots in a paint preview, and the underlying
	//! DynamicMeshSO's material array — pick up the new pixels. No-op if Source has no
	//! cached MID yet.
	void RefreshMaterialInstance(UGSMaterial* Source);


public:

	//UFUNCTION(BlueprintCallable)		// todo make separate BP API that supports parameters...
	UDynamicMeshSO* CreateNewMeshSceneObject(
		TFunctionRef<void(UDynamicMeshSO&)> InitializeFunc,
		int RequestObjectID = -1,
		bool bEmitChangeAndNotify = true
	);

	//UFUNCTION(BlueprintCallable)		// todo make separate BP API that supports parameters...
	virtual UModelGridSO* CreateNewGridSceneObject(
		TFunctionRef<void(UModelGridSO&)> GridInitializer,
		int RequestObjectID = -1
	);	


	UFUNCTION(BlueprintCallable)
	UGSSceneObject* FindSceneObjectByActor(AActor* Actor);

	UFUNCTION(BlueprintCallable)
	UGSSceneObject* FindSceneObjectByID(int ObjectID);

	UFUNCTION(BlueprintCallable)
	bool DeleteSceneObject(UGSSceneObject* Object);

	UFUNCTION(BlueprintCallable)
	bool DeleteAllSceneObjects(bool bEmitTransactions = true);

	UFUNCTION(BlueprintCallable)
	bool DeleteSelectedSceneObjects();

	UFUNCTION(BlueprintCallable)
	bool DuplicateSelectedSceneObjects();

	bool DeleteSelectedSceneObjects(AActor* SkipActor);


	DECLARE_MULTICAST_DELEGATE_OneParam(FMeshSceneChangedEvent, UGSSceneSubsystem*);
	FMeshSceneChangedEvent OnSceneModified;

public:

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	int GetNumObjects() const { return SceneObjects.Num(); }

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	TArray<UGSSceneObject*> GetAllObjects() const { return SceneObjects; }

	const TArray<UGSSceneObject*>& GetAllObjectsRef() const { return SceneObjects; }

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	TArray<UGSSceneObject*> GetSelection() const { return SelectedSceneObjects; }

	const TArray<UGSSceneObject*>& GetSelectionRef() const { return SelectedSceneObjects; }

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	bool HasSelection() const;

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void ClearSelection();

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void ClearElementOrMeshSelection();

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void SetSelected(UGSSceneObject* SceneObject, bool bDeselect = false, bool bDeselectOthers = true);

	//UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")		// TArrayView not exposed to BP
	void SetSelected(TArrayView<UGSSceneObject*> Objects, bool bDeselect = false, bool bDeselectOthers = true);

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void ToggleSelected(UGSSceneObject* SceneObject);

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void SetSelection(const TArray<UGSSceneObject*>& SceneObjects);

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void SelectAll();


	DECLARE_MULTICAST_DELEGATE_OneParam(FMeshSceneSelectionChangedEvent, UGSSceneSubsystem*);
	FMeshSceneSelectionChangedEvent OnSelectionModified;


public:

	template<typename ClassType>
	void EnumerateObjectsOfType( TFunctionRef<void(ClassType*)> EnumerateFunc ) {
		for (UGSSceneObject* Obj : SceneObjects) {
			if (ClassType* CastObj = Cast<ClassType>(Obj)) {
				EnumerateFunc(CastObj);
			}
		}
	}


public:
	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void ShowAllObjects() const;

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void SetSelectedObjectsVisibility(bool bShow) const;

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	FBox GetActiveSelectionBounds() const;


	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	UGSSceneObject* FindNearestHitObject(FRay Ray, FGSHitResult& HitResult, double MaxDistance = 0);


protected:

	IToolsContextTransactionsAPI* TransactionsAPI = nullptr;

	// Tracks UMaterialInstanceDynamic instances created by CreateMaterialInstance so that
	// OnMeshSceneSettingsChanged can update wireframe/vertex-color flags on each one, and
	// so that materials can be released when their owning SceneObject is removed.
	UPROPERTY()
	TMap<TObjectPtr<UGSMaterial>, TObjectPtr<UMaterialInstanceDynamic>> GSMaterialToMID;

	// MIDs returned by CreateDerivedMaterial. Tracked here so OnMeshSceneSettingsChanged can
	// update wireframe/vertex-color flags on each one. Caller-owned: entries are added by
	// CreateDerivedMaterial and removed by DestroyDerivedMaterial.
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> TrackedDerivedMIDs;

	UPROPERTY()
	TArray<UGSSceneObject*> SceneObjects;

	void SetSceneObjectID(UGSSceneObject* Object, int RequestObjectID = -1);
	void AddSceneObjectInternal(UGSSceneObject* Object, bool bIsUndoRedo);
	void RemoveSceneObjectInternal(UGSSceneObject* Object, bool bIsUndoRedo);

	UPROPERTY()
	TArray<UGSSceneObject*> SelectedSceneObjects;

	void SetSelectionInternal(const TArray<UGSSceneObject*>& SceneObjects);
	bool ClearSelectionInternal();
	bool ModifySelectionInternal(TArrayView<UGSSceneObject*> Objects, bool bDeselect, bool bDeselectOthers);
	
	TUniquePtr<FMeshSceneSelectionChange> ActiveSelectionChange;
	void BeginSelectionChange(bool bEmitTransactions = true);
	void EndSelectionChange(bool bEmitTransactions = true);

	friend class FMeshSceneSelectionChange;
	friend class FAddRemoveSceneObjectChange;

	void OnDeselectObject(UGSSceneObject* Object);
	void OnSelectObject(UGSSceneObject* Object);

	// mesh selection

	UPROPERTY()
	TObjectPtr<UGSSceneObject> ActiveSelectionTarget = nullptr;

	void TryEnableElementSelection();
	void TryClearActiveElementSelection(UGSSceneObject* IgnoreIfThisSO = nullptr);

	void MakeNameUnique(UGSSceneObject* SO) const;


	void UpdateSceneSettings(TArrayView<UGSSceneObject*> Objects);

public:
	void OnMeshSceneSettingsChanged();	



	// maybe should be passing Delegate objects here? not sure...
protected:
	TArray<TFunction<void(void)>> PendingEndOfFrameActions;
	int NumPendingEndOfFrameActions = 0;
	FCriticalSection EndOfFrameActionsLock;
public:
	void RegisterEndOfFrameSceneAction(TFunction<void(void)>&& Func);
	void RunEndOfFrameSceneActions();



	// does this belong here? 
protected:
	TSharedPtr<GS::SceneRepo> CurrentSceneStorage;
	bool bIsCurrentSceneSaved = false;
	int LastSavedChangeIndex = -1;
public:
	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void NewScene(bool bSilent = false);
	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void SaveCurrentScene();
	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void SaveCurrentSceneAs(FString UseFileName = TEXT(""));
	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void LoadScene(FString LoadFilePath = TEXT(""));

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void GetSceneInfo(bool& bHaveActiveSceneFile, FString& CurrentFilename, FString& CurrentFilePath, bool& bIsModified) const;

	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	bool HaveActiveSceneFile() const;


	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void SaveAsNewVersion();
	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void SwitchToVersion(bool bPrevious, bool bSilentOnMissingFile = false);

	// bInteractive=true opens the Import Mesh tool normally for the user to confirm.
	// bInteractive=false drives a non-interactive import: the tool auto-Accepts itself
	// once the background load completes (no caller-side Accept needed - avoids racing
	// the async import). Used by e.g. the BunnyKey shortcut.
	UFUNCTION(BlueprintCallable, Category = "UGSSceneSubsystem")
	void ImportMeshFile(FString File, bool bInteractive = true);
};





/**
 * FMeshSelectionChange represents an reversible change to a UMeshSelectionSet
 */
class RUNTIMETOOLSSYSTEM_API FMeshSceneSelectionChange : public FToolCommandChange
{
public:
	TArray<UGSSceneObject*> OldSelection;
	TArray<UGSSceneObject*> NewSelection;

	virtual void Apply(UObject* Object) override;
	virtual void Revert(UObject* Object) override;
	virtual FString ToString() const override { return TEXT("FMeshSceneSelectionChange"); }
};



class RUNTIMETOOLSSYSTEM_API FAddRemoveSceneObjectChange : public FToolCommandChange
{
public:
	UGSSceneObject* SceneObject;
	bool bAdded = true;

public:
	virtual void Apply(UObject* Object) override;
	virtual void Revert(UObject* Object) override;
	virtual FString ToString() const override { return TEXT("FAddRemoveSceneObjectChange"); }
};

