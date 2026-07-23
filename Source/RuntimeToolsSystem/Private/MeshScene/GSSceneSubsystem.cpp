#include "MeshScene/GSSceneSubsystem.h"
#include "GSToolsSystem.h"
#include "GameFramework/GameModeBase.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"

#include "BoxTypes.h"

#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/ModelGridSO.h"
#include "MeshScene/GSSceneSettings.h"
#include "MeshScene/GSSceneRepo.h"
#include "MeshScene/GSMaterial.h"

#include "Platform/GSPlatformSubsystem.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "MeshScene/SceneHistoryManager.h"
#include "Tools/GSAppImportMeshTool.h"

#include "Misc/MessageDialog.h"

#include "Engine/Engine.h"  // for GEngine

using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UGSSceneSubsystem"

UGSSceneSubsystem* UGSSceneSubsystem::InstanceSingleton = nullptr;

void UGSSceneSubsystem::InitializeSingleton(UGSSceneSubsystem* Subsystem)
{
	check(InstanceSingleton == nullptr);
	InstanceSingleton = Subsystem;

	// todo: expose these somehow?

	UMaterial* DefaultObjectMaterial = LoadObject<UMaterial>(nullptr, TEXT("/Game/RuntimeToolsFrameworkMaterials/DefaultObjectMaterial"));
	if (!DefaultObjectMaterial)
		DefaultObjectMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
	InstanceSingleton->StandardMeshMaterial = UMaterialInstanceDynamic::Create(DefaultObjectMaterial, InstanceSingleton);
		
	UMaterial* DefaultGridMaterial = LoadObject<UMaterial>(nullptr, TEXT("/Game/RuntimeToolsFrameworkMaterials/M_ModelGridDefault"));
	if (!DefaultGridMaterial)
		DefaultGridMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
	InstanceSingleton->StandardModelGridMaterial = UMaterialInstanceDynamic::Create(DefaultGridMaterial, InstanceSingleton);

	UMaterial* SelectionMaterial = LoadObject<UMaterial>(nullptr, TEXT("/Game/RuntimeToolsFrameworkMaterials/SelectedMaterial"));
	if (!SelectionMaterial)
		SelectionMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
	InstanceSingleton->SelectedMaterial = UMaterialInstanceDynamic::Create(SelectionMaterial, InstanceSingleton);

	UMaterial* MeshSelectionMaterial = LoadObject<UMaterial>(nullptr, TEXT("/Game/RuntimeToolsFrameworkMaterials/M_MeshSelection"));
	if (!MeshSelectionMaterial)
		MeshSelectionMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
	InstanceSingleton->MeshSelectionMaterial = UMaterialInstanceDynamic::Create(MeshSelectionMaterial, InstanceSingleton);

	UMaterial* SectionPlaneMaterial = LoadObject<UMaterial>(nullptr, TEXT("/Game/RuntimeToolsFrameworkMaterials/M_SectionPlane"));
	if (!SectionPlaneMaterial)
		SectionPlaneMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
	InstanceSingleton->SectionPlaneMaterial = UMaterialInstanceDynamic::Create(SectionPlaneMaterial, InstanceSingleton);

	UMaterial* WireframeMaterial = LoadObject<UMaterial>(nullptr, TEXT("/Game/RuntimeToolsFrameworkMaterials/WireframeMaterial"));
	WireframeMaterial = (WireframeMaterial) ? WireframeMaterial : UMaterial::GetDefaultMaterial(MD_Surface);
	InstanceSingleton->WireframeMaterial = WireframeMaterial;
	GEngine->WireframeMaterial = WireframeMaterial;

	// not great to use this as we won't see selection highlight then...
	UBaseDynamicMeshComponent::SetDefaultVertexColorMaterial(InstanceSingleton->StandardMeshMaterial);
}


UGSSceneSubsystem* UGSSceneSubsystem::Get()
{
	return InstanceSingleton;
}


void UGSSceneSubsystem::Deinitialize()
{
	InstanceSingleton = nullptr;
}

namespace local {
	static void frame_action_noop(void) {}
}

void UGSSceneSubsystem::InitializeToolsContext(UWorld* targetWorld, IToolsContextTransactionsAPI* transactionsAPI)
{
	this->TargetWorld = targetWorld;
	TransactionsAPI = transactionsAPI;

	PendingEndOfFrameActions.SetNum(64);		// try to avoid ever having this resize...
	for (int i = 0; i < 64; ++i)
		PendingEndOfFrameActions[i] = &local::frame_action_noop;
}

void UGSSceneSubsystem::MakeNameUnique(UGSSceneObject* RenameSO) const
{
	FGSObjectName RenameName = RenameSO->GetObjectName();
	FString BaseName = RenameName.GetBaseName();
	int ExistingID = RenameName.HasUniqueID() ? RenameName.GetUniqueID() : -1;

	int MaxUniqueID = -1;
	bool bSawExistingID = false;
	for (UGSSceneObject* SO : SceneObjects) {
		if (SO->GetObjectName().GetBaseName() == BaseName) {
			int SOUniqueID = SO->GetObjectName().GetUniqueID();
			if (SOUniqueID > 0 && SOUniqueID == ExistingID)
				bSawExistingID = true;
			MaxUniqueID = FMath::Max(SOUniqueID, MaxUniqueID);
		}
	}
	if (ExistingID >= 0 && bSawExistingID == false)
		return;		// RenameSO already had an assigned UniqueID, and we didn't find any mesh that has the same ID

	while (true) {
		int NewUniqueID = MaxUniqueID + 1;
		FGSObjectName NewName(BaseName, NewUniqueID);
		FString NewNameString = NewName.ToString();

		// in case some name explicitly has this token...
		for (UGSSceneObject* SO : SceneObjects) {
			if (SO->GetObjectName().ToString() == NewNameString) {
				MaxUniqueID++;
				break;
			}
		}

		if (NewUniqueID == MaxUniqueID + 1) {
			RenameSO->EditName([&](FGSObjectName& EditName) {
				EditName.UniqueID = NewUniqueID;
			});
			break;
		}
	}
}

void UGSSceneSubsystem::SetSceneObjectID(UGSSceneObject* SceneObject, int RequestObjectID)
{
	if (RequestObjectID > 0) {
		UGSSceneObject* ExistingObject = FindSceneObjectByID(RequestObjectID);
		if (ExistingObject != nullptr)
			RequestObjectID = -1;
	}

	if (RequestObjectID > 0) {
		SceneObject->EditObjectID([&](int& ID) {
			ID = RequestObjectID;
		});
	}
	else {
		// make sure this object ID is unique, in case someone messed with it...
		// (loop terminates because SceneObject is not yet in SceneObjects, so it
		//  cannot match itself, and there are finitely many existing objects)
		while (FindSceneObjectByID(SceneObject->GetObjectID()) != nullptr) {
			SceneObject->EditObjectID([&](int& ID) { ID = ID + 1; });
		}
	}
}


