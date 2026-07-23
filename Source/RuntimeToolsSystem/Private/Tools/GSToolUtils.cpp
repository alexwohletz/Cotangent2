#include "Tools/GSToolUtils.h"

#include "InteractiveTool.h"
#include "UObject/UnrealType.h"

void GS::ResetToDefaults(UInteractiveTool* Tool)
{
}

UE_DISABLE_OPTIMIZATION
void GS::ResetToDefaults(UInteractiveToolPropertySet* PropertySet, const TSet<FString>* IgnoreProperties)
{
	if (PropertySet == nullptr) return;

	const TArray<FString> AlwaysIgnore = { "CachedPropertiesMap" };

	UInteractiveToolPropertySet* PropertySetCDO = GetMutableDefault<UInteractiveToolPropertySet>(PropertySet->GetClass());

	for (TFieldIterator<FProperty> It(PropertySet->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		FString Name = It->GetName();
		if (IgnoreProperties != nullptr && IgnoreProperties->Contains(Name))
			continue;
		if (AlwaysIgnore.Contains(Name) )
			continue;

		const FProperty* Property = *It;

		if (const FFloatProperty* FloatProperty = CastField<FFloatProperty>(Property))
		{
			const void* CDOValuePtr = FloatProperty->ContainerPtrToValuePtr<void>(PropertySetCDO);
			double CDODefaultValue = FloatProperty->GetFloatingPointPropertyValue(CDOValuePtr);
			void* DestValuePtr = FloatProperty->ContainerPtrToValuePtr<void>(PropertySet);
			FloatProperty->SetFloatingPointPropertyValue(DestValuePtr, CDODefaultValue);
		}
		else if (const FDoubleProperty* DoubleProperty = CastField<FDoubleProperty>(Property))
		{
			const void* CDOValuePtr = DoubleProperty->ContainerPtrToValuePtr<void>(PropertySetCDO);
			double CDODefaultValue = DoubleProperty->GetFloatingPointPropertyValue(CDOValuePtr);
			void* DestValuePtr = DoubleProperty->ContainerPtrToValuePtr<void>(PropertySet);
			DoubleProperty->SetFloatingPointPropertyValue(DestValuePtr, CDODefaultValue);
		}
		else if (const FIntProperty* IntProperty = CastField<FIntProperty>(Property))
		{
			const void* CDOValuePtr = IntProperty->ContainerPtrToValuePtr<void>(PropertySetCDO);
			int CDODefaultValue = IntProperty->GetPropertyValue(CDOValuePtr);
			void* DestValuePtr = IntProperty->ContainerPtrToValuePtr<void>(PropertySet);
			IntProperty->SetPropertyValue(DestValuePtr, CDODefaultValue);
		}
		else if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
		{
			const void* CDOValuePtr = BoolProperty->ContainerPtrToValuePtr<void>(PropertySetCDO);
			bool CDODefaultValue = BoolProperty->GetPropertyValue(CDOValuePtr);
			void* DestValuePtr = BoolProperty->ContainerPtrToValuePtr<void>(PropertySet);
			BoolProperty->SetPropertyValue(DestValuePtr, CDODefaultValue);
		}
		else if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			const uint8* SrcPtr = EnumProperty->ContainerPtrToValuePtr<uint8>(PropertySetCDO);
			uint8* DestPtr = EnumProperty->ContainerPtrToValuePtr<uint8>(PropertySet);
			EnumProperty->CopyCompleteValue(DestPtr, SrcPtr);
		}

	}


}
UE_ENABLE_OPTIMIZATION