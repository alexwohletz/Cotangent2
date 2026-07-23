// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIText.h"
#include "WidgetModel/GSUISimpleMenuSource.h"
#include "Math/GSIndex2.h"
#include "Core/FunctionRef.h"
#include <functional>
#include <vector>


namespace GS
{

// Minimal vertical-spacer widget. Renders as a fixed-height empty area, used
// to break up groups of buttons/widgets within a ControlPanel.
class GRADIENTSPACEUI_API Spacer : public Widget
{
public:
	Spacer(float InHeightInLines = 0.5f)
		: Widget(EWidgetType::Spacer), HeightInLines(InHeightInLines) {}
	float GetHeightInLines() const { return HeightInLines; }
protected:
	float HeightInLines = 0.5f;
};
typedef std::shared_ptr<Spacer> SpacerPtr;


// Minimal horizontal-rule widget. Renders as a full-width separator line, used to
// visually divide groups of widgets within a ControlPanel.
class GRADIENTSPACEUI_API Separator : public Widget
{
public:
	Separator() : Widget(EWidgetType::Separator) {}
};
typedef std::shared_ptr<Separator> SeparatorPtr;


class GRADIENTSPACEUI_API ControlPanel : public Widget
{
public:
	ControlPanel(const std::string& label = "");
	ControlPanel(TextPtr LabelSource);

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

	void ClearAll();

	void SetEnableAdvancedToggle(bool bEnabled) { bShowAdvancedToggle = bEnabled; }
	bool GetEnableAdvancedToggle() const { return bShowAdvancedToggle; }
	void SetAdvancedToggleState(bool bEnabled) { bAdvancedToggleState = bEnabled; }
	bool GetAdvancedToggleState() const { return bAdvancedToggleState; }

	void SetEnableTitleBarMenu(bool bEnabled) { bShowTitleBarMenu = bEnabled; }
	bool GetEnableTitleBarMenu() const { return bShowTitleBarMenu; }
	void SetTitleBarMenu(std::shared_ptr<SimpleMenuSource> Menu, bool bEnable = true) { TitleBarMenu = Menu; bShowTitleBarMenu = bEnable; }
	bool IsTitleBarMenuEnabled() const { return bShowTitleBarMenu && !!TitleBarMenu; }
	const SimpleMenuSource* GetTitleBarMenu() const { return TitleBarMenu.get(); }
	void ResetTitleBarMenu() { TitleBarMenu.reset(); bShowTitleBarMenu = false; }

	//! When true, the panel renders a native ImGui close (X) button in its title bar.
	//! Clicking it sets the panel's visibility to false (panel stays in the WidgetScene).
	void SetShowCloseButton(bool bShow) { bShowCloseButton = bShow; }
	bool GetShowCloseButton() const { return bShowCloseButton; }

	//! When true, the renderer draws a fullscreen dimming scrim directly behind this panel
	//! (above all other UI) while it is visible, and the scrim captures all mouse input so
	//! nothing behind the panel is clickable. Use for dialogs that should behave modally
	//! (e.g. API Keys, Weights Manager). The renderer handles the scrim; this is just the flag.
	void SetIsModal(bool bModal) { bIsModal = bModal; }
	bool GetIsModal() const { return bIsModal; }

	//! When set, the panel renders a native ImGui menu bar above its content.
	//! The callback is invoked between BeginMenuBar/EndMenuBar; it should issue
	//! ImGui::BeginMenu/MenuItem/EndMenu calls to populate the bar.
	void SetMenuBarCallback(std::function<void()> Callback) { MenuBarCallback = std::move(Callback); }
	bool HasMenuBar() const { return !!MenuBarCallback; }
	void DrawMenuBar() const { if (MenuBarCallback) MenuBarCallback(); }