// todo this approach (having Scene create new objects) has become a bit convoluted
// and maybe needs to be re-thought
UDynamicMeshSO* UGSSceneSubsystem::CreateNewMeshSceneObject(TFunctionRef<void(UDynamicMeshSO&)> InitializeFunc,
	int RequestObjectID,
	bool bEmitChangeAndNotify)
{
	UDynamicMeshSO* SceneObject = NewObject<UDynamicMeshSO>(this);
	InitializeFunc(*SceneObject);

	MakeNameUnique(SceneObject);
	SetSceneObjectID(SceneObject, RequestObjectID);

	SceneObject->SetAllMaterials(StandardMeshMaterial);
	UpdateSceneSettings(TStaticArray<UGSSceneObject*, 1>(SceneObject));

	AddSceneObjectInternal(SceneObject, false);

	if (bEmitChangeAndNotify && TransactionsAPI)
	{
		TUniquePtr<FAddRemoveSceneObjectChange> AddChange = MakeUnique<FAddRemoveSceneObjectChange>();
		AddChange->SceneObject = SceneObject;
		AddChange->bAdded = true;
		// use SceneObject as target so that transaction will keep it from being GC'd
		URuntimeToolsFrameworkSubsystem::Get()->AppendChange(SceneObject, MoveTemp(AddChange), LOCTEXT("AddObjectChange", "Add SceneObject"), true);
	}
	
	if (bEmitChangeAndNotify)
		OnSceneModified.Broadcast(this);
	return SceneObject;
}



UModelGridSO* UGSSceneSubsystem::CreateNewGridSceneObject(
		TFunctionRef<void(UModelGridSO&)> GridInitializer,
		int RequestObjectID)
{
	UModelGridSO* SceneObject = NewObject<UModelGridSO>(this);
	SceneObject->Initialize(TargetWorld);
	SceneObject->SetAllMaterials(StandardModelGridMaterial);
	GridInitializer(*SceneObject);
	
	MakeNameUnique(SceneObject);
	SetSceneObjectID(SceneObject, RequestObjectID);

	AddSceneObjectInternal(SceneObject, false);

	if (TransactionsAPI)
	{
		TUniquePtr<FAddRemoveSceneObjectChange> AddChange = MakeUnique<FAddRemoveSceneObjectChange>();
		AddChange->SceneObject = SceneObject;
		AddChange->bAdded = true;
		// use SceneObject as target so that transaction will keep it from being GC'd
		URuntimeToolsFrameworkSubsystem::Get()->AppendChange(SceneObject, MoveTemp(AddChange), LOCTEXT("AddObjectChange", "Add SceneObject"), true);
	}

	//UpdateSceneSettings({ SceneObject });

	OnSceneModified.Broadcast(this);
	return SceneObject;
}



UGSSceneObject* UGSSceneSubsystem::FindSceneObjectByActor(AActor* Actor)
{
	for (UGSSceneObject* SceneObject : SceneObjects)
	{
		if (SceneObject->GetActor() == Actor)
			return SceneObject;
	}
	return nullptr;
}
UGSSceneObject* UGSSceneSubsystem::FindSceneObjectByID(int ObjectID)
{
	for (UGSSceneObject* SceneObject : SceneObjects)
	{
		if (SceneObject->GetObjectID() == ObjectID)
			return SceneObject;
	}
	return nullptr;
}


bool UGSSceneSubsystem::DeleteSceneObject(UGSSceneObject* SceneObject)
{
	if (SceneObjects.Contains(SceneObject))
	{
		if (TransactionsAPI)
			TransactionsAPI->BeginUndoTransaction(LOCTEXT("DeleteObjectChange", "Delete Object"));

		if (SelectedSceneObjects.Contains(SceneObject))
		{
			BeginSelectionChange();
			SelectedSceneObjects.Remove(SceneObject);
			OnDeselectObject(SceneObject);
			EndSelectionChange();
			OnSelectionModified.Broadcast(this);
		}

		RemoveSceneObjectInternal(SceneObject, true);

		if (TransactionsAPI)
		{
			TUniquePtr<FAddRemoveSceneObjectChange> RemoveChange = MakeUnique<FAddRemoveSceneObjectChange>();
			RemoveChange->SceneObject = SceneObject;
			RemoveChange->bAdded = false;
			// use SceneObject as target so that transaction will keep it from being GC'd
			// (wow that is really horrible...could use TStrongObjectPtr in the Change!!)
			URuntimeToolsFrameworkSubsystem::Get()->AppendChange(SceneObject, MoveTemp(RemoveChange), LOCTEXT("RemoveObjectChange", "Delete SceneObject"), true);
		}

		if (TransactionsAPI)
			TransactionsAPI->EndUndoTransaction();

		OnSceneModified.Broadcast(this);
		return true;
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[UGSSceneSubsystem::DeleteSceneObject] Tried to delete non-existant SceneObject"));
		return false;
	}
}


bool UGSSceneSubsystem::DeleteSelectedSceneObjects()
{
	return DeleteSelectedSceneObjects(nullptr);
}

bool UGSSceneSubsystem::DeleteSelectedSceneObjects(AActor* SkipActor)
{
	if (SelectedSceneObjects.Num() == 0) return false;

	if (TransactionsAPI)
	{
		TransactionsAPI->BeginUndoTransaction(LOCTEXT("DeleteSelectedObjectsChange", "Delete Objects"));
	}

	TArray<UGSSceneObject*> DeleteObjects = SelectedSceneObjects;

	BeginSelectionChange();
	for (UGSSceneObject* SO : SelectedSceneObjects)
		OnDeselectObject(SO);
	SelectedSceneObjects.Reset();
	EndSelectionChange();

	for (UGSSceneObject* SceneObject : DeleteObjects)
	{
		if (SceneObject->GetActor() == SkipActor)
			continue;

		RemoveSceneObjectInternal(SceneObject, true);

		if (TransactionsAPI) {
			TUniquePtr<FAddRemoveSceneObjectChange> RemoveChange = MakeUnique<FAddRemoveSceneObjectChange>();
			RemoveChange->SceneObject = SceneObject;
			RemoveChange->bAdded = false;
			// use SceneObject as target so that transaction will keep it from being GC'd
			URuntimeToolsFrameworkSubsystem::Get()->AppendChange(SceneObject, MoveTemp(RemoveChange), LOCTEXT("RemoveObjectChange", "Delete SceneObject"), true);
		}
	}

	if (TransactionsAPI)
	{
		TransactionsAPI->EndUndoTransaction();
	}

	OnSelectionModified.Broadcast(this);
	OnSceneModified.Broadcast(this);
	return true;
}


