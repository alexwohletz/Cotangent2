// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIText.h"
#include "Core/FunctionRef.h"
#include <vector>

namespace GS
{

struct GRADIENTSPACEUI_API HotkeyKeyInfo
{
	enum class EToggle : int
	{
		None = 0,
		LMB = 1,
		MMB = 1<<1,
		RMB = 1<<2,
		Shift = 1<<3,
		Ctrl = 1<<4,
		Alt = 1<<5,

		AnyMouse = LMB | RMB | MMB,
		CtrlShift = Shift | Ctrl
	};

	EToggle ToggleKeys = EToggle::None;
	std::string Key;
	std::string SecondKey;

	std::string InvKey;		// for hotkey pairs, like < > or [ ]

	HotkeyKeyInfo();
	explicit HotkeyKeyInfo(const std::string& Key, bool bShift = false, bool bCtrl = false, bool bAlt = false);
	explicit HotkeyKeyInfo(int MouseButtonIdx, bool bShift = false, bool bCtrl = false, bool bAlt = false);


	inline bool IsValid() const {
		return ToggleKeys != EToggle::None || Key.length() > 0;
	}

	int AppendText(char* buf) const;
};


struct GRADIENTSPACEUI_API HotkeyDescription
{
	HotkeyKeyInfo KeyOption[3];

	std::string Description;
	std::string Note;

	HotkeyDescription();

	inline int NumKeys() const { 
		if (KeyOption[2].IsValid()) return 3;
		if (KeyOption[1].IsValid()) return 2;
		return 1;
	}
};


class GRADIENTSPACEUI_API HotkeyReference : public Widget
{
public:
	HotkeyReference(const std::string& label = "");
	HotkeyReference(TextPtr LabelSource);

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

	void BeginScope(const std::string& ScopeName);
	void BeginGroup(const std::string& GroupName);
	void AddKey(const HotkeyDescription& Hotkey);
	void ClearAll();

	void EnumerateHotkeys(
		FunctionRef<void(const std::string&)> ScopeFunc,
		FunctionRef<void(const std::string&)> GroupFunc,
		FunctionRef<void(const HotkeyDescription&)> HotkeyFunc) const;

protected:
	TextPtr Label;

	struct HotkeyGroup
	{
		std::string GroupLabel;
		std::vector<HotkeyDescription> Hotkeys;
	};

	struct HotkeyScope
	{
		std::string ScopeLabel;
		std::vector<HotkeyGroup> Groups;
	};

	std::vector<HotkeyScope> Scopes;
};

}