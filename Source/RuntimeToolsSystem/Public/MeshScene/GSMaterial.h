// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"
#include "ImageCore.h"
#include "GSMaterial.generated.h"

class UMaterialInterface;


UENUM(BlueprintType)
enum class EGSMaterialType : uint8
{
	BaseColorOnly = 0
};


/**
 * UGSMaterial is a data-only representation of a Material. It stores the
 * source data (texture image, scalar parameters) used to drive a UE
 * UMaterialInterface, but does not itself create or own any UE Material.
 */
UCLASS(BlueprintType)
class RUNTIMETOOLSSYSTEM_API UGSMaterial : public UObject
{
	GENERATED_BODY()
public:

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GSMaterial")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GSMaterial")
	EGSMaterialType MaterialType = EGSMaterialType::BaseColorOnly;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GSMaterial", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Metallic = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GSMaterial", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Roughness = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GSMaterial", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Specular = 0.5f;

	// BaseColor texture data. FImage is not a USTRUCT and cannot be a UPROPERTY,
	// so it is exposed as a plain member.
	FImage BaseColor;

	// Create a deep copy of this material, owned by NewOuter. The BaseColor image
	// data is fully copied, so the duplicate shares no state with the original.
	UGSMaterial* Duplicate(UObject* NewOuter) const
	{
		UGSMaterial* Copy = NewObject<UGSMaterial>(NewOuter);
		Copy->Name = Name;
		Copy->MaterialType = MaterialType;
		Copy->Metallic = Metallic;
		Copy->Roughness = Roughness;
		Copy->Specular = Specular;
		Copy->BaseColor = BaseColor;	// FImage copy deep-copies RawData
		return Copy;
	}
};


/**
 * UGSMaterialSet is a flat collection of UGSMaterial entries.
 */
UCLASS(BlueprintType)
class RUNTIMETOOLSSYSTEM_API UGSMaterialSet : public UObject
{
	GENERATED_BODY()
public:

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GSMaterialSet")
	TArray<TObjectPtr<UGSMaterial>> Materials;

	// Create a deep copy of this set, owned by NewOuter. Each contained UGSMaterial
	// is itself duplicated (owned by the new set), so the copy is fully independent.
	UGSMaterialSet* Duplicate(UObject* NewOuter) const
	{
		UGSMaterialSet* Copy = NewObject<UGSMaterialSet>(NewOuter);
		Copy->Materials.Reserve(Materials.Num());
		for (const TObjectPtr<UGSMaterial>& Mat : Materials)
		{
			Copy->Materials.Add(Mat ? Mat->Duplicate(Copy) : nullptr);
		}
		return Copy;
	}
};