bool UGSSceneSubsystem::DeleteAllSceneObjects(bool bEmitTransactions)
{
	if (SceneObjects.Num() == 0) 
		return true;

	if (TransactionsAPI && bEmitTransactions)
		TransactionsAPI->BeginUndoTransaction(LOCTEXT("DeleteSelectedObjectsChange", "Delete Objects"));

	TArray<UGSSceneObject*> DeleteObjects = SceneObjects;

	if (SelectedSceneObjects.Num() > 0) {
		BeginSelectionChange(bEmitTransactions);
		for (UGSSceneObject* SO : SelectedSceneObjects)
			OnDeselectObject(SO);
		SelectedSceneObjects.Reset();
		EndSelectionChange(bEmitTransactions);
	}

	for (UGSSceneObject* SceneObject : DeleteObjects)
	{
		RemoveSceneObjectInternal(SceneObject, true);
		if (TransactionsAPI && bEmitTransactions) {
			TUniquePtr<FAddRemoveSceneObjectChange> RemoveChange = MakeUnique<FAddRemoveSceneObjectChange>();
			RemoveChange->SceneObject = SceneObject;
			RemoveChange->bAdded = false;
			// use SceneObject as target so that transaction will keep it from being GC'd
			URuntimeToolsFrameworkSubsystem::Get()->AppendChange(SceneObject, MoveTemp(RemoveChange), LOCTEXT("RemoveObjectChange", "Delete SceneObject"), true);
		}
	}

	if (TransactionsAPI && bEmitTransactions) 
		TransactionsAPI->EndUndoTransaction();

	OnSelectionModified.Broadcast(this);
	OnSceneModified.Broadcast(this);
	return true;
}



bool UGSSceneSubsystem::DuplicateSelectedSceneObjects()
{
	if (SceneObjects.Num() == 0 || SelectedSceneObjects.Num() == 0)
		return false;

	GS::BeginChanges(LOCTEXT("DuplicateObjects", "Duplicate"));

	TArray<UGSSceneObject*> CurSelection = SelectedSceneObjects;

	TArray<UGSSceneObject*> NewObjects;
	for (UGSSceneObject* SceneObject : CurSelection)
	{
		UGSSceneObject* NewSO = SceneObject->TryDuplicate();
		NewObjects.Add(NewSO);

		TUniquePtr<FAddRemoveSceneObjectChange> AddChange = MakeUnique<FAddRemoveSceneObjectChange>();
		AddChange->SceneObject = NewSO;
		AddChange->bAdded = true;
		GS::AddChange(SceneObject, MoveTemp(AddChange), LOCTEXT("DuplicateSO", "Duplicate SceneObject"), true);
		// use SceneObject as target so that transaction will keep it from being GC'd
	}

	bool bSceneModified = (NewObjects.Num() > 0);
	bool bSelectionModified = bSceneModified ? ModifySelectionInternal(NewObjects, false, true) : false;

	GS::EndChanges();

	if (bSceneModified)
		OnSceneModified.Broadcast(this);
	if (bSelectionModified)
		OnSelectionModified.Broadcast(this);
	return true;
}



bool UGSSceneSubsystem::HasSelection() const
{
	return (SelectedSceneObjects.Num() > 0);
}



void UGSSceneSubsystem::ClearSelection()
{
	if (ClearSelectionInternal())
		OnSelectionModified.Broadcast(this);
}
bool UGSSceneSubsystem::ClearSelectionInternal()
{
	if (SelectedSceneObjects.Num() > 0)
	{
		BeginSelectionChange();

		for (UGSSceneObject* SO : SelectedSceneObjects)
			OnDeselectObject(SO);

		SelectedSceneObjects.Reset();

		EndSelectionChange();
		return true;
	}
	return false;
}

void UGSSceneSubsystem::ClearElementOrMeshSelection()
{
	if (ActiveSelectionTarget != nullptr && ActiveSelectionTarget->HasCurrentElementSelection())
	{
		TUniquePtr<FToolCommandChange> ClearSeletionChange = ActiveSelectionTarget->ClearCurrentElementSelection();
		if (ClearSeletionChange.IsValid()) {
			URuntimeToolsFrameworkSubsystem::Get()->AppendChange(ActiveSelectionTarget, MoveTemp(ClearSeletionChange),
				LOCTEXT("ClearSelection", "Clear Selection"), false);
			return;
		}
	}
	
	ClearSelection();
}


void UGSSceneSubsystem::SetSelected(UGSSceneObject* SceneObject, bool bDeselect, bool bDeselectOthers)
{
	TArray<UGSSceneObject*, TInlineAllocator<1>> ObjectList = { SceneObject };
	SetSelected(ObjectList, bDeselect, bDeselectOthers);
}

void UGSSceneSubsystem::SetSelected(TArrayView<UGSSceneObject*> UpdateObjects, bool bDeselect, bool bDeselectOthers)
{
	if (ModifySelectionInternal(UpdateObjects, bDeselect, bDeselectOthers))
		OnSelectionModified.Broadcast(this);
}
bool UGSSceneSubsystem::ModifySelectionInternal(TArrayView<UGSSceneObject*> UpdateObjects, bool bDeselect, bool bDeselectOthers)
{
	if (bDeselect)
	{
		TArray<UGSSceneObject*> ToDeselect;
		for (UGSSceneObject* SO : UpdateObjects) {
			if ( SelectedSceneObjects.Contains(SO) ) 
				ToDeselect.Add(SO);
		}
		if (ToDeselect.Num() == 0)
			return false;

		BeginSelectionChange();

		// If we had one selected object we are deselecting, we clear it's element selection.
		// Otherwise we did not have an element selection
		TryClearActiveElementSelection();

		for ( UGSSceneObject* SO : ToDeselect ) {
			SelectedSceneObjects.Remove(SO);
			OnDeselectObject(SO);
		}
		TryEnableElementSelection();
		EndSelectionChange();
		return true;
	}
	else
	{
		// if nothing to add and we are not deselecting, ignore
		TArray<UGSSceneObject*> ToAdd;
		for (UGSSceneObject* SO : UpdateObjects) {
			if (SelectedSceneObjects.Contains(SO) == false)
				ToAdd.Add(SO);
		}
		if (ToAdd.Num() == 0 && bDeselectOthers == false)
			return false;

		// check if we have the same selection, if so ignore
		bool bIsSame = (UpdateObjects.Num() == SelectedSceneObjects.Num());
		if (bIsSame) {
			for (int i = 0; i < UpdateObjects.Num(); ++i)
				if (UpdateObjects[i] != SelectedSceneObjects[i])
					bIsSame = false;
		}
		if (bIsSame)
			return false;

		BeginSelectionChange();

		// should not be any possible case where this is the wrong thing to do...
		TryClearActiveElementSelection();

		if (bDeselectOthers)
		{
			TArray<UGSSceneObject*> ToKeep;
			for (UGSSceneObject* SO : SelectedSceneObjects) {
				if (UpdateObjects.Contains(SO) == false)
					OnDeselectObject(SO);
				else
					ToKeep.Add(SO);
			}
			Swap(SelectedSceneObjects, ToKeep);
		}

		for (UGSSceneObject* SO : ToAdd) {
			SelectedSceneObjects.Add(SO);
			OnSelectObject(SO);
		}

		TryEnableElementSelection();
		EndSelectionChange();
		return true;
	}
}


