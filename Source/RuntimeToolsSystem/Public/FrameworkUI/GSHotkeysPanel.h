#pragma once

#include "UObject/Object.h"

#include "GSHotkeysPanel.generated.h"

namespace GS { class Widget; }
namespace GS { class HotkeyReference; }		// todo rename to shortcuts?

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSShortcutsViewer : public UObject
{
	GENERATED_BODY()
public:
	void Initialize();
	void Update();

	std::shared_ptr<GS::Widget> GetWidget() const;

protected:
	std::shared_ptr<GS::HotkeyReference> ShortcutsRef;
};
