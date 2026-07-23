#pragma once

#include "UObject/Object.h"
#include "InteractiveToolChange.h"
#include "GSSceneObject.generated.h"

class AActor;

USTRUCT(BlueprintType)
struct RUNTIMETOOLSSYSTEM_API FGSHitResult
{
	GENERATED_BODY()

	UPROPERTY()
	FRay WorldRay;

	UPROPERTY()
	bool bIsHit = false;

	UPROPERTY()
	int HitElementID = -1;

	UPROPERTY()
	double HitDistance = 0;

	UPROPERTY()
	FVector HitPoint;

	UPROPERTY()
	FVector HitNormal;

	UPROPERTY()
	bool bIsLocalSpace = false;

	UPROPERTY()
	FVector HitBaryCoords;
};



struct RUNTIMETOOLSSYSTEM_API FGSObjectName
{
	FString BaseName;
	int UniqueID = -1;

	FGSObjectName() { BaseName = TEXT("Object"); UniqueID = -1; }
	FGSObjectName(const FString& baseName) { BaseName = baseName; UniqueID = -1; }
	FGSObjectName(const FString& baseName, int uniqueID) { BaseName = baseName; UniqueID = uniqueID; }

	FGSObjectName MakeNew() const { return FGSObjectName(BaseName); }

	const FString& GetBaseName() const { return BaseName; }
	void SetBaseName(FString NewBaseName) { BaseName = NewBaseName; }

	int GetUniqueID() const { return UniqueID; }
	bool HasUniqueID() const { return UniqueID >= 0; }

	FString ToString() const {
		if (UniqueID <= 0)
			return BaseName;
		return FString::Printf(TEXT("%s%d"), *BaseName, UniqueID);
	}

	std::string ToStdString() const {
		return std::string(TCHAR_TO_UTF8(*ToString()));
	}

	FString ToSerializationString() const {
		if (UniqueID == -1)
			return BaseName;
		return FString::Printf(TEXT("%s\t%d"), *BaseName, UniqueID);
	}

	static FGSObjectName Parse(FString EncodedName) {
		int splitIndex = -1;
		if (EncodedName.FindChar('\t', splitIndex)) {
			FString baseName = EncodedName.Left(splitIndex);
			int uniqueID = FCString::Atoi(*EncodedName.Mid(splitIndex + 1));
			return (uniqueID > 0) ? FGSObjectName(baseName, uniqueID) : FGSObjectName(baseName);
		} else
			return FGSObjectName(EncodedName);
	}
};




UCLASS(Abstract)
class RUNTIMETOOLSSYSTEM_API UGSSceneObject : public UObject
{
	GENERATED_BODY()
protected:
	int ObjectID = 0;
	FGSObjectName ObjectName;

public:
	UGSSceneObject();

	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual int GetObjectID() const { return this->ObjectID; }

	virtual void EditObjectID(TFunctionRef<void(int&)> EditFunc) {
		EditFunc(ObjectID);
	}

	virtual const FGSObjectName& GetObjectName() const { return ObjectName; }
	std::string GetNameStdString() const { return ObjectName.ToStdString(); }

	virtual void EditName(TFunctionRef<void(FGSObjectName&)> EditFunc) { 
		EditFunc(ObjectName); 
	}

	virtual UGSSceneObject* TryDuplicate() const { return nullptr; }

	// set the 3D transform of this SceneObject
	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual void SetTransform(FTransform Transform);

	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual FTransform GetTransform() const;


	// get the Actor that represents this SceneObject
	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual AActor* GetActor() { return nullptr; }

	// get the mesh component that represents this SceneObject
	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual UMeshComponent* GetMeshComponent() { return nullptr; }


	//
	// Visibility control
	//

	UFUNCTION(BlueprintCallable, Category="GSSceneObject")
	virtual void SetVisible(bool bVisible);

	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual bool IsVisible() const;

	//
	// Material functions
	//

	//UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	//virtual void CopyMaterialsFromComponent() {}

	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual void SetAllMaterials(UMaterialInterface* SetToMaterial) {};

	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual void SetToHighlightMaterial(UMaterialInterface* Material) {};

	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual void ClearHighlightMaterial() {};

	//
	// Selection Highlight
	//
	virtual bool SupportsSelectionHighlight() const { return false; };
	virtual void SetEnableSelectionHighlight(bool bEnabled) {};

	//
	// Spatial Query functions
	//

	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual FBox GetBounds() const
	{
		return FBox(-FVector(50, 50, 50), FVector(50, 50, 50));
	}

	UFUNCTION(BlueprintCallable, Category = "GSSceneObject")
	virtual bool IntersectRay(const FRay& WorldRay, FGSHitResult& HitResult, double MaxDistance = 0)
	{
		return false;
	}


	//
	// Element Selection support
	//
	virtual bool SupportsElementSelection() const { return false; }	
	virtual void EnableElementSelection() {}
	virtual TUniquePtr<FToolCommandChange> DisableElementSelection() { return TUniquePtr<FToolCommandChange>();	}
	virtual bool HasCurrentElementSelection() const { return false; }
	virtual TUniquePtr<FToolCommandChange> ClearCurrentElementSelection() { return TUniquePtr<FToolCommandChange>(); }


protected:
	const AActor* GetConstActor() const;

private:
	friend class UGSSceneSubsystem;

	static void ResetSceneObjectIDGenerator();

};