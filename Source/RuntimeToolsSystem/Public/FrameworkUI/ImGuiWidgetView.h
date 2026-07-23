#pragma once

#include "UObject/Object.h"
#include "ImGuiWidgetView.generated.h"

namespace GS { class Widget; }

UCLASS()
class RUNTIMETOOLSSYSTEM_API UImGuiWidgetView : public UObject
{
	GENERATED_BODY()
public:

	void Initialize(UWorld* TargetWorld);


protected:
	void OnDrawUI();

};