void UGSSceneSubsystem::ToggleSelected(UGSSceneObject* SceneObject)
{
	BeginSelectionChange();

	// if we have an active element selection, it is always going away
	TryClearActiveElementSelection();

	if (SelectedSceneObjects.Contains(SceneObject))
	{
		SelectedSceneObjects.Remove(SceneObject);
		OnDeselectObject(SceneObject);
	}
	else
	{
		SelectedSceneObjects.Add(SceneObject);
		OnSelectObject(SceneObject);
	}

	TryEnableElementSelection();
	EndSelectionChange();
	OnSelectionModified.Broadcast(this);
}


void UGSSceneSubsystem::SetSelection(const TArray<UGSSceneObject*>& NewSceneObjects)
{
	BeginSelectionChange();

	// we are possibly re-selecting the single existing selected object. In that case, don't clear it's element selection
	UGSSceneObject* NewSingleSelection = (NewSceneObjects.Num() == 1) ? NewSceneObjects[0] : nullptr;
	TryClearActiveElementSelection(NewSingleSelection);

	SetSelectionInternal(NewSceneObjects);
	EndSelectionChange();
}
void UGSSceneSubsystem::SetSelectionInternal(const TArray<UGSSceneObject*>& NewSceneObjects)
{
	if (SelectedSceneObjects.Num() > 0)
	{
		for (UGSSceneObject* SO : SelectedSceneObjects) {
			OnDeselectObject(SO);
		}
		SelectedSceneObjects.Reset();
	}

	for (UGSSceneObject* SO : NewSceneObjects)
	{
		if (SceneObjects.Contains(SO))
		{
			if (SelectedSceneObjects.Contains(SO) == false) {
				SelectedSceneObjects.Add(SO);
				OnSelectObject(SO);
			}
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[UGSSceneSubsystem::SetSelectionInternal] Tried to select non-existant SceneObject"));
		}
	}

	TryEnableElementSelection();

	OnSelectionModified.Broadcast(this);
}


void UGSSceneSubsystem::SelectAll()
{
	TArray<UGSSceneObject*> NewSelected;
	for (UGSSceneObject* Object : SceneObjects)
	{
		if (SelectedSceneObjects.Contains(Object) == false)
			NewSelected.Add(Object);
	}
	if (NewSelected.Num() == 0) return;
	SetSelection(SceneObjects);
}


void UGSSceneSubsystem::OnDeselectObject(UGSSceneObject* SO)
{
	if (SO->SupportsSelectionHighlight())
		SO->SetEnableSelectionHighlight(false);
	else
		SO->ClearHighlightMaterial();
	if (SO == ActiveSelectionTarget) {

		TUniquePtr<FToolCommandChange> ClearSeletionChange = SO->DisableElementSelection();
		if (ClearSeletionChange.IsValid() && TransactionsAPI) {
			URuntimeToolsFrameworkSubsystem::Get()->AppendChange(SO, MoveTemp(ClearSeletionChange),
				LOCTEXT("ClearSelection", "Clear Element Selection"), false);
		}

		ActiveSelectionTarget = nullptr;
	}
}

void UGSSceneSubsystem::OnSelectObject(UGSSceneObject* SO)
{
	if (SO->SupportsSelectionHighlight())
		SO->SetEnableSelectionHighlight(true);
	else
		SO->SetToHighlightMaterial(this->SelectedMaterial);
}

void UGSSceneSubsystem::TryEnableElementSelection()
{
	if (SelectedSceneObjects.Num() == 1 && SelectedSceneObjects[0]->SupportsElementSelection())
	{
		if (ActiveSelectionTarget == SelectedSceneObjects[0]) {
			UE_LOG(LogTemp, Warning, TEXT("[UGSSceneSubsystem::TryEnableElementSelection] hit case where object is being re-selected..."));
			return;		// this should not be happening. Assume EnableElementSelection() has been called...
		}
		ActiveSelectionTarget = SelectedSceneObjects[0];
		ActiveSelectionTarget->EnableElementSelection();
	} else {
		ensure(ActiveSelectionTarget == nullptr);
	}
}

void UGSSceneSubsystem::TryClearActiveElementSelection(UGSSceneObject* IgnoreIfThisSO)
{
	if (ActiveSelectionTarget != nullptr 
		&& ActiveSelectionTarget != IgnoreIfThisSO )
	{
		if (ActiveSelectionTarget->HasCurrentElementSelection())
		{
			TUniquePtr<FToolCommandChange> ClearSelectionChange = ActiveSelectionTarget->ClearCurrentElementSelection();
			if (ClearSelectionChange.IsValid() && TransactionsAPI) {
				URuntimeToolsFrameworkSubsystem::Get()->AppendChange(ActiveSelectionTarget, MoveTemp(ClearSelectionChange),
					LOCTEXT("ClearSelection", "Clear Selection"), false);
			}
		}

		ActiveSelectionTarget = nullptr;
	}
}


void UGSSceneSubsystem::ShowAllObjects() const
{
	for (UGSSceneObject* Obj : SceneObjects)
		Obj->SetVisible(true);
}

void UGSSceneSubsystem::SetSelectedObjectsVisibility(bool bShow) const
{
	for (UGSSceneObject* Obj : SelectedSceneObjects) {
		Obj->SetVisible(bShow);
	}
}


FBox UGSSceneSubsystem::GetActiveSelectionBounds() const
{
	const TArray<UGSSceneObject*>& IncludeObjects = (SelectedSceneObjects.Num() > 0) ? SelectedSceneObjects : SceneObjects;
	if (IncludeObjects.Num() == 0)
		return (FBox)FAxisAlignedBox3d(FVector::Zero(), 1000);

	FAxisAlignedBox3d Bounds = FAxisAlignedBox3d::Empty();
	for (auto Obj : IncludeObjects)
		Bounds.Contain( (FAxisAlignedBox3d)Obj->GetBounds() );
	
	return (FBox)Bounds;
}

