#pragma once

#include "HAL/Platform.h"

class UInteractiveTool;
class UInteractiveToolPropertySet;

namespace GS
{

RUNTIMETOOLSSYSTEM_API void 
ResetToDefaults(UInteractiveTool* Tool);

RUNTIMETOOLSSYSTEM_API void 
ResetToDefaults(UInteractiveToolPropertySet* PropertySet, const TSet<FString>* IgnoreProperties = nullptr);


}