	//! Title bar tabs — when set, the panel draws tab-style buttons inside its
	//! title bar (replacing the title text). The on-change callback fires when
	//! the user clicks a different tab; the active index is persisted on the panel.
	void SetTitleBarTabs(std::vector<std::string> TabLabels, int InitialActive = 0) {
		TitleBarTabs = std::move(TabLabels);
		int N = (int)TitleBarTabs.size();
		int Clamped = (InitialActive < 0) ? 0 : ((InitialActive >= N) ? (N - 1) : InitialActive);
		ActiveTitleBarTab = (N == 0) ? 0 : Clamped;
	}
	void SetActiveTitleBarTab(int Index) { ActiveTitleBarTab = Index; }
	int GetActiveTitleBarTab() const { return ActiveTitleBarTab; }
	bool HasTitleBarTabs() const { return !TitleBarTabs.empty(); }
	const std::vector<std::string>& GetTitleBarTabs() const { return TitleBarTabs; }
	void SetOnTitleBarTabChanged(std::function<void(int)> Callback) { OnTitleBarTabChanged = std::move(Callback); }
	void NotifyTitleBarTabChanged(int NewIndex) const { if (OnTitleBarTabChanged) OnTitleBarTabChanged(NewIndex); }

	//! Requests that the renderer force-resize the panel window to its intrinsic
	//! content width on the next frame. Needed because fill-width child widgets
	//! prevent ImGui's AlwaysAutoResize from shrinking the window when content
	//! becomes narrower (e.g., on tab swap). The flag is consumed once and cleared.
	void RequestResize() { bPendingResize = true; }
	bool ConsumePendingResize() { bool b = bPendingResize; bPendingResize = false; return b; }

	int BeginSection(const std::string& SectionName = "");

	//int BeginRowColumns(int ColumnsHint = 1)
	//{
	//	if (Sections.size() == 0)
	//		BeginSection("");
	//	WidgetSection& Section = Sections.back();
	//	WidgetRow NewRow;
	//	NewRow.Widgets.reserve(ColumnsHint);
	//	Section.Rows.push_back(NewRow);
	//}

	Index2i AddWidget(WidgetPtr Widget);
	Index2i AddWidgetRow(WidgetPtr WidgetA, WidgetPtr WidgetB = nullptr, WidgetPtr WidgetC = nullptr);

	//! Convenience helper: adds a Spacer widget as its own row, used to break up
	//! groups of widgets within a section.
	Index2i AddSpacer(float HeightInLines = 0.5f) {
		return AddWidget(std::make_shared<Spacer>(HeightInLines));
	}

	//! Convenience helper: adds a Separator widget as its own row, drawing a
	//! horizontal divider line between groups of widgets within a section.
	Index2i AddSeparator() {
		return AddWidget(std::make_shared<Separator>());
	}

protected:
	TextPtr Label;

	bool bShowAdvancedToggle = false;
	bool bAdvancedToggleState = false;

	struct WidgetRow
	{
		std::vector<WidgetPtr> Widgets;		// size will be 1 in most cases and maybe we should have some small-vector optimization for this?
	};

	struct WidgetSection
	{
		std::vector<WidgetRow> Rows;
		TextPtr SectionName;
	};

	std::vector<WidgetSection> Sections;


	bool bShowTitleBarMenu = false;
	std::shared_ptr<SimpleMenuSource> TitleBarMenu;

	bool bShowCloseButton = false;
	bool bIsModal = false;
	std::function<void()> MenuBarCallback;

	std::vector<std::string> TitleBarTabs;
	int ActiveTitleBarTab = 0;
	std::function<void(int)> OnTitleBarTabChanged;

	bool bPendingResize = false;

public:

	virtual void EnumerateSections(FunctionRef<void(int SectionIndex, const std::string& SectionLabelText)> SectionFunc) const
	{
		int N = (int)Sections.size();
		for (int i = 0; i < N; ++i) 
		{
			const std::string& SectionLabel = Sections[i].SectionName->GetText();
			SectionFunc(i, SectionLabel);
		}
	}

	virtual void EnumerateRows(int SectionIndex, 
		FunctionRef<void(int RowIndex, const std::vector<WidgetPtr>& RowWidgets)> RowFunc) const
	{
		const WidgetSection& Section = Sections[SectionIndex];
		int N = (int)Section.Rows.size();
		for (int i = 0; i < N; ++i) {
			RowFunc(i, Section.Rows[i].Widgets);
		}
	}

};

}