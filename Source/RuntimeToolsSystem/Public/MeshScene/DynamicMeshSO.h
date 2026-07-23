#pragma once

//#include "CoreMinimal.h"
#include "MeshScene/GSSceneObject.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "DynamicMeshActor.h"
#include "Selections/GeometrySelection.h"
#include "Changes/MeshChange.h"

#include "DynamicMeshSO.generated.h"

struct FMeshDescription;
class FDynamicMeshSOSelectionChange;
class UMeshWireframeComponent;
class UGSMaterialSet;

/**
 * UDynamicMeshSO is a "Scene Object" in the "Scene". Do not create these yourself.
 * Use the functions in UGSSceneSubsystem to create and manage SceneObjects.
 * 
 * Conceptually, UDynamicMeshSO is a triangle mesh object that can be selected,
 * transformed, and edited using mesh editing tools. 
 * 
 * Under the hood, UDynamicMeshSO will spawn a ADynamicSDMCActor to actually implement
 * most of that functionality. But, the premise is that the higher level Scene is not aware
 * of those details.
 */
UCLASS()
class RUNTIMETOOLSSYSTEM_API UDynamicMeshSO : public UGSSceneObject, public IMeshCommandChangeTarget
{
	using FDynamicMesh3 = UE::Geometry::FDynamicMesh3;
	using FDynamicMeshAABBTree3 = UE::Geometry::FDynamicMeshAABBTree3;
	using FGeoSelectionID = UE::Geometry::FGeoSelectionID;

	GENERATED_BODY()

public:
	UDynamicMeshSO();

	virtual UGSSceneObject* TryDuplicate() const override;

	void Initialize(UWorld* TargetWorld, const FMeshDescription* InitialMeshDescription);
	void Initialize(UWorld* TargetWorld, const FDynamicMesh3* InitialMesh);
	void Initialize(UWorld* TargetWorld, FDynamicMesh3&& InitialMesh);

	// set the 3D transform of this SceneObject
	//void SetTransform(FTransform Transform);

	virtual AActor* GetActor() override;

	// get the Actor that represents this SceneObject
	ADynamicMeshActor* GetTypedActor();

	// get the mesh component that represents this SceneObject
	virtual UDynamicMeshComponent* GetMeshComponent() override;

	inline FDynamicMesh3 GetMeshCopy() const { return FDynamicMesh3(*SourceMesh); }
	virtual void ProcessMesh(TFunctionRef<void(const FDynamicMesh3&)> ProcessFunc) const;
	virtual void ProcessMesh(TFunctionRef<void(const FDynamicMesh3&, const FDynamicMeshAABBTree3& AABBTree)> ProcessFunc) const;

	virtual void EditMesh(TFunctionRef<void(FDynamicMesh3&)> EditFunc);

	//
	// Material & Rendering Config functions
	//

	//UFUNCTION(BlueprintCallable, Category = "RuntimeMeshSceneObject")
	//void CopyMaterialsFromComponent();

	//UFUNCTION(BlueprintCallable, Category = "RuntimeMeshSceneObject")
	virtual void SetAllMaterials(UMaterialInterface* SetToMaterial) override;

	//UFUNCTION(BlueprintCallable, Category = "RuntimeMeshSceneObject")
	virtual void SetToHighlightMaterial(UMaterialInterface* Material) override;

	//UFUNCTION(BlueprintCallable, Category = "RuntimeMeshSceneObject")
	virtual void ClearHighlightMaterial() override;

	virtual void PushOverrideMaterial(UMaterialInterface* NewOverrideMaterial);
	virtual void PopOverrideMaterial();

	virtual bool SupportsSelectionHighlight() const override { return true; }
	virtual void SetEnableSelectionHighlight(bool bEnabled) override;