UGSSceneObject* UGSSceneSubsystem::FindNearestHitObject(FRay Ray, FGSHitResult& HitResult, double MaxDistance)
{
	UGSSceneObject* FoundHit = nullptr;
	double MinHitDistance = TNumericLimits<float>::Max();

	for (UGSSceneObject* SO : SceneObjects)
	{
		FGSHitResult curHitResult;
		if (SO->IntersectRay(Ray, curHitResult, MaxDistance))
		{
			if (curHitResult.HitDistance < MinHitDistance)
			{
				MinHitDistance = curHitResult.HitDistance;
				HitResult = curHitResult;
				FoundHit = SO;
			}
		}
	}
	return FoundHit;
}



void UGSSceneSubsystem::UpdateSceneSettings(TArrayView<UGSSceneObject*> Objects)
{
	bool bFlatShading = UGSSceneSettings::GetFlatShading();
	bool bShowBoundaries = UGSSceneSettings::GetShowBoundaries();
	EDynamicMeshComponentColorOverrideMode ColorMode = (UGSSceneSettings::GetColorOverrideMode() == EGSMeshColorOverrideMode::FaceGroups) ?
		EDynamicMeshComponentColorOverrideMode::Polygroups : EDynamicMeshComponentColorOverrideMode::None;

	for (UGSSceneObject* SO : Objects)
	{
		if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(SO)) {
			MeshSO->GetMeshComponent()->SetEnableFlatShading(bFlatShading);
			MeshSO->GetMeshComponent()->SetColorOverrideMode(ColorMode);
			MeshSO->SetShowBoundaries(bShowBoundaries);
		}
	}
}


void UGSSceneSubsystem::OnMeshSceneSettingsChanged()
{
	bool bWireframe = UGSSceneSettings::GetEnableWireframe();
	StandardMeshMaterial->SetScalarParameterValue("EnableWireframe", (bWireframe) ? 1.0f : 0.0f);
	SelectedMaterial->SetScalarParameterValue("EnableWireframe", (bWireframe) ? 1.0f : 0.0f);
	MeshSelectionMaterial->SetScalarParameterValue("EnableWireframe", (bWireframe) ? 1.0f : 0.0f);

	bool bVertexColor = (UGSSceneSettings::GetColorOverrideMode() == EGSMeshColorOverrideMode::FaceGroups);
	StandardMeshMaterial->SetScalarParameterValue("EnableVertexColor", (bVertexColor) ? 1.0f : 0.0f);
	SelectedMaterial->SetScalarParameterValue("EnableVertexColor", (bVertexColor) ? 1.0f : 0.0f);
	MeshSelectionMaterial->SetScalarParameterValue("EnableVertexColor", (bVertexColor) ? 1.0f : 0.0f);

	for (const TPair<TObjectPtr<UGSMaterial>, TObjectPtr<UMaterialInstanceDynamic>>& Pair : GSMaterialToMID)
	{
		if (UMaterialInstanceDynamic* MID = Pair.Value)
		{
			MID->SetScalarParameterValue("EnableWireframe", (bWireframe) ? 1.0f : 0.0f);
			MID->SetScalarParameterValue("EnableVertexColor", (bVertexColor) ? 1.0f : 0.0f);
		}
	}

	for (UMaterialInstanceDynamic* MID : TrackedDerivedMIDs)
	{
		if (MID)
		{
			MID->SetScalarParameterValue("EnableWireframe", (bWireframe) ? 1.0f : 0.0f);
			MID->SetScalarParameterValue("EnableVertexColor", (bVertexColor) ? 1.0f : 0.0f);
		}
	}

	UpdateSceneSettings(SceneObjects);
}


namespace
{
	UTexture2D* BuildBaseColorTexture(const FImage& SourceImage)
	{
		const int32 Width = (int32)SourceImage.GetWidth();
		const int32 Height = (int32)SourceImage.GetHeight();
		if (Width <= 0 || Height <= 0)
			return nullptr;

		const FImage* UploadImage = &SourceImage;
		FImage Converted;
		if (SourceImage.Format != ERawImageFormat::BGRA8 || SourceImage.GammaSpace != EGammaSpace::sRGB)
		{
			SourceImage.CopyTo(Converted, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			UploadImage = &Converted;
		}

		UTexture2D* NewTexture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
		if (!NewTexture)
			return nullptr;

		NewTexture->SRGB = 1;
		NewTexture->Filter = TF_Bilinear;
		NewTexture->AddressX = TA_Wrap;
		NewTexture->AddressY = TA_Wrap;
		NewTexture->NeverStream = true;

		const int64 NumPixels = (int64)Width * (int64)Height;
		FTexture2DMipMap& Mip = NewTexture->GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, UploadImage->RawData.GetData(), NumPixels * sizeof(FColor));
		Mip.BulkData.Unlock();
		NewTexture->UpdateResource();

		return NewTexture;
	}
}


UMaterialInterface* UGSSceneSubsystem::CreateMaterialInstance(UGSMaterial* Source)
{
	if (!Source)
		return nullptr;

	if (TObjectPtr<UMaterialInstanceDynamic>* Existing = GSMaterialToMID.Find(Source))
	{
		if (*Existing)
			return *Existing;
	}

	UMaterialInterface* SourceMaterial = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/RuntimeToolsFrameworkMaterials/TexturedObjectMaterial.TexturedObjectMaterial"));
	if (!SourceMaterial)
		return nullptr;

	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(SourceMaterial, this);
	if (!MID)
		return nullptr;

	if (Source->BaseColor.GetWidth() > 0 && Source->BaseColor.GetHeight() > 0)
	{
		if (UTexture2D* Tex = BuildBaseColorTexture(Source->BaseColor))
		{
			MID->SetTextureParameterValue(TEXT("BaseColor"), Tex);
		}
	}

	MID->SetScalarParameterValue(TEXT("MetallicVal"), Source->Metallic);
	MID->SetScalarParameterValue(TEXT("RoughnessVal"), Source->Roughness);
	MID->SetScalarParameterValue(TEXT("SpecularVal"), Source->Specular);

	const bool bWireframe = UGSSceneSettings::GetEnableWireframe();
	const bool bVertexColor = (UGSSceneSettings::GetColorOverrideMode() == EGSMeshColorOverrideMode::FaceGroups);
	MID->SetScalarParameterValue(TEXT("EnableWireframe"), bWireframe ? 1.0f : 0.0f);
	MID->SetScalarParameterValue(TEXT("EnableVertexColor"), bVertexColor ? 1.0f : 0.0f);

	GSMaterialToMID.Add(Source, MID);
	return MID;
}


