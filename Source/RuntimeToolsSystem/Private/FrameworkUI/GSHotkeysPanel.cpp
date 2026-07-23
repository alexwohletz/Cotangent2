#include "FrameworkUI/GSHotkeysPanel.h"
#include "WidgetModel/GSUIHotkeyReference.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "RuntimeToolsFramework/GSHotkeySubsystem.h"

using namespace GS;

void UGSShortcutsViewer::Initialize()
{
    ShortcutsRef = std::make_shared<GS::HotkeyReference>("Shortcuts");
    ShortcutsRef->SetAllowCollapse(true);
    Update();
}

std::shared_ptr<GS::Widget> UGSShortcutsViewer::GetWidget() const
{
    return ShortcutsRef;
}


namespace local
{

const char* KeyToString(FKey Key, bool& bShift)
{
    bool bShiftSet = bShift;
    if (Key == EKeys::LeftBracket)
        return "[";
    else if (Key == EKeys::RightBracket)
        return "]";
    else if (Key == EKeys::LeftParantheses)
        return "(";
    else if (Key == EKeys::RightParantheses)
        return ")";
    else if (Key == EKeys::Backslash)
        return "\\";
    else if (Key == EKeys::Slash)
        return "/";
    else if (Key == EKeys::Tilde)
        return "~";
    else if (Key == EKeys::Subtract)
        return "-";
    else if (Key == EKeys::Equals)
        return "=";
    else if (Key == EKeys::Period) {
        bShift = false;
        return (bShiftSet) ? ">" : ".";
    }
    else if (Key == EKeys::Comma) {
        bShift = false;
        return (bShiftSet) ? "<" : ",";
    }
    else
        return TCHAR_TO_ANSI(*Key.ToString());
}

}

void UGSShortcutsViewer::Update()
{
    ShortcutsRef->ClearAll();

    FText CurGroupName = FText::GetEmpty();

    UGSHotkeySubsystem::Get()->EnumerateScopes(
    [&](FString ScopeName, int) {
        ShortcutsRef->BeginScope(TCHAR_TO_ANSI(*ScopeName));
        CurGroupName = FText::GetEmpty();
    },
    [&](const FGSHotkeyAction& Action, const FText& GroupName) {
        if (((int)Action.Flags & (int)EGSHotkeyFlags::Hidden) != 0)
            return;

        if (GroupName.CompareTo(CurGroupName) != 0) {
            CurGroupName = GroupName;
            ShortcutsRef->BeginGroup(TCHAR_TO_ANSI(*CurGroupName.ToString()));
        }

        bool bShift = (Action.DefaultModifiers & EModifierKey::Shift) != 0;
        bool bCtrl = (Action.DefaultModifiers & EModifierKey::Control) != 0;
        bool bAlt = (Action.DefaultModifiers & EModifierKey::Alt) != 0;

        const char* keystring = local::KeyToString(Action.DefaultKey, bShift);  // will clear bShift for certain keys

        HotkeyKeyInfo keyInfo(keystring, bShift, bCtrl, bAlt);
        HotkeyDescription desc;
        desc.KeyOption[0] = keyInfo;
        desc.Description = TCHAR_TO_ANSI(*Action.UIDescription.ToString());
        ShortcutsRef->AddKey(desc);
    }
    );

}