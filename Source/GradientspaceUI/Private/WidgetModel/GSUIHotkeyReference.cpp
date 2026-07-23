// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIHotkeyReference.h"
#include "Core/gs_debug.h"

using namespace GS;

HotkeyKeyInfo::HotkeyKeyInfo()
{}

HotkeyKeyInfo::HotkeyKeyInfo(const std::string& Key, bool bShift, bool bCtrl, bool bAlt)
{
	this->Key = Key;
	ToggleKeys = EToggle::None;
	if (bShift)
		ToggleKeys = (EToggle)((int)ToggleKeys | (int)EToggle::Shift);
	if (bCtrl)
		ToggleKeys = (EToggle)((int)ToggleKeys | (int)EToggle::Ctrl);
	if (bAlt)
		ToggleKeys = (EToggle)((int)ToggleKeys | (int)EToggle::Alt);
}

HotkeyKeyInfo::HotkeyKeyInfo(int MouseButtonIdx, bool bShift, bool bCtrl, bool bAlt)
{
	if ( MouseButtonIdx == 2 )
		ToggleKeys = EToggle::RMB;
	else if ( MouseButtonIdx == 1 )
		ToggleKeys = EToggle::MMB;
	else
		ToggleKeys = EToggle::LMB;
	if (bShift)
		ToggleKeys = (EToggle)((int)ToggleKeys | (int)EToggle::Shift);
	if (bCtrl)
		ToggleKeys = (EToggle)((int)ToggleKeys | (int)EToggle::Ctrl);
	if (bAlt)
		ToggleKeys = (EToggle)((int)ToggleKeys | (int)EToggle::Alt);
}


int HotkeyKeyInfo::AppendText(char* buf) const
{
	int i = 0;
	auto appendchars = [&](const char* s) {
		int num = strnlen_s(s, 16);
		for (int j = 0; j < num; ++j)
			buf[i++] = s[j];
	};

	if ( ((int)ToggleKeys & (int)EToggle::Alt) != 0) 
		appendchars("Alt + ");
	if (((int)ToggleKeys & (int)EToggle::Ctrl) != 0)
		appendchars("Ctrl + ");
	if (((int)ToggleKeys & (int)EToggle::Shift) != 0)
		appendchars("Shift + ");

	bool bPlusPending = false;
	if ( ((int)ToggleKeys & (int)EToggle::AnyMouse) != 0 )
	{
		if (((int)ToggleKeys & (int)EToggle::LMB) != 0)
			appendchars("LeftMouse");
		if (((int)ToggleKeys & (int)EToggle::RMB) != 0)
			appendchars("RightMouse");
		if (((int)ToggleKeys & (int)EToggle::MMB) != 0)
			appendchars("MiddleMouse");
		bPlusPending = true;
	}

	if (Key.length() > 0) {
		if (bPlusPending)
			appendchars(" + ");
		appendchars(Key.c_str());
		if (SecondKey.length() > 0) {
			appendchars(" + "); 
			appendchars(SecondKey.c_str());
		} 

		if (InvKey.length() > 0) {
			appendchars(" / ");
			appendchars(InvKey.c_str());
		}
	}

	buf[i++] = '\0';
	return i;
}



HotkeyDescription::HotkeyDescription()
{
	KeyOption[0] = HotkeyKeyInfo();
	KeyOption[1] = HotkeyKeyInfo();
	KeyOption[2] = HotkeyKeyInfo();
}



HotkeyReference::HotkeyReference(const std::string& label)
	: Widget(EWidgetType::HotkeyReference)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);
}

HotkeyReference::HotkeyReference(TextPtr LabelSource)
	: Widget(EWidgetType::HotkeyReference)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
}

void HotkeyReference::BeginScope(const std::string& ScopeName)
{
	HotkeyScope NewScope;
	NewScope.ScopeLabel = ScopeName;
	Scopes.push_back(NewScope);
	BeginGroup("");
}

void HotkeyReference::BeginGroup(const std::string& GroupName)
{
	HotkeyGroup NewGroup;
	NewGroup.GroupLabel = GroupName;
	Scopes.back().Groups.push_back(NewGroup);
}

void HotkeyReference::AddKey(const HotkeyDescription& Hotkey)
{
	Scopes.back().Groups.back().Hotkeys.push_back(Hotkey);
}

void HotkeyReference::ClearAll()
{
	Scopes.clear();
}


void HotkeyReference::EnumerateHotkeys(
	FunctionRef<void(const std::string&)> ScopeFunc,
	FunctionRef<void(const std::string&)> GroupFunc,
	FunctionRef<void(const HotkeyDescription&)> HotkeyFunc) const
{
	for(const HotkeyScope& Scope : Scopes)
	{
		if (Scope.Groups.size() == 0)
			continue;

		if (Scope.ScopeLabel.length() > 0)
			ScopeFunc(Scope.ScopeLabel);

		for (const HotkeyGroup& Group : Scope.Groups)
		{
			if (Group.Hotkeys.size() == 0)
				continue;

			if (Group.GroupLabel.length() > 0)
				GroupFunc(Group.GroupLabel);

			for (const HotkeyDescription& Hotkey : Group.Hotkeys)
				HotkeyFunc(Hotkey);
		}

	}
}