UMaterialInstanceDynamic* UGSSceneSubsystem::CreateDerivedMaterial(UGSMaterial* Source)
{
	if (!Source)
		return nullptr;

	UMaterialInterface* SourceMaterial = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/RuntimeToolsFrameworkMaterials/TexturedObjectMaterial.TexturedObjectMaterial"));
	if (!SourceMaterial)
		return nullptr;

	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(SourceMaterial, this);
	if (!MID)
		return nullptr;

	if (Source->BaseColor.GetWidth() > 0 && Source->BaseColor.GetHeight() > 0)
	{
		if (UTexture2D* Tex = BuildBaseColorTexture(Source->BaseColor))
		{
			MID->SetTextureParameterValue(TEXT("BaseColor"), Tex);
		}
	}

	MID->SetScalarParameterValue(TEXT("MetallicVal"), Source->Metallic);
	MID->SetScalarParameterValue(TEXT("RoughnessVal"), Source->Roughness);
	MID->SetScalarParameterValue(TEXT("SpecularVal"), Source->Specular);

	const bool bWireframe = UGSSceneSettings::GetEnableWireframe();
	const bool bVertexColor = (UGSSceneSettings::GetColorOverrideMode() == EGSMeshColorOverrideMode::FaceGroups);
	MID->SetScalarParameterValue(TEXT("EnableWireframe"), bWireframe ? 1.0f : 0.0f);
	MID->SetScalarParameterValue(TEXT("EnableVertexColor"), bVertexColor ? 1.0f : 0.0f);

	TrackedDerivedMIDs.Add(MID);
	return MID;
}


void UGSSceneSubsystem::DestroyDerivedMaterial(UMaterialInstanceDynamic* MID)
{
	if (!MID)
		return;
	TrackedDerivedMIDs.RemoveSingleSwap(MID);
}


void UGSSceneSubsystem::RefreshMaterialInstance(UGSMaterial* Source)
{
	if (!Source)
		return;
	TObjectPtr<UMaterialInstanceDynamic>* Existing = GSMaterialToMID.Find(Source);
	if (!Existing || !*Existing)
		return;
	UMaterialInstanceDynamic* MID = *Existing;

	if (Source->BaseColor.GetWidth() > 0 && Source->BaseColor.GetHeight() > 0) {
		if (UTexture2D* Tex = BuildBaseColorTexture(Source->BaseColor)) {
			MID->SetTextureParameterValue(TEXT("BaseColor"), Tex);
		}
	}

	MID->SetScalarParameterValue(TEXT("MetallicVal"), Source->Metallic);
	MID->SetScalarParameterValue(TEXT("RoughnessVal"), Source->Roughness);
	MID->SetScalarParameterValue(TEXT("SpecularVal"), Source->Specular);
}




void UGSSceneSubsystem::BeginSelectionChange(bool bEmitTransactions)
{
	if (TransactionsAPI == nullptr || bEmitTransactions == false)
		return;

	check(!ActiveSelectionChange);

	TransactionsAPI->BeginUndoTransaction(LOCTEXT("SelectionChange", "Selection Change"));

	// is there 
	ActiveSelectionChange = MakeUnique<FMeshSceneSelectionChange>();
	ActiveSelectionChange->OldSelection = SelectedSceneObjects;
}

void UGSSceneSubsystem::EndSelectionChange(bool bEmitTransactions)
{
	if (TransactionsAPI == nullptr || bEmitTransactions == false)
		return;

	check(ActiveSelectionChange);
	if (SelectedSceneObjects != ActiveSelectionChange->OldSelection)
	{
		ActiveSelectionChange->NewSelection = SelectedSceneObjects;
		URuntimeToolsFrameworkSubsystem::Get()->AppendChange(this, MoveTemp(ActiveSelectionChange), LOCTEXT("SelectionChange", "Selection Change"), false);
	}

	ActiveSelectionChange = nullptr;

	TransactionsAPI->EndUndoTransaction();
}

void FMeshSceneSelectionChange::Apply(UObject* Object)
{
	if (UGSSceneSubsystem* Subsystem = Cast<UGSSceneSubsystem>(Object))
	{
		Subsystem->SetSelectionInternal(NewSelection);
	}
}
void FMeshSceneSelectionChange::Revert(UObject* Object)
{
	if (UGSSceneSubsystem* Subsystem = Cast<UGSSceneSubsystem>(Object))
	{
		Subsystem->SetSelectionInternal(OldSelection);
	}
}




void UGSSceneSubsystem::AddSceneObjectInternal(UGSSceneObject* Object, bool bIsUndoRedo)
{
	SceneObjects.Add(Object);
	bIsCurrentSceneSaved = false;

	if (bIsUndoRedo)
		Object->GetActor()->RegisterAllComponents();
}

void UGSSceneSubsystem::RemoveSceneObjectInternal(UGSSceneObject* Object, bool bIsUndoRedo)
{
	check(SceneObjects.Contains(Object));
	SceneObjects.Remove(Object);
	bIsCurrentSceneSaved = false;

	if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(Object))
	{
		if (UGSMaterialSet* MatSet = MeshSO->GetMaterialSet())
		{
			for (const TObjectPtr<UGSMaterial>& GSMat : MatSet->Materials)
			{
				if (GSMat)
					GSMaterialToMID.Remove(GSMat);
			}
		}
	}

	Object->GetActor()->UnregisterAllComponents(true);
}



void FAddRemoveSceneObjectChange::Apply(UObject* Object)
{
	if (bAdded)
	{
		UGSSceneSubsystem::Get()->AddSceneObjectInternal(SceneObject, true);
	}
	else
	{
		UGSSceneSubsystem::Get()->RemoveSceneObjectInternal(SceneObject, true);
	}
}

void FAddRemoveSceneObjectChange::Revert(UObject* Object)
{
	if (bAdded)
	{
		UGSSceneSubsystem::Get()->RemoveSceneObjectInternal(SceneObject, true);
	}
	else
	{
		UGSSceneSubsystem::Get()->AddSceneObjectInternal(SceneObject, true);
	}
}



void UGSSceneSubsystem::RegisterEndOfFrameSceneAction(TFunction<void(void)>&& Func)
{
	FScopeLock Lock(&EndOfFrameActionsLock);

	if (NumPendingEndOfFrameActions > 60) {
		ensure(false);		// figure out if something has run away from us
		return;
	}
	PendingEndOfFrameActions[NumPendingEndOfFrameActions] = MoveTemp(Func);
	NumPendingEndOfFrameActions++;
}


void UGSSceneSubsystem::RunEndOfFrameSceneActions()
{
	EndOfFrameActionsLock.Lock();

	for (int i = 0; i < NumPendingEndOfFrameActions; ++i) {
		TFunction<void(void)>& func = PendingEndOfFrameActions[i];
		func();
		PendingEndOfFrameActions[i] = &local::frame_action_noop;
	}
	NumPendingEndOfFrameActions = 0;

	EndOfFrameActionsLock.Unlock();
}




