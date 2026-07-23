#pragma once

#include "HAL/Platform.h"

class UGSMenu;

namespace CT
{

COTANGENTAPPCORE_API UGSMenu* CreateMeshmixerSyncMenu();

COTANGENTAPPCORE_API void UpdateMeshmixerAvailableState(float deltaTime);
COTANGENTAPPCORE_API bool IsMeshmixerAvailable();

COTANGENTAPPCORE_API void ImportMeshmixerScene(bool bOnlySelected);


COTANGENTAPPCORE_API void UpdateMeshmixerSyncState(float deltaTime);
COTANGENTAPPCORE_API bool CanSyncWithMeshmixer();

COTANGENTAPPCORE_API void SyncFromMeshmixer();

COTANGENTAPPCORE_API void SyncToMeshmixer();


}
