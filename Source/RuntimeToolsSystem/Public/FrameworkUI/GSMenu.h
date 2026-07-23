#pragma once

#include "UObject/Object.h"

#include "GSMenu.generated.h"

struct FGSMenuItem
{
	FString Name;
	TFunction<bool()> IsEnabled;
	TFunction<void()> Action;

	FText Tooltip;

	TArray<FGSMenuItem> SubItems;
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSMenu : public UObject
{
	GENERATED_BODY()
public:
	
	FString MenuName;
	TArray<FGSMenuItem> Items;
};