void UGSSceneSubsystem::NewScene(bool bSilent)
{
	bool bHaveActiveSceneFile, bIsModified;
	FString CurrentFilename, CurrentFilePath;
	GetSceneInfo(bHaveActiveSceneFile, CurrentFilename, CurrentFilePath, bIsModified);
	if (bIsModified && !bSilent && SceneObjects.Num() > 0) {
		auto Result = FMessageDialog::Open(EAppMsgType::OkCancel,
			LOCTEXT("DiscardChangesOnNewSceneQuestion",
				"The Current Scene has unsaved changes. If you create a New Scene now, those those changes will be lost forever. Continue?"));
		if (Result == EAppReturnType::Cancel)
			return;
	}


	if (CurrentSceneStorage.IsValid()) {
		CurrentSceneStorage->CloseActiveStorageFile();
		CurrentSceneStorage.Reset();
	}

	DeleteAllSceneObjects(false);
	URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->ResetHistory();
	bIsCurrentSceneSaved = false;
	UGSSceneObject::ResetSceneObjectIDGenerator();
	LastSavedChangeIndex = URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->GetSceneModificationCount();
}


void UGSSceneSubsystem::SaveCurrentScene()
{
	if (CurrentSceneStorage.IsValid() == false) {
		SaveCurrentSceneAs();
		return;
	}

	bool bCommitOK = CurrentSceneStorage->CommitSceneState();
	if (bCommitOK == false)
	{
		FMessageDialog::Open(EAppMsgType::Ok,
			FText::Format(LOCTEXT("FileSaveError", "Error writing scene to file {0}"), FText::FromString(CurrentSceneStorage->GetFilePath())));
	}
	else {
		bIsCurrentSceneSaved = true;
		LastSavedChangeIndex = URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->GetSceneModificationCount();
	}
}

void UGSSceneSubsystem::SaveCurrentSceneAs(FString UseFileName)
{
	static const FString FileFilter(TEXT("Cotangent Scene File (*.cot)|*.cot"));

	FString SaveFilePath = UseFileName;
	if (SaveFilePath.IsEmpty())
	{
		bool bSelected = UGSPlatformSubsystem::GetPlatformAPI().ShowModalSaveFileDialog(
			TEXT("Save Cotangent Scene As..."), UGSSceneSettings::GetLastOpenSceneFolder(), TEXT("scene.cot"), FileFilter, SaveFilePath);
		if (!bSelected)
			return;
	}

	// test if we can save to SaveFilePath...

	if (CurrentSceneStorage.IsValid()) {
		CurrentSceneStorage->CloseActiveStorageFile();
		CurrentSceneStorage.Reset();
		bIsCurrentSceneSaved = false;
	}

	CurrentSceneStorage = MakeShared<GS::SceneRepo>();
	bool bOpenOK = CurrentSceneStorage->SetActiveStorageFile(SaveFilePath);
	bool bCommitOK = bOpenOK && CurrentSceneStorage->CommitSceneState();
	if (bCommitOK == false)
	{
		if (bOpenOK) {
			FMessageDialog::Open(EAppMsgType::Ok,
				FText::Format(LOCTEXT("FileSaveError", "Error writing scene to file {0}"), FText::FromString(SaveFilePath)));
			CurrentSceneStorage->CloseActiveStorageFile();
			CurrentSceneStorage.Reset();
		} else {
			FMessageDialog::Open(EAppMsgType::Ok,
				FText::Format(LOCTEXT("FileCreateError", "Error creating scene file {0}"), FText::FromString(SaveFilePath)));
		}

		bIsCurrentSceneSaved = false;
	}
	else {
		bIsCurrentSceneSaved = true;
		LastSavedChangeIndex = URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->GetSceneModificationCount();
		UGSSceneSettings::AddFileToRecentList(SaveFilePath);
	}
}


void UGSSceneSubsystem::SaveAsNewVersion()
{
	bool bHaveActiveSceneFile, bIsModified;
	FString CurrentFilename, CurrentFilePath;
	GetSceneInfo(bHaveActiveSceneFile, CurrentFilename, CurrentFilePath, bIsModified);

	if ( ! bHaveActiveSceneFile ) {
		SaveCurrentSceneAs();
		return;
	}

	FString BaseFilename = FPaths::GetBaseFilename(CurrentFilename);

	if (bIsModified)
	{
		auto Result = FMessageDialog::Open(EAppMsgType::YesNoCancel,
			FText::Format(LOCTEXT("VersionQuestion", 
				"Current Scene has unsaved changes. Should the changes be saved in the current version {0} ('Yes'), or only in the new version ('No')?"), 
				FText::FromString(BaseFilename)));
		if (Result == EAppReturnType::Cancel)
			return;
		if (Result == EAppReturnType::Yes) {
			SaveCurrentScene();
		}
	}

	FString NewVersionFilename = BaseFilename;
	int NumDigits = 3;  
	#define DigitsFormat TEXT("%03d")
	if (BaseFilename.Len() < (NumDigits+1) || !BaseFilename.Right(NumDigits).IsNumeric() ) {
		NewVersionFilename = BaseFilename + TEXT("_001");
	}
	else {
		int32 CurVersionNumber = FCString::Atoi(*BaseFilename.Right(NumDigits));
		CurVersionNumber++;
		NewVersionFilename = BaseFilename.LeftChop(NumDigits) + FString::Printf(DigitsFormat, CurVersionNumber);
	}

	FString SaveFilePath = FPaths::Combine(FPaths::GetPath(CurrentFilePath), NewVersionFilename + TEXT(".cot"));
	if (FPaths::FileExists(SaveFilePath))
	{
		auto Result = FMessageDialog::Open(EAppMsgType::OkCancel,
			FText::Format(LOCTEXT("ReplaceVersionQuestion",
				"Next Version file {0} already exists. Replace it?"),
				FText::FromString(FPaths::GetBaseFilename(SaveFilePath))));
		if (Result == EAppReturnType::Cancel)
			return;
	}

	SaveCurrentSceneAs(SaveFilePath);
}


