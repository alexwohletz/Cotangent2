#pragma once

#include "MeshScene/GSSceneObject.h"

class AGSModelGridActor;
class UGSModelGridComponent;
class UGSModelGrid;
namespace GS { class ModelGrid; }

#include "ModelGridSO.generated.h"

UCLASS()
class RUNTIMETOOLSSYSTEM_API UModelGridSO : public UGSSceneObject
{
	GENERATED_BODY()

public:
	UModelGridSO();

	virtual void Initialize(UWorld* TargetWorld);
	virtual void Initialize(UWorld* TargetWorld, GS::ModelGrid&& InitialGrid);


	// set the 3D transform of this SceneObject
	//void SetTransform(FTransform Transform);

	virtual AActor* GetActor() override;

	// get the Actor that represents this SceneObject
	AGSModelGridActor* GetTypedActor() { return GridActor; }

	// get the mesh component that represents this SceneObject
	virtual UMeshComponent* GetMeshComponent() override;


	//
	// Material functions
	//

	//UFUNCTION(BlueprintCallable, Category = "RuntimeMeshSceneObject")
	virtual void SetAllMaterials(UMaterialInterface* SetToMaterial) override;

	//UFUNCTION(BlueprintCallable, Category = "RuntimeMeshSceneObject")
	virtual void SetToHighlightMaterial(UMaterialInterface* Material) override;

	//UFUNCTION(BlueprintCallable, Category = "RuntimeMeshSceneObject")
	virtual void ClearHighlightMaterial() override;


	//
	// Spatial Query functions
	//

	virtual FBox GetBounds() const override;
	virtual bool IntersectRay(const FRay& WorldRay, FGSHitResult& HitResult, double MaxDistance = 0) override;


	//
	// Editing functions
	//

	// todo this should optionally support emitting a change/transaction!
	virtual void ReplaceGrid(GS::ModelGrid&& NewGrid);

protected:
	// UDynamicMeshSO's representation in UE Level is a AGSModelGridActor
	UPROPERTY()
	AGSModelGridActor* GridActor = nullptr;


	virtual void OnGridExternalUpdate(UGSModelGridComponent* Component, UGSModelGrid* Grid);

};