	// MaterialSet is optional. Returns nullptr if none has been assigned.
	virtual void SetMaterialSet(UGSMaterialSet* NewMaterialSet);
	virtual UGSMaterialSet* GetMaterialSet() const;
	// Drop the current MaterialSet and reset Materials to a single default surface material.
	virtual void ClearMaterialSet();


	virtual void SetShowBoundaries(bool bEnabled);

	//
	// Spatial Query functions
	//

	virtual FBox GetBounds() const override;
	virtual bool IntersectRay(const FRay& WorldRay, FGSHitResult& HitResult, double MaxDistance = 0) override;


	//
	// Mesh Selection support
	//
	virtual bool SupportsElementSelection() const { return true; }
	virtual void EnableElementSelection();
	virtual TUniquePtr<FToolCommandChange> DisableElementSelection();
	virtual bool HasCurrentElementSelection() const { return !MeshSelection.IsEmpty(); }
	virtual TUniquePtr<FToolCommandChange> ClearCurrentElementSelection();

	void BeginElementSelectionChange();
	bool IsSelected(int TriangleID) const;
	void UpdateElementSelection(TArrayView<int> Triangles, bool bRemove);
	void UpdateElementSelection(const TSet<int>& Triangles, bool bRemove);
	TUniquePtr<FDynamicMeshSOSelectionChange> EndElementSelectionChange();

	void GetSelectedTriangles(TArray<int>& TriangleIDs) const;
	void ProcessSelection(TFunctionRef<void(const UE::Geometry::FGeometrySelection&)> ProcessFunc) const {
		ProcessFunc(MeshSelection);
	}


	// IMeshCommandChangeTarget impl
	virtual void ApplyChange(const FMeshChange* Change, bool bRevert);

protected:
	UE::Geometry::FGeometrySelection MeshSelection;

	TArray<FGeoSelectionID> InitialSelection;
	void InternalUpdateElementSelection(const TArray<FGeoSelectionID>& NewSelection);
	friend class FDynamicMeshSOSelectionChange;

protected:
	// UDynamicMeshSO's representation in UE Level is a ADynamicSDMCActor
	UPROPERTY()
	ADynamicMeshActor* MeshActor = nullptr;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> CurOverrideMaterial = nullptr;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> OverrideMaterialStack;

	UPROPERTY()
	TObjectPtr<UGSMaterialSet> MaterialSet = nullptr;

protected:

	TUniquePtr<FDynamicMesh3> SourceMesh;
	TUniquePtr<FDynamicMeshAABBTree3> MeshAABBTree;

	void InitializeActor(UWorld* TargetWorld);

	void UpdateSourceMesh(const FMeshDescription* MeshDescription);
	void ReplaceSourceMesh(const FDynamicMesh3* CopyMesh);
	void ReplaceSourceMesh(FDynamicMesh3&& MoveMesh);

	void OnExternalDynamicMeshComponentUpdate();

	TArray<UMaterialInterface*> Materials;
	void UpdateComponentMaterials(bool bForceRefresh, bool bResizeComponentMaterials = false);

	bool bSelectionSupportEnabled = false;
	bool IsTriSelectedFunc(const FDynamicMesh3* Mesh, int TriID) const;

	UPROPERTY()
	TObjectPtr<UMeshWireframeComponent> WireframeComponent = nullptr;

	void InitializeWireframeComponent();
	void UpdateWireframeComponent();

public:
	// functionality for linking this mesh to an external app (eg Meshmixer)

	UPROPERTY()
	int ExternalObjectID = -1;
};




class RUNTIMETOOLSSYSTEM_API FDynamicMeshSOSelectionChange : public FToolCommandChange
{
public:
	TArray<UE::Geometry::FGeoSelectionID> OldSelection;
	TArray<UE::Geometry::FGeoSelectionID> NewSelection;

	virtual void Apply(UObject* Object) override;
	virtual void Revert(UObject* Object) override;
	virtual FString ToString() const override { return TEXT("FDynamicMeshSOSelectionChange"); }
};