void UGSSceneSubsystem::SwitchToVersion(bool bPrevious, bool bSilentOnMissingFile)
{
	bool bHaveActiveSceneFile, bIsModified;
	FString CurrentFilename, CurrentFilePath;
	GetSceneInfo(bHaveActiveSceneFile, CurrentFilename, CurrentFilePath, bIsModified);
	if (bIsModified && SceneObjects.Num() > 0) {
		auto Result = FMessageDialog::Open(EAppMsgType::OkCancel,
			LOCTEXT("DiscardChangesOnVersionQuestion",
				"The Current Scene has unsaved changes. If you open a different Version now, those those changes will be lost forever. Continue?"));
		if (Result == EAppReturnType::Cancel)
			return;
	}

	FString BaseFilename = FPaths::GetBaseFilename(CurrentFilename);
	int NumDigits = 3;

	bool bIsBaseVersion = (BaseFilename.Len() < (NumDigits + 1) || !BaseFilename.Right(NumDigits).IsNumeric());
	if (bIsBaseVersion && bPrevious) {
		if (bSilentOnMissingFile == false) {
			FMessageDialog::Open(EAppMsgType::Ok,
				LOCTEXT("NoPreviousVersionError", "Current Scene is the base version and has no previous version."));
		}
		return;
	}

	FString OpenVersionFilename = BaseFilename;
	if (bIsBaseVersion) {
		OpenVersionFilename = BaseFilename + TEXT("_001");		// can't be previous
	} else {
		int32 CurVersionNumber = FCString::Atoi(*BaseFilename.Right(NumDigits));
		if (bPrevious) {
			CurVersionNumber--;
			OpenVersionFilename = (CurVersionNumber == 0) 
				? BaseFilename.LeftChop(NumDigits+1) :
				  BaseFilename.LeftChop(NumDigits) + FString::Printf(DigitsFormat, CurVersionNumber);
		} else {
			CurVersionNumber++;
			OpenVersionFilename = BaseFilename.LeftChop(NumDigits) + FString::Printf(DigitsFormat, CurVersionNumber);
		}
	}
	FString NewVersionFilePath = FPaths::Combine(FPaths::GetPath(CurrentFilePath), OpenVersionFilename + TEXT(".cot"));

	if (FPaths::FileExists(NewVersionFilePath) == false) {
		if (bSilentOnMissingFile == false) {
			FMessageDialog::Open(EAppMsgType::Ok,
				FText::Format(LOCTEXT("VersionFileDoesNotExistError", "Version {0} does not exist"), FText::FromString(OpenVersionFilename)));
		}
		return;
	}

	LoadScene(NewVersionFilePath);
}


void UGSSceneSubsystem::LoadScene(FString LoadFilePath)
{
	if (LoadFilePath.IsEmpty())
	{
		static const FString FileFilter(TEXT("Cotangent Scene File (*.cot)|*.cot"));
		TArray<FString> SelectedFiles; int SelectedFilterIndex;
		bool bSelected = UGSPlatformSubsystem::GetPlatformAPI().ShowModalOpenFilesDialog(
			TEXT("Open Cotangent Scene"), UGSSceneSettings::GetLastOpenSceneFolder(), TEXT("scene.cot"), FileFilter, SelectedFiles, SelectedFilterIndex, false);
		if (!bSelected || SelectedFiles.Num() == 0)
			return;
		LoadFilePath = SelectedFiles[0];
	}
	if (FPaths::FileExists(LoadFilePath) == false) {
		FMessageDialog::Open(EAppMsgType::Ok,
			FText::Format(LOCTEXT("FileDoesNotExistError", "Scene file {0} does not exist"), FText::FromString(LoadFilePath)));
		return;
	}

	// if we are trying to reload the currently-active file, we have to close it and clear scene first.
	// Otherwise we can wait until file is opened, because if that fails we can keep current scene
	if (CurrentSceneStorage.IsValid() && CurrentSceneStorage->GetFilePath() == LoadFilePath)
	{
		NewScene();
	}

	TSharedPtr<GS::SceneRepo> NewSceneStorage = MakeShared<GS::SceneRepo>();
	if (NewSceneStorage->SetActiveStorageFile(LoadFilePath) == false)
	{
		FMessageDialog::Open(EAppMsgType::Ok, 
			FText::Format(LOCTEXT("FileOpenError", "Error opening scene file {0}"), FText::FromString(LoadFilePath)) );
		return;
	}

	NewScene();

	CurrentSceneStorage = NewSceneStorage;

	// should this build the SOs directly? tricky...
	bool bRestoreOK = CurrentSceneStorage->RestoreSceneState();
	if (bRestoreOK == false) {
		FMessageDialog::Open(EAppMsgType::Ok,
			FText::Format(LOCTEXT("FileLoadError", "Error reading scene from file {0}"), FText::FromString(LoadFilePath)));
		CurrentSceneStorage->CloseActiveStorageFile();
		CurrentSceneStorage.Reset();
	}

	// reset history again for now in case RestoreSceneState() pushed anything
	URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->ResetHistory();

	bIsCurrentSceneSaved = true;
	LastSavedChangeIndex = URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->GetSceneModificationCount();
	if ( bRestoreOK )
		UGSSceneSettings::AddFileToRecentList(LoadFilePath);
}

bool UGSSceneSubsystem::HaveActiveSceneFile() const
{
	return CurrentSceneStorage.IsValid();
}


void UGSSceneSubsystem::GetSceneInfo(bool& bHaveActiveSceneFile, FString& CurrentFilename, FString& CurrentFilePath, bool& bIsModified) const
{
	//bIsModified = !bIsCurrentSceneSaved;
	//bIsModified = URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->IsHistoryAtInitialState() == false;
	int SceneModificationCounter = URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->GetSceneModificationCount();
	bIsModified = SceneModificationCounter != LastSavedChangeIndex;

	if (CurrentSceneStorage.IsValid()) {
		bHaveActiveSceneFile = true;
		// stored path may be relative (eg deep ../../ chains in installed builds) - report a clean absolute path
		CurrentFilePath = FPaths::ConvertRelativePathToFull(CurrentSceneStorage->GetFilePath());
		CurrentFilename = FPaths::GetBaseFilename(CurrentFilePath);
	}
	else {
		bHaveActiveSceneFile = false;
		CurrentFilename = TEXT("(Unsaved)");
		CurrentFilePath = TEXT("(Unsaved)");
	}
}


void UGSSceneSubsystem::ImportMeshFile(FString File, bool bInteractive)
{
	if (FPaths::FileExists(File) == false) {
		FMessageDialog::Open(EAppMsgType::Ok,
			FText::Format(LOCTEXT("MeshDoesNotExistError", "Mesh file {0} does not exist"), FText::FromString(File)));
		return;
	}

	UGSAppImportMeshToolBuilder::ImportStartupFileHack = File;
	// Non-interactive: the tool auto-Accepts itself once the background load finishes (see OnTick).
	UGSAppImportMeshToolBuilder::bAutoAcceptAfterLoadHack = (bInteractive == false);
	URuntimeToolsFrameworkSubsystem::Get()->BeginToolByName(TEXT("Import Mesh"));

}


#undef LOCTEXT_NAMESPACE