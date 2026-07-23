#include "FrameworkUI/ImGuiWidgetView.h"
#include "FrameworkUI/GSToolUISubsystem.h"
#include "FrameworkUI/GSToolPalette.h"
#include "MeshScene/GSSceneSettings.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "Settings/GSPersistentUEToolSettings.h"
#include "RuntimeToolsFramework/GSInputHandler.h"
#include "GSToolsSystem.h"

#include "ImGuiModule.h"
#include "ImGuiModuleProperties.h"
#include "ImGuiDelegates.h"
#include "imgui.h"
#include "imgui_internal.h"		// for ImGuiInputTextState + GetInputTextState (popup select-all)

#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIWidgetScene.h"
#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUIToolbar.h"
#include "WidgetModel/GSUIHotkeyReference.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIRealTextEntry.h"
#include "WidgetModel/GSUIIntTextEntry.h"
#include "WidgetModel/GSUITextEntry.h"
#include "WidgetModel/GSUIPromptEntry.h"
#include "WidgetModel/GSUITextView.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIEnumButtonSet.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIToggleButton.h"
#include "WidgetModel/GSUIToggleButtonSet.h"
#include "WidgetModel/GSUIColorPicker.h"
#include "WidgetModel/GSUICustomWidget.h"

#include "FrameworkUI/GSMenu.h"

#include "HAL/PlatformApplicationMisc.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Console.h"			// UConsole::FakeGotoState (Debug > Console)

// Debug > Render Info readout lives in ImGuiWidgetView_Util.cpp (kept out of this file).
namespace GS { void DrawRenderInfo(); }


namespace
{
	// Persistent UTF-8 buffer that GSImGuiGetClipboardText returns a pointer into. ImGui's
	// InputText reads the returned pointer synchronously inside the same call, then doesn't
	// hold onto it past the next ImGui call - one buffer reused per paste is enough.
	static TArray<char> GClipboardPasteUtf8;

	// Route ImGui clipboard reads through Slate/UE's cross-platform clipboard rather than
	// ImGui's bundled Win32 default. The Win32 default uses OpenClipboard(NULL), which can
	// silently fail under a UE host (other Windows owning the clipboard, ANSI-vs-Unicode
	// quirks, etc.) - which is why Ctrl+V in any ImGui InputText was a coin-flip before
	// this hook went in. FPlatformApplicationMisc::ClipboardPaste is the same path the
	// editor's text widgets use, so paste here matches the rest of the engine's UX.
	const char* GSImGuiGetClipboardText(void* /*user_data*/)
	{
		FString Text;
		FPlatformApplicationMisc::ClipboardPaste(Text);
		const FTCHARToUTF8 Utf8(*Text);
		const int32 Len = Utf8.Length();
		GClipboardPasteUtf8.SetNumUninitialized(Len + 1);
		if (Len > 0)
			FMemory::Memcpy(GClipboardPasteUtf8.GetData(), Utf8.Get(), Len);
		GClipboardPasteUtf8[Len] = 0;
		return GClipboardPasteUtf8.GetData();
	}

	void GSImGuiSetClipboardText(void* /*user_data*/, const char* text)
	{
		if (!text) return;
		const FString WideText(UTF8_TO_TCHAR(text));
		FPlatformApplicationMisc::ClipboardCopy(*WideText);
	}
}


void UImGuiWidgetView::Initialize(UWorld* TargetWorld)
{
	// enable ImGUI input
	FImGuiModule::Get().GetProperties().SetInputEnabled(true);

	// Install Slate-backed clipboard hooks once per world (idempotent - ImGui just overwrites
	// the previous function pointer). The legacy IO.GetClipboardTextFn / SetClipboardTextFn
	// path is intentionally chosen over the newer PlatformIO equivalents: ImGui auto-remaps
	// them at NewFrame as long as PlatformIO still holds the bundled default impl, which it
	// does here. Doing it at world-init time guarantees the ImGui context already exists.
	ImGui::GetIO().GetClipboardTextFn = &GSImGuiGetClipboardText;
	ImGui::GetIO().SetClipboardTextFn = &GSImGuiSetClipboardText;
	ImGui::GetIO().ClipboardUserData  = nullptr;

	// test
	FImGuiDelegates::OnWorldDebug(TargetWorld).AddLambda([&]() {

		// if imgui wants to capture text, notify UGSInputHandler, otherwise
		// it will intercept all keydown/up at a lower level than slate/imgui text capture
		bool bImGuiTextCapture = (ImGui::GetIO().WantTextInput || ImGui::GetIO().WantCaptureKeyboard);
		UGSInputHandler::ExternalTextCaptureActive = bImGuiTextCapture;

		OnDrawUI();
	});
}


struct UIActionList
{
	std::vector<std::function<void(void)>> RunActions;
};

struct ImGuiWindowName
{
	char buf[256];

	ImGuiWindowName(const std::string& FromName, const void* pSourcePointer, const char* pFallbackName) {
		if (FromName.empty()) {
			sprintf_s(buf, 256, "%s_%p", pFallbackName, pSourcePointer);
		}
		else {
			sprintf_s(buf, 256, "%s", FromName.c_str());
		}
	}

	operator const char* () const { return buf; }
};


struct ImGuiItemName
{
	char buf[256];

	ImGuiItemName(const ImGuiWindowName& WindowName, const char* ItemName) {
		sprintf_s(buf, 256, "%s_%s", (const char*)WindowName, ItemName);
	}

	operator const char* () const { return buf; }
};


struct DrawWidgetState
{
	bool bLabelsOnLeft = false;
	int LeftLabelFixedWidth = 0;
};


static ImGuiWindowFlags MakeWindowFlags(bool bNoTitleBar, bool bNoScrollBar, bool bNoMove, bool bNoResize, bool bNoCollapse)
{
	ImGuiWindowFlags window_flags = 0;
	if (bNoTitleBar)        window_flags |= ImGuiWindowFlags_NoTitleBar;
	if (bNoScrollBar)       window_flags |= ImGuiWindowFlags_NoScrollbar;
	if (bNoMove)            window_flags |= ImGuiWindowFlags_NoMove;
	if (bNoResize)          window_flags |= ImGuiWindowFlags_NoResize;
	if (bNoCollapse)        window_flags |= ImGuiWindowFlags_NoCollapse;
	//if (no_nav)             window_flags |= ImGuiWindowFlags_NoNav;
	//if (no_background)      window_flags |= ImGuiWindowFlags_NoBackground;
	//if (no_bring_to_front)  window_flags |= ImGuiWindowFlags_NoBringToFrontOnFocus;
	//if (unsaved_document)   window_flags |= ImGuiWindowFlags_UnsavedDocument;
	return window_flags;
}


static bool imgui_in_left_aligned_label_table = false;

static void TryPushLeftAlignedWidgetLabel(std::string& label_string, const DrawWidgetState& DrawState)
{
	if (DrawState.bLabelsOnLeft == false)
		return;

	check(!imgui_in_left_aligned_label_table);

	//ImGuiTableFlags table_flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_BordersOuter;
	ImGuiTableFlags table_flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoBordersInBody;
	ImGui::BeginTable((label_string + "_table").c_str(), 2, table_flags);
	ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed, DrawState.LeftLabelFixedWidth);
	ImGui::TableSetupColumn("widget", ImGuiTableColumnFlags_WidthStretch);
	ImGui::TableNextRow();
	ImGui::TableSetColumnIndex(0);
	ImGui::Text(label_string.c_str());
	ImGui::TableSetColumnIndex(1);
	ImGui::SetNextItemWidth(-1);
	
	imgui_in_left_aligned_label_table = true;
	label_string = "##" + label_string;		// hide label when used w/ widget by caller
}

static void TryPopLeftAlignedWidgetLabel()
{
	if (imgui_in_left_aligned_label_table) {
		ImGui::EndTable();
		imgui_in_left_aligned_label_table = false;
	}
}

static void DrawWidgetTooltip(const GS::Widget& Widget)
{
	if (Widget.HasTooltip()) {
		if (ImGui::BeginItemTooltip())
		{
			ImGui::PushTextWrapPos(ImGui::GetFontSize() * 40.0f);
			ImGui::TextUnformatted(Widget.GetTooltip().c_str());
			ImGui::PopTextWrapPos();
			ImGui::EndTooltip();
			// BeginTooltip / TextUnformatted runs ItemAdd inside the tooltip window,
			// which clears the global g.NextItemData.HasFlags — and in the left-label
			// table layout that's where TryPushLeftAlignedWidgetLabel just stashed the
			// SetNextItemWidth(-1) used to stretch the widget across its column. Reapply
			// it so sliders/etc. don't visibly shrink the frame the tooltip first shows.
			if (imgui_in_left_aligned_label_table) {
				ImGui::SetNextItemWidth(-1);
			}
		}
		//ImGui::SetItemTooltip(CheckBox.GetTooltip().c_str());
	}
}


static void DrawCheckBox(GS::Checkbox& CheckBox, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	std::string checkbox_label = CheckBox.GetLabel();
	TryPushLeftAlignedWidgetLabel(checkbox_label, DrawState);
	DrawWidgetTooltip(CheckBox);		// if we do it here, only the label has the tooltip

	bool bValue = CheckBox.GetChecked();
	if ( ImGui::Checkbox(checkbox_label.c_str(), &bValue) ) {
		ActionList.RunActions.push_back(
			[&CheckBox, bValue]() { CheckBox.SetChecked(bValue); }
		);
	}

	TryPopLeftAlignedWidgetLabel();
}

static void DrawRealSlider(GS::RealSlider& Slider, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	std::string slider_label = Slider.GetLabel();
	TryPushLeftAlignedWidgetLabel(slider_label, DrawState);
	DrawWidgetTooltip(Slider);		// if we do it here, only the label has the tooltip

	float value = (float)Slider.GetValue();
	GS::Vector2d SliderRange = Slider.GetUIRange();
	const char* formatString = "%.3f";

	if ( ImGui::SliderFloat(slider_label.c_str(), &value, SliderRange.X, SliderRange.Y, formatString, ImGuiSliderFlags_None) )
	{
		ActionList.RunActions.push_back(
			[&Slider, value]() { Slider.SetValue(value); }
		);
	}

	TryPopLeftAlignedWidgetLabel();
}

static void DrawIntSlider(GS::IntSlider& Slider, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	std::string slider_label = Slider.GetLabel();
	TryPushLeftAlignedWidgetLabel(slider_label, DrawState);
	DrawWidgetTooltip(Slider);		// if we do it here, only the label has the tooltip

	int value = (int)Slider.GetValue();
	GS::Vector2i SliderRange = Slider.GetUIRange();
	const char* formatString = "%d";

	if (ImGui::SliderInt(slider_label.c_str(), &value, SliderRange.X, SliderRange.Y, formatString, ImGuiSliderFlags_None))
	{
		ActionList.RunActions.push_back(
			[&Slider, value]() { Slider.SetValue(value); }
		);
	}

	TryPopLeftAlignedWidgetLabel();
}


namespace local_color_picker
{
	constexpr int kCols = 12;
	constexpr int kRows = 3;
	constexpr int kMaxRecent = kCols * kRows;

	// Process-wide most-recently-used color list, shared across all ColorPicker popups.
	// Seeded with a default palette so the grid is never empty.
	static std::vector<ImVec4> RecentColors = {
		ImVec4(1.0f, 0.0f, 0.0f, 1.0f),    // red
		ImVec4(0.0f, 1.0f, 0.0f, 1.0f),    // green
		ImVec4(0.0f, 0.0f, 1.0f, 1.0f),    // blue
		ImVec4(1.0f, 1.0f, 0.0f, 1.0f),    // yellow
		ImVec4(1.0f, 0.0f, 1.0f, 1.0f),    // magenta
		ImVec4(0.0f, 1.0f, 1.0f, 1.0f),    // cyan
		ImVec4(1.0f, 1.0f, 1.0f, 1.0f),    // white
		ImVec4(0.75f, 0.75f, 0.75f, 1.0f), // 25% grey
		ImVec4(0.5f, 0.5f, 0.5f, 1.0f),    // 50% grey
		ImVec4(0.25f, 0.25f, 0.25f, 1.0f), // 75% grey
		ImVec4(0.0f, 0.0f, 0.0f, 1.0f),    // black
	};

	// Open-state tracker for "push to recent on close if changed". Only one ImGui popup
	// is open at a time, so a single slot identified by picker pointer is sufficient.
	static void* g_open_picker = nullptr;
	static ImVec4 g_color_on_open(0, 0, 0, 0);

	static void PushRecent(const ImVec4& c)
	{
		const float eps = 1.0f / 512.0f;
		for (auto it = RecentColors.begin(); it != RecentColors.end(); ++it) {
			if (fabsf(it->x - c.x) < eps && fabsf(it->y - c.y) < eps && fabsf(it->z - c.z) < eps) {
				RecentColors.erase(it);
				break;
			}
		}
		RecentColors.insert(RecentColors.begin(), c);
		if ((int)RecentColors.size() > kMaxRecent)
			RecentColors.resize(kMaxRecent);
	}
}

static void DrawColorPicker(GS::ColorPicker& Picker, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	const std::string header_label = Picker.GetLabel();		// preserved for popup header
	std::string picker_label = header_label;
	TryPushLeftAlignedWidgetLabel(picker_label, DrawState);
	DrawWidgetTooltip(Picker);		// if we do it here, only the label has the tooltip

	GS::Vector4f value = Picker.GetValue();
	float rgb[3] = { value.X, value.Y, value.Z };

	GS::Vector2d ClampRange = Picker.GetClampRange();
	const bool bHDR = (ClampRange.Y > 1.0);
	ImGuiColorEditFlags hdrFlags = bHDR ? (ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float) : 0;

	bool bChanged = false;

	ImGui::PushID(picker_label.c_str());

	// Inline: small fixed-size swatch + uint8 RGB inputs filling remaining width.
	// Click the swatch to open the custom popup which has the SV picker + both formats.
	const float square_sz = ImGui::GetFrameHeight();
	ImVec4 displayColor(rgb[0], rgb[1], rgb[2], 1.0f);
	if (ImGui::ColorButton("##swatch", displayColor, ImGuiColorEditFlags_None, ImVec2(square_sz, square_sz)))
		ImGui::OpenPopup("color_popup");

	ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);

	ImGui::SetNextItemWidth(-1);
	ImGuiColorEditFlags inlineFlags =
		hdrFlags | ImGuiColorEditFlags_Uint8 | ImGuiColorEditFlags_DisplayRGB |
		ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoPicker | ImGuiColorEditFlags_NoOptions;
	if (ImGui::ColorEdit3("##inline", rgb, inlineFlags))
		bChanged = true;

	// Detect open/close transitions for this picker's popup so we can push the
	// final color to the Recent Colors list (only on close, only if changed).
	const bool currently_open = ImGui::IsPopupOpen("color_popup");
	const bool was_this_open = (local_color_picker::g_open_picker == &Picker);
	if (currently_open && !was_this_open) {
		local_color_picker::g_open_picker = &Picker;
		local_color_picker::g_color_on_open = ImVec4(rgb[0], rgb[1], rgb[2], 0);
	}
	else if (!currently_open && was_this_open) {
		const ImVec4& start = local_color_picker::g_color_on_open;
		if (rgb[0] != start.x || rgb[1] != start.y || rgb[2] != start.z)
			local_color_picker::PushRecent(ImVec4(rgb[0], rgb[1], rgb[2], 0));
		local_color_picker::g_open_picker = nullptr;
	}

	if (ImGui::BeginPopup("color_popup"))
	{
		// Header: forwarded panel label on the left, close-button on the right.
		// Click-outside dismissal still works; the X button is just an explicit affordance.
		ImGui::AlignTextToFramePadding();
		const std::string header_text = header_label + " Color";
		ImGui::TextUnformatted(header_text.c_str());
		ImGui::SameLine();
		const float closeBtnSz = ImGui::GetFrameHeight();
		const float offsetX = ImGui::GetContentRegionAvail().x - closeBtnSz;
		if (offsetX > 0)
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + offsetX);
		if (ImGui::Button("x", ImVec2(closeBtnSz, closeBtnSz)))
			ImGui::CloseCurrentPopup();
		ImGui::Separator();

		// Big SV/Hue picker with no built-in input row (we add our own below)
		ImGuiColorEditFlags pickerFlags =
			hdrFlags | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_NoSidePreview;
		if (ImGui::ColorPicker3("##picker", rgb, pickerFlags))
			bChanged = true;

		ImGui::Separator();

		// Float RGB row (0..1, or HDR range). NoPicker prevents the swatch from re-opening a popup.
		ImGuiColorEditFlags floatFlags =
			hdrFlags | ImGuiColorEditFlags_Float | ImGuiColorEditFlags_DisplayRGB |
			ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoOptions | ImGuiColorEditFlags_NoPicker;
		if (ImGui::ColorEdit3("##float", rgb, floatFlags))
			bChanged = true;

		// Uint8 RGB row (0..255). Always 8-bit even in HDR mode — a sensible "display" view.
		ImGuiColorEditFlags intFlags =
			ImGuiColorEditFlags_Uint8 | ImGuiColorEditFlags_DisplayRGB |
			ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoOptions | ImGuiColorEditFlags_NoPicker;
		if (ImGui::ColorEdit3("##int", rgb, intFlags))
			bChanged = true;

		// HSV row (Float 0..1).
		ImGuiColorEditFlags hsvFlags =
			ImGuiColorEditFlags_Float | ImGuiColorEditFlags_DisplayHSV |
			ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoOptions | ImGuiColorEditFlags_NoPicker;
		if (ImGui::ColorEdit3("##hsv", rgb, hsvFlags))
			bChanged = true;

		// Recent colors grid (12 cols x 3 rows). Selecting a swatch updates the picker
		// without closing the popup (popups only close on clicks outside their window).
		if (!local_color_picker::RecentColors.empty())
		{
			ImGui::Separator();
			ImGui::TextUnformatted("Recent");

			// Pack swatches with no gap so they read as one image-palette block.
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));

			const float avail_w = ImGui::GetContentRegionAvail().x;
			float swatch = avail_w / (float)local_color_picker::kCols;
			if (swatch < 4.0f) swatch = 4.0f;

			const int N = (int)local_color_picker::RecentColors.size();
			for (int i = 0; i < N; ++i) {
				if (i % local_color_picker::kCols != 0)
					ImGui::SameLine();
				ImGui::PushID(i);
				const ImVec4& c = local_color_picker::RecentColors[i];
				if (ImGui::ColorButton("##recent", c,
						ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder | ImGuiColorEditFlags_NoDragDrop,
						ImVec2(swatch, swatch)))
				{
					rgb[0] = c.x; rgb[1] = c.y; rgb[2] = c.z;
					bChanged = true;
				}
				ImGui::PopID();
			}

			ImGui::PopStyleVar();
		}

		ImGui::EndPopup();
	}

	ImGui::PopID();

	if (bChanged) {
		GS::Vector4f newValue(rgb[0], rgb[1], rgb[2], value.W);
		ActionList.RunActions.push_back(
			[&Picker, newValue]() { Picker.SetValue(newValue); }
		);
	}

	TryPopLeftAlignedWidgetLabel();
}


static void DrawEnumComboSelector(GS::EnumComboSelector& Enum, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	const bool bHideLabel = Enum.GetBehaviorInfo().HideLabel;

	std::string enum_label = Enum.GetLabel();
	if (!bHideLabel) {
		TryPushLeftAlignedWidgetLabel(enum_label, DrawState);
		DrawWidgetTooltip(Enum);		// if we do it here, only the label has the tooltip
	} else {
		// Hidden label: give the combo an ID-only ("##") label so ImGui draws no text
		// beside it, and stretch it across the full row width. (The "##Label" trick is
		// only honored by ImGui widgets like BeginCombo, not by the Text() used to draw
		// the left-aligned label, so hiding has to be handled here rather than upstream.)
		enum_label = "##" + enum_label;
		ImGui::SetNextItemWidth(-1);
	}

	int selected_index = (int)Enum.GetIndex();
	int new_selected_index = selected_index;
	const std::string& CurValue = Enum.GetIndexInfo(selected_index).second;

	if (ImGui::BeginCombo(enum_label.c_str(), CurValue.c_str(), /*ImGuiComboFlags_WidthFitPreview*/0))
	{
		for (int n = 0; n < Enum.GetNumIndices(); n++)
		{
			auto item = Enum.GetIndexInfo(n);
			const bool is_selected = (selected_index == n);
			if (ImGui::Selectable(item.second.c_str(), is_selected))
				new_selected_index = n;

			// Set the initial focus when opening the combo (scrolling + keyboard navigation focus)
			if (is_selected)
				ImGui::SetItemDefaultFocus();
		}

		ImGui::EndCombo();
	}

	if (bHideLabel)
		DrawWidgetTooltip(Enum);		// no label to host the tooltip, so attach it to the combo
	else
		TryPopLeftAlignedWidgetLabel();

	if (new_selected_index != selected_index) {
		ActionList.RunActions.push_back(
			[&Enum, new_selected_index]() { Enum.SetIndex(new_selected_index); }
		);
	}
}



static void DrawEnumButtonSet(GS::EnumButtonSet& Enum, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	const bool bHideLabel = Enum.GetBehaviorInfo().HideLabel;

	std::string enum_label = Enum.GetLabel();
	if (!bHideLabel) {
		TryPushLeftAlignedWidgetLabel(enum_label, DrawState);
		DrawWidgetTooltip(Enum);		// label-level tooltip — attaches to the label text
	}

	int selected_index = (int)Enum.GetIndex();
	int new_selected_index = selected_index;

	const int N = Enum.GetNumIndices();

	// When label is hidden, stretch buttons across the full row width.
	ImVec2 ButtonSize(0.0f, 0.0f);
	if (bHideLabel && N > 0) {
		float spacing = ImGui::GetStyle().ItemSpacing.x;
		float avail_w = ImGui::GetContentRegionAvail().x;
		ButtonSize.x = (avail_w - spacing * (N - 1)) / (float)N;
	}

	// When buttons are natural-sized, allow wrapping to additional lines if the row overflows.
	const bool bWrapButtons = (ButtonSize.x == 0.0f);
	const float ItemSpacingX = ImGui::GetStyle().ItemSpacing.x;
	const float FramePaddingX = ImGui::GetStyle().FramePadding.x;
	const float WrapAvailW = bWrapButtons ? ImGui::GetContentRegionAvail().x : 0.0f;
	float row_used = 0.0f;

	for (int n = 0; n < N; n++)
	{
		auto item = Enum.GetIndexInfo(n);
		const std::string& label = item.second;
		const bool is_selected = (selected_index == n);

		float btn_w = ImGui::CalcTextSize(label.c_str(), nullptr, true).x + FramePaddingX * 2.0f;

		if (n > 0) {
			if (bWrapButtons) {
				float prospective = row_used + ItemSpacingX + btn_w;
				if (prospective <= WrapAvailW) {
					ImGui::SameLine();
					row_used = prospective;
				} else {
					row_used = btn_w;	// wrap: ImGui starts a new line at cell's left edge
				}
			} else {
				ImGui::SameLine();
			}
		} else {
			row_used = btn_w;
		}
		if (is_selected)
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0.2f, 0.8f, 0.4f, 1.0f });

		if (ImGui::Button(label.c_str(), ButtonSize)) {
			new_selected_index = n;
		}

		if (is_selected)
			ImGui::PopStyleColor(1);

		std::string item_tooltip = Enum.GetIndexTooltip(n);
		if (!item_tooltip.empty())
			ImGui::SetItemTooltip("%s", item_tooltip.c_str());
	}

	if (!bHideLabel)
		TryPopLeftAlignedWidgetLabel();

	if (new_selected_index != selected_index)
	{
		ActionList.RunActions.push_back(
			[&Enum, new_selected_index]() { Enum.SetIndex(new_selected_index); }
		);
	}
}


static void DrawActionButton(GS::ActionButton& Button, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	// this seems to do fill-width but it breaks sameline-rows of buttons?
	ImVec2 ButtonSize(-1.0f, 0.0f);
	//ImVec2 ButtonSize(0.0f, 0.0f);

	// Optional dynamic tint. Push Button + ButtonHovered + ButtonActive so the hover/press
	// shades match the tint instead of reverting to the theme default mid-interaction.
	GS::Vector4f Tint;
	const bool bTinted = Button.QueryTintColor(Tint);
	if (bTinted) {
		const ImVec4 Base(Tint.X, Tint.Y, Tint.Z, Tint.W);
		const ImVec4 Hover(FMath::Min(Tint.X * 1.15f, 1.0f), FMath::Min(Tint.Y * 1.15f, 1.0f), FMath::Min(Tint.Z * 1.15f, 1.0f), Tint.W);
		const ImVec4 Active(Tint.X * 0.85f, Tint.Y * 0.85f, Tint.Z * 0.85f, Tint.W);
		ImGui::PushStyleColor(ImGuiCol_Button, Base);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Hover);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, Active);
	}

	if ( ImGui::Button(Button.GetLabel().c_str(), ButtonSize) ) {
		ActionList.RunActions.push_back(
			[&Button]() { Button.Execute(); }
		);
	}

	if (bTinted) {
		ImGui::PopStyleColor(3);
	}

	DrawWidgetTooltip(Button);
}


static void DrawToggleButton(GS::ToggleButton& Button, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	// this seems to do fill-width but it breaks sameline-rows of buttons?
	ImVec2 ButtonSize(-1.0f, 0.0f);
	//ImVec2 ButtonSize(0.0f, 0.0f);
	bool bCurChecked = Button.GetChecked();
	if (bCurChecked) {
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0.2f, 0.8f, 0.4f, 1.0f });
	}

	if (ImGui::Button(Button.GetLabel().c_str(), ButtonSize)) {
		ActionList.RunActions.push_back(
			[&Button, bCurChecked]() { Button.SetChecked(!bCurChecked); }
		);
	}

	if (bCurChecked)
		ImGui::PopStyleColor(1);

	DrawWidgetTooltip(Button);
}


static void DrawToggleButtonSet(GS::ToggleButtonSet& ToggleSet, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	const bool bHideLabel = ToggleSet.GetBehaviorInfo().HideLabel;

	std::string set_label = ToggleSet.GetLabel();
	if (!bHideLabel) {
		TryPushLeftAlignedWidgetLabel(set_label, DrawState);
		DrawWidgetTooltip(ToggleSet);		// label-level tooltip — attaches to the label text
	}

	const int N = ToggleSet.GetNumToggles();

	// When label is hidden, stretch buttons across the full row width.
	ImVec2 ButtonSize(0.0f, 0.0f);
	if (bHideLabel && N > 0) {
		float spacing = ImGui::GetStyle().ItemSpacing.x;
		float avail_w = ImGui::GetContentRegionAvail().x;
		ButtonSize.x = (avail_w - spacing * (N - 1)) / (float)N;
	}

	// When buttons are natural-sized, allow wrapping to additional lines if the row overflows.
	const bool bWrapButtons = (ButtonSize.x == 0.0f);
	const float ItemSpacingX = ImGui::GetStyle().ItemSpacing.x;
	const float FramePaddingX = ImGui::GetStyle().FramePadding.x;
	const float WrapAvailW = bWrapButtons ? ImGui::GetContentRegionAvail().x : 0.0f;
	float row_used = 0.0f;

	for (int n = 0; n < N; n++)
	{
		const bool bIsChecked = ToggleSet.GetChecked(n);
		const bool bItemEnabled = ToggleSet.GetItemEnabled(n);

		const std::string& item_label = ToggleSet.GetItemLabel(n);
		float btn_w = ImGui::CalcTextSize(item_label.c_str(), nullptr, true).x + FramePaddingX * 2.0f;

		if (n > 0) {
			if (bWrapButtons) {
				float prospective = row_used + ItemSpacingX + btn_w;
				if (prospective <= WrapAvailW) {
					ImGui::SameLine();
					row_used = prospective;
				} else {
					row_used = btn_w;	// wrap: ImGui starts a new line at cell's left edge
				}
			} else {
				ImGui::SameLine();
			}
		} else {
			row_used = btn_w;
		}

		if (!bItemEnabled)
			ImGui::BeginDisabled();
		if (bIsChecked)
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0.2f, 0.8f, 0.4f, 1.0f });

		if (ImGui::Button(item_label.c_str(), ButtonSize)) {
			ActionList.RunActions.push_back(
				[&ToggleSet, n, bIsChecked]() { ToggleSet.SetChecked(n, !bIsChecked); }
			);
		}

		if (bIsChecked)
			ImGui::PopStyleColor(1);
		if (!bItemEnabled)
			ImGui::EndDisabled();

		const std::string& item_tooltip = ToggleSet.GetItemTooltip(n);
		if (!item_tooltip.empty())
			ImGui::SetItemTooltip("%s", item_tooltip.c_str());
	}

	if (!bHideLabel)
		TryPopLeftAlignedWidgetLabel();
}


static void DrawRealTextEntry(GS::RealTextEntry& TextEntry, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	std::string slider_label = TextEntry.GetLabel();
	TryPushLeftAlignedWidgetLabel(slider_label, DrawState);
	DrawWidgetTooltip(TextEntry);		// if we do it here, only the label has the tooltip

	float value = (float)TextEntry.GetValue();
	GS::Vector2d SliderRange = TextEntry.GetClampRange();
	const char* formatString = "%.8f";
	float Step = 0.0f; float StepFast = 0.0f;

	if (ImGui::InputFloat(slider_label.c_str(), &value, Step, StepFast, formatString,
		ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_ParseEmptyRefVal))
	{
		ActionList.RunActions.push_back(
			[&TextEntry, value]() { TextEntry.SetValue(value); }
		);
	}

	TryPopLeftAlignedWidgetLabel();
}


static void DrawIntTextEntry(GS::IntTextEntry& TextEntry, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	std::string slider_label = TextEntry.GetLabel();
	TryPushLeftAlignedWidgetLabel(slider_label, DrawState);
	DrawWidgetTooltip(TextEntry);		// if we do it here, only the label has the tooltip

	int value = TextEntry.GetValue();
	GS::Vector2i ClampRange = TextEntry.GetClampRange();
	int Step = 0; int StepFast = 0;

	if (ImGui::InputInt(slider_label.c_str(), &value, Step, StepFast, 
		ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_ParseEmptyRefVal))
	{
		ActionList.RunActions.push_back(
			[&TextEntry, value]() { TextEntry.SetValue(value); }
		);
	}

	TryPopLeftAlignedWidgetLabel();
}


static void DrawTextEntry(GS::TextEntry& TextEntry, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	std::string slider_label = TextEntry.GetLabel();
	const bool bHideLabel = TextEntry.GetBehaviorInfo().HideLabel;
	if (!bHideLabel) {
		TryPushLeftAlignedWidgetLabel(slider_label, DrawState);
		DrawWidgetTooltip(TextEntry);		// if we do it here, only the label has the tooltip
	} else {
		// Suppress the inline ImGui label that would otherwise appear next to the widget.
		slider_label = "##" + slider_label;
	}

	std::string text = TextEntry.GetValue();

	char textBuf[1024];
	snprintf(textBuf, 1023, "%s", text.c_str());

	if (TextEntry.GetIsMultiLine())
	{
		ImGui::InputTextMultiline(slider_label.c_str(), textBuf, 1023,
			ImVec2(-1, ImGui::GetTextLineHeight() * 4.5),
			ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	}
	else
	{
		ImGui::InputText(slider_label.c_str(), textBuf, 1023,
			ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	}
	if (ImGui::IsItemDeactivatedAfterEdit())
	{
		std::string newText(textBuf);
		ActionList.RunActions.push_back(
			[&TextEntry, newText]() { TextEntry.SetValue(newText); }
		);
	}

	if (!bHideLabel) {
		TryPopLeftAlignedWidgetLabel();
	}
}


// PromptEntry: multi-line text entry that renders as a compact preview frame in the
// panel; clicking it pops up a roomy InputTextMultiline editor. Enter commits, Ctrl+Enter
// inserts a newline, Esc cancels, click-outside also commits. Used for free-form prompts
// that would otherwise balloon a side panel.
static void DrawPromptEntry(GS::PromptEntry& PromptEntry, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	std::string slider_label = PromptEntry.GetLabel();
	const bool bHideLabel = PromptEntry.GetBehaviorInfo().HideLabel;
	if (!bHideLabel) {
		TryPushLeftAlignedWidgetLabel(slider_label, DrawState);
		DrawWidgetTooltip(PromptEntry);		// if we do it here, only the label has the tooltip
	} else {
		// Suppress the inline ImGui label that would otherwise appear next to the widget.
		slider_label = "##" + slider_label;
	}

	std::string text = PromptEntry.GetValue();

	char textBuf[1024];
	snprintf(textBuf, 1023, "%s", text.c_str());

	const ImGuiStyle& Style = ImGui::GetStyle();
	const float LineH = ImGui::GetTextLineHeight();
	const ImVec2& Pad = Style.FramePadding;
	const int PreviewLines = 3;
	const float Avail = std::max(1.0f, ImGui::GetContentRegionAvail().x);
	const ImVec2 PreviewSize(Avail, LineH * PreviewLines + Pad.y * 2.0f);
	const float WrapW = std::max(1.0f, PreviewSize.x - Pad.x * 2.0f);

	ImGui::PushID(slider_label.c_str());

	// Preview: invisible button drives clicks/hover; we paint the frame and text manually.
	const ImVec2 P0 = ImGui::GetCursorScreenPos();
	const bool bClicked = ImGui::InvisibleButton("##preview", PreviewSize);
	const bool bHovered = ImGui::IsItemHovered();
	const ImVec2 P1(P0.x + PreviewSize.x, P0.y + PreviewSize.y);

	ImDrawList* DL = ImGui::GetWindowDrawList();
	const ImU32 BgCol = ImGui::GetColorU32(bHovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg);
	DL->AddRectFilled(P0, P1, BgCol, Style.FrameRounding);
	DL->AddRect(P0, P1, ImGui::GetColorU32(ImGuiCol_Border), Style.FrameRounding);
	DL->PushClipRect(P0, P1, true);
	DL->AddText(nullptr, 0.0f, ImVec2(P0.x + Pad.x, P0.y + Pad.y),
		ImGui::GetColorU32(ImGuiCol_Text), textBuf, nullptr, WrapW);
	DL->PopClipRect();

	// Persistent edit-buffer state. Only one popup is ever active at a time across all
	// PromptEntry widgets, so a single static buffer is sufficient. Seeded on click.
	static char PopupBuf[2048] = "";
	static bool bShouldFocusPopup = false;

	if (bClicked) {
		snprintf(PopupBuf, sizeof(PopupBuf), "%s", textBuf);
		bShouldFocusPopup = true;
		ImGui::OpenPopup("##edit_popup");
	}

	if (ImGui::BeginPopup("##edit_popup")) {
		if (bShouldFocusPopup) {
			ImGui::SetKeyboardFocusHere();
		}
		const ImVec2 EditSize(std::max(Avail * 3.0f, 960.0f), LineH * 8 + Pad.y * 2.0f);
		// EnterReturnsTrue + CtrlEnterForNewLine: plain Enter submits/closes,
		// Ctrl+Enter inserts a newline. Wrap long lines inside the editor too.
		// Note: AutoSelectAll is intentionally not set here - ImGui silently ignores
		// it on multiline inputs (gated on !is_multiline in InputTextEx). We invoke
		// SelectAll manually below once the input's state machine is initialized.
		const bool bSubmit = ImGui::InputTextMultiline("##edit", PopupBuf, sizeof(PopupBuf),
			EditSize,
			ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CtrlEnterForNewLine
			| ImGuiInputTextFlags_NoHorizontalScroll);

		// Pre-select the existing prompt so a paste replaces rather than appends. We
		// can't use ImGuiInputTextFlags_AutoSelectAll (see above), and the input's
		// ImGuiInputTextState may not exist on the same frame as SetKeyboardFocusHere
		// since the focus arrives via the nav-tabbing path. Retry across frames until
		// the input becomes active, which is the frame its TextA buffer is populated.
		// Note: ImGui::GetInputTextState() is an inline that dereferences GImGui, but
		// the global GImGui isn't exported from the ImGui DLL — go through the
		// exported GetCurrentContext() and read InputTextState off the context directly.
		if (bShouldFocusPopup) {
			ImGuiContext* ctx = ImGui::GetCurrentContext();
			const ImGuiID itemID = ImGui::GetItemID();
			ImGuiInputTextState* state = (ctx && itemID != 0 && ctx->InputTextState.ID == itemID)
				? &ctx->InputTextState : nullptr;
			if (state) {
				state->SelectAll();
				state->CursorFollow = true;
				bShouldFocusPopup = false;
			}
		}
		// Escape cancels: ImGui auto-closes popups on Escape (which also deactivates the
		// input on the same frame). Detect it and skip the deactivation-commit so the prior
		// value survives. IsItemDeactivatedAfterEdit alone would otherwise treat the Escape
		// close as any other focus loss and write the buffer back.
		const bool bCancel = ImGui::IsKeyPressed(ImGuiKey_Escape, /*repeat=*/false);
		if (!bCancel && (bSubmit || ImGui::IsItemDeactivatedAfterEdit())) {
			std::string newText(PopupBuf);
			ActionList.RunActions.push_back(
				[&PromptEntry, newText]() { PromptEntry.SetValue(newText); }
			);
		}
		if (bSubmit || bCancel) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::TextDisabled("Enter or Click to commit  -  Ctrl+Enter for newline  -  Esc to cancel");
		ImGui::EndPopup();
	}

	ImGui::PopID();

	if (!bHideLabel) {
		TryPopLeftAlignedWidgetLabel();
	}
}



static void DrawTextView(GS::TextView& TextView, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	std::string slider_label = TextView.GetLabel();

	bool bHideLabel = TextView.GetBehaviorInfo().HideLabel;
	if (!bHideLabel) {
		TryPushLeftAlignedWidgetLabel(slider_label, DrawState);
		DrawWidgetTooltip(TextView);		// if we do it here, only the label has the tooltip
	}

	std::string text = TextView.GetValue();

	char textBuf[1024];
	snprintf(textBuf, 1023, "%s", text.c_str());

	if (TextView.GetIsMultiLine())
	{
		ImGui::InputTextMultiline(slider_label.c_str(), textBuf, 1023,
			ImVec2(-1, ImGui::GetTextLineHeight() * 4.5),
			ImGuiInputTextFlags_ReadOnly);
	}
	else
	{
		ImGui::Text(textBuf);
	}

	if (bHideLabel) {
		DrawWidgetTooltip(TextView);		// tooltip is on entire text if we hid label
	} else {
		TryPopLeftAlignedWidgetLabel();
	}
}



static bool IsWidgetVisible(GS::Widget& Widget)
{
	if (Widget.GetIsVisible() == false)
		return false;
	if (Widget.GetBehaviorInfo().HideIfDisabled == 1 && Widget.GetIsEnabled() == false)
		return false;
	return true;
}


// Generic CustomWidget driver: keyboard-capture / Escape plumbing common to all
// modal-ish CustomWidgets, then hand off to the subclass's DrawImmediate(). Any
// CustomWidget that overrides WantsHandleEscape() to return true gets:
//   - ImGui::SetNextFrameWantCaptureKeyboard each tick → ImGuiWidgetView::Initialize
//     forwards WantCaptureKeyboard to UGSInputHandler::ExternalTextCaptureActive,
//     short-circuiting the GS-side global hotkey subsystem so its Escape binding
//     (exit-tool, etc.) doesn't fire while this dialog is up.
//   - The companion ImGui plugin patch in ImGuiInputHandler.cpp (Escape→PIE-stop
//     pass-through disabled) ensures Escape reaches ImGui's input state, so the
//     IsKeyPressed check below actually fires.
// If multiple visible CustomWidgets opt in on the same frame (e.g. the SAM3
// weights-download dialog over the open Stamp Browser), only the first one
// processed handles Escape — top-level draw order decides priority. The static
// frame-keyed gate below is enough because ImGui frame counts are monotonic
// and unique per UImGuiWidgetView pass.
static void DrawCustomWidget(GS::CustomWidget& Widget, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	if (Widget.WantsHandleEscape()) {
		// Always re-assert keyboard capture, even after the first dedupe winner has
		// claimed Escape this frame — every opt-in widget still wants the GS-side
		// hotkey subsystem short-circuited while it's up.
		ImGui::SetNextFrameWantCaptureKeyboard(true);

		static int s_LastEscapeHandledFrame = -1;
		const int FrameNow = ImGui::GetFrameCount();
		if (s_LastEscapeHandledFrame != FrameNow
			&& ImGui::IsKeyPressed(ImGuiKey_Escape, /*repeat=*/false))
		{
			s_LastEscapeHandledFrame = FrameNow;
			Widget.HandleEscape();
		}
	}

	Widget.DrawImmediate(GS::EWidgetBackend::ImGui);
}


static void DrawWidget(GS::Widget& Widget, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	bool bIsEnabled = Widget.GetIsEnabled();
	if (!bIsEnabled)
		ImGui::BeginDisabled();

	switch (Widget.GetWidgetTypeInfo().WidgetType) {
		case GS::EWidgetType::Checkbox:
			DrawCheckBox(static_cast<GS::Checkbox&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::RealSlider:
			DrawRealSlider(static_cast<GS::RealSlider&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::IntSlider:
			DrawIntSlider(static_cast<GS::IntSlider&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::ColorPicker:
			DrawColorPicker(static_cast<GS::ColorPicker&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::RealTextEntry:
			DrawRealTextEntry(static_cast<GS::RealTextEntry&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::IntTextEntry:
			DrawIntTextEntry(static_cast<GS::IntTextEntry&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::TextEntry:
			DrawTextEntry(static_cast<GS::TextEntry&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::PromptEntry:
			DrawPromptEntry(static_cast<GS::PromptEntry&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::TextView:
			DrawTextView(static_cast<GS::TextView&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::EnumComboSelector:
			DrawEnumComboSelector(static_cast<GS::EnumComboSelector&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::EnumButtonSet:
			DrawEnumButtonSet(static_cast<GS::EnumButtonSet&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::ActionButton:
			DrawActionButton(static_cast<GS::ActionButton&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::ToggleButton:
			DrawToggleButton(static_cast<GS::ToggleButton&>(Widget), ActionList, DrawState);
			break;
		case GS::EWidgetType::ToggleButtonSet:
			DrawToggleButtonSet(static_cast<GS::ToggleButtonSet&>(Widget), ActionList, DrawState);
			break;

		case GS::EWidgetType::Spacer:
		{
			GS::Spacer& SpacerWidget = static_cast<GS::Spacer&>(Widget);
			ImGui::Dummy(ImVec2(0.0f, ImGui::GetTextLineHeight() * SpacerWidget.GetHeightInLines()));
			break;
		}

		case GS::EWidgetType::Separator:
			ImGui::Separator();
			break;

		case GS::EWidgetType::CustomWidget:
			DrawCustomWidget(static_cast<GS::CustomWidget&>(Widget), ActionList, DrawState);
			break;

		default:
			UE_LOG(LogTemp, Warning, TEXT("[DrawWidget] - unknown widget type %d"), Widget.GetWidgetTypeInfo().WidgetType);
			break;
	}

	if (!bIsEnabled)
		ImGui::EndDisabled();
}


static void DrawWidgetRow(const std::vector<GS::WidgetPtr>& RowWidgets, UIActionList& ActionList, const DrawWidgetState& DrawState)
{
	if (RowWidgets.size() == 1) {
		if (RowWidgets[0] && RowWidgets[0]->DetermineIsVisible())
			DrawWidget(*RowWidgets[0], ActionList, DrawState);
		return;
	}

	int NumVisibleCols = 0;
	for (GS::WidgetPtr ptr : RowWidgets) {
		if (ptr && ptr->DetermineIsVisible())
			NumVisibleCols++;
	}
	if (NumVisibleCols == 0)
		return;

	ImGuiWindowName table_name("row_table", RowWidgets[0].get(), "row_table_temp");

	//ImGuiTableFlags table_flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_BordersOuter;
	ImGuiTableFlags table_flags = ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoBordersInBody;
	ImGui::BeginTable(table_name, NumVisibleCols, table_flags);
	ImGui::TableNextRow();

	for (GS::WidgetPtr ptr : RowWidgets) {
		if (ptr && ptr->DetermineIsVisible()) {
			ImGui::TableNextColumn();
			//ImGui::SetNextItemWidth(-1);
			DrawWidget(*ptr, ActionList, DrawState);
		}
	}

	ImGui::EndTable();
}



static float CalcLabelWidth(GS::Widget& Widget)
{
	std::string label_string;
	switch (Widget.GetWidgetTypeInfo().WidgetType) {
	case GS::EWidgetType::Checkbox:
		label_string = static_cast<GS::Checkbox&>(Widget).GetLabel(); break;
		break;
	case GS::EWidgetType::RealSlider:
		label_string = static_cast<GS::RealSlider&>(Widget).GetLabel(); break;
	case GS::EWidgetType::IntSlider:
		label_string = static_cast<GS::IntSlider&>(Widget).GetLabel(); break;
	case GS::EWidgetType::ColorPicker:
		label_string = static_cast<GS::ColorPicker&>(Widget).GetLabel(); break;
	case GS::EWidgetType::RealTextEntry:
		label_string = static_cast<GS::RealTextEntry&>(Widget).GetLabel(); break;
	case GS::EWidgetType::EnumComboSelector:
		label_string = static_cast<GS::EnumComboSelector&>(Widget).GetLabel(); break;
	case GS::EWidgetType::EnumButtonSet:
		label_string = static_cast<GS::EnumButtonSet&>(Widget).GetLabel(); break;
	case GS::EWidgetType::ActionButton:
		label_string = static_cast<GS::ActionButton&>(Widget).GetLabel(); break;
	case GS::EWidgetType::ToggleButton:
		label_string = static_cast<GS::ToggleButton&>(Widget).GetLabel(); break;
	case GS::EWidgetType::ToggleButtonSet:
		label_string = static_cast<GS::ToggleButtonSet&>(Widget).GetLabel(); break;
	}
	if (label_string.size() == 0)
		return 0;
	return ImGui::CalcTextSize(label_string.c_str()).x;
}


static float CalcItemWidth(GS::Widget& Widget, float& SeparateLabelWidth)
{
	int standard_item_height = ImGui::GetFrameHeight();

	// currently all supported widgets use label
	int label_width = CalcLabelWidth(Widget);

	int item_width = 0;
	int item_spacing = ImGui::GetStyle().ItemInnerSpacing.x;

	GS::EWidgetType WidgetType = Widget.GetWidgetTypeInfo().WidgetType;
	switch (WidgetType) {
	case GS::EWidgetType::ActionButton:
	case GS::EWidgetType::ToggleButton:
		item_spacing = 4*ImGui::GetStyle().FramePadding.x; // unclear why we need to use 4 instead of 2 here...maybe additional padding?
		SeparateLabelWidth = 0;
		break;
	case GS::EWidgetType::Checkbox:
		item_width = standard_item_height; 
		SeparateLabelWidth = label_width;
		break;
	case GS::EWidgetType::RealSlider:
	case GS::EWidgetType::IntSlider:
	case GS::EWidgetType::ColorPicker:
	case GS::EWidgetType::EnumComboSelector:
	case GS::EWidgetType::EnumButtonSet:
	case GS::EWidgetType::ToggleButtonSet:
	case GS::EWidgetType::RealTextEntry:
		item_width = 6 * standard_item_height;
		SeparateLabelWidth = label_width;
		break;
	case GS::EWidgetType::CustomWidget:
		item_width = 6 * standard_item_height; 
		SeparateLabelWidth = label_width;
		break;
	}

	return label_width + item_spacing + item_width;
}



static void SetWindowPlacement_Pre(const GS::ViewportPlacementFlags& PlacementFlags)
{
	bool bIsTopLeft = (PlacementFlags.bFixedPosition == false) ||
		(PlacementFlags.bFixedPosition == true && PlacementFlags.AnchorPosT.SquaredLength() == 0 && PlacementFlags.ViewportPosT.SquaredLength() == 0);
	if (PlacementFlags.bFixedPosition && bIsTopLeft)
	{
		const ImGuiViewport* main_viewport = ImGui::GetMainViewport();
		ImVec2 TopLeft(main_viewport->WorkPos.x, main_viewport->WorkPos.y);
		ImVec2 TopLeftCornerPos(TopLeft.x + PlacementFlags.FixedOffset.X, TopLeft.y + PlacementFlags.FixedOffset.Y);
		ImGui::SetNextWindowPos(TopLeftCornerPos, ImGuiCond_Always);
	}
}

static void SetWindowPlacement_Post(const char* WindowName, const GS::ViewportPlacementFlags& PlacementFlags, const ImVec2& WindowSize)
{
	bool bIsTopLeft = (PlacementFlags.bFixedPosition == false) ||
		(PlacementFlags.bFixedPosition == true && PlacementFlags.AnchorPosT.SquaredLength() == 0 && PlacementFlags.ViewportPosT.SquaredLength() == 0);
	if (PlacementFlags.bFixedPosition && !bIsTopLeft)
	{
		const ImGuiViewport* main_viewport = ImGui::GetMainViewport();
		ImVec2 AnchorLocation(PlacementFlags.AnchorPosT.X * WindowSize.x, PlacementFlags.AnchorPosT.Y * WindowSize.y);
		ImVec2 ViewportLocation(PlacementFlags.ViewportPosT.X * main_viewport->WorkSize.x, PlacementFlags.ViewportPosT.Y * main_viewport->WorkSize.y);
		ImVec2 CombinedPos(ViewportLocation.x - AnchorLocation.x + PlacementFlags.FixedOffset.X, ViewportLocation.y - AnchorLocation.y + PlacementFlags.FixedOffset.Y);
		ImGui::SetWindowPos(WindowName, CombinedPos, ImGuiCond_Always);
	}
}




static void DrawToolbar(
	const GS::Toolbar& Toolbar,
	const GS::ViewportPlacementFlags& PlacementFlags,
	UIActionList& ActionList)
{
	if (Toolbar.GetIsVisible() == false)
		return;

	// enumerate visible widgets
	int NumVisible = 0;
	float MaxItemWidth = 0;
	Toolbar.EnumerateWidgets([&](int Index, GS::WidgetPtr Widget) {
		if (Widget && IsWidgetVisible(*Widget)) {
			NumVisible++;
			float LabelWidth = 0;
			float ItemWidth = CalcItemWidth(*Widget, LabelWidth);
			MaxItemWidth = GS::Max(MaxItemWidth, ItemWidth);
		}
	});
	if (NumVisible == 0)
		return;

	const std::string& PanelLabel = Toolbar.GetLabel();
	ImGuiWindowName ToolbarWindowName(PanelLabel, &Toolbar, "toolbar");

	ImGuiWindowFlags WindowFlags = MakeWindowFlags(PanelLabel.empty(), false, PlacementFlags.bFixedPosition, /*bNoResize=*/true, /*bNoCollapse=*/true);
	WindowFlags |= ImGuiWindowFlags_AlwaysAutoResize;
	WindowFlags |= ImGuiWindowFlags_NoTitleBar;		// always hide title bar on toolbar?
	SetWindowPlacement_Pre(PlacementFlags);

	bool bLayoutWithTable = false;		// maybe this should be some kind of style flag on widget...
	int unit = ImGui::GetTextLineHeight();
	if (PlacementFlags.IsFixedWidth() && PlacementFlags.IsFixedHeight()) {
		int useWidth = (PlacementFlags.bAutoFitX) ? 0 : (unit * PlacementFlags.SizeRangeX.X);
		int useHeight = (PlacementFlags.bAutoFitY) ? 0 : (unit * PlacementFlags.SizeRangeY.X);
		ImGui::SetNextWindowSize(ImVec2(useWidth, useHeight));
		bLayoutWithTable = true;
	}
	else if (Toolbar.GetToolbarStyle().bEqualItemWidth) {
		// I don't think this is working properly...
		bLayoutWithTable = true;
		float RequiredWindowWidth = NumVisible*(MaxItemWidth+ImGui::GetStyle().ItemInnerSpacing.x) + 2*ImGui::GetStyle().WindowBorderSize + 2*ImGui::GetStyle().WindowPadding.x;
		ImGui::SetNextWindowSizeConstraints(ImVec2((int)RequiredWindowWidth, 0), ImVec2(FLT_MAX, FLT_MAX));
	}

	ImVec2 UseWindowPadding = (bLayoutWithTable) ? ImVec2(8, 4) : ImVec2(8, 8);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, UseWindowPadding);
	ImGui::Begin(ToolbarWindowName, nullptr, WindowFlags);
	ImGui::PopStyleVar();

	if (bLayoutWithTable)
	{
		// table layout uses fixed-width auto-sized columns
		ImGuiItemName TableName(ToolbarWindowName, "table");
		if (ImGui::BeginTable(TableName, NumVisible, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_NoBordersInBody)) {
			Toolbar.EnumerateWidgets([&](int Index, GS::WidgetPtr Widget) {
				ImGui::TableNextColumn();
				DrawWidget(*Widget, ActionList, DrawWidgetState());
			});
			ImGui::EndTable();
		}
	}
	else
	{
		int n = 0;
		Toolbar.EnumerateWidgets([&](int Index, GS::WidgetPtr Widget) {
			if (n++ > 0)
				ImGui::SameLine();
			DrawWidget(*Widget, ActionList, DrawWidgetState());
		});
	}

	ImVec2 WindowSize = ImGui::GetWindowSize();
	ImGui::End();

	SetWindowPlacement_Post(ToolbarWindowName, PlacementFlags, WindowSize);
}


static void DrawControlPanel(
	GS::ControlPanel& ControlPanel, 
	const GS::ViewportPlacementFlags& PlacementFlags,
	UIActionList& ActionList)
{
	if (ControlPanel.GetIsVisible() == false)
		return;

	const std::string& PanelLabel = ControlPanel.GetLabel();
	ImGuiWindowName PanelWindowName(PanelLabel, &ControlPanel, "panel");

	bool bAllowCollapse = ControlPanel.GetBehaviorInfo().AllowCollapse;
	ImGuiWindowFlags WindowFlags = MakeWindowFlags(PanelLabel.empty(), false, PlacementFlags.bFixedPosition, false, /*bNoCollapse=*/!bAllowCollapse);
	if (ControlPanel.HasMenuBar())
		WindowFlags |= ImGuiWindowFlags_MenuBar;

	SetWindowPlacement_Pre(PlacementFlags);


	// determine min-width of labels, widgets
	float MaxLabelWidth = 0; float MaxItemWidth = 0;
	ControlPanel.EnumerateSections([&](int SectionIndex, const std::string& sectionLabel) {
		ControlPanel.EnumerateRows(SectionIndex, [&](int RowIndex, const std::vector<GS::WidgetPtr>& Widgets) {
			for (GS::WidgetPtr ptr : Widgets) {
				if (ptr && ptr->DetermineIsVisible()) {
					float LabelWidth = 0;
					float ItemWidth = CalcItemWidth(*ptr, LabelWidth);
					MaxItemWidth = std::max(MaxItemWidth, ItemWidth);
					MaxLabelWidth = std::max(MaxLabelWidth, LabelWidth);
				}
			}
		});
	});


	int unit = (int)ImGui::GetTextLineHeight();
	if (PlacementFlags.IsFixedWidth() && PlacementFlags.IsFixedHeight())
	{
		int useWidth = (PlacementFlags.bAutoFitX) ? 0 : (unit * PlacementFlags.SizeRangeX.X);
		int useHeight = (PlacementFlags.bAutoFitY) ? 0 : (unit * PlacementFlags.SizeRangeY.X);
		ImGui::SetNextWindowSize(ImVec2(useWidth, useHeight));
	}
	else 
	{
		// not clear why, but for tool palette window, autofit doesn't work? 
		// do we need to be setting min-width for the buttons or something??
		float RequiredWindowWidth = MaxItemWidth + 2 * ImGui::GetStyle().WindowBorderSize + 2 * ImGui::GetStyle().WindowPadding.x;
		int minx = (int)FMath::Max(RequiredWindowWidth, unit * PlacementFlags.SizeRangeX.X);
		ImGui::SetNextWindowSizeConstraints(
			ImVec2( minx, unit * PlacementFlags.SizeRangeY.X ),
			ImVec2( unit * PlacementFlags.SizeRangeX.Y, unit * PlacementFlags.SizeRangeY.Y ) );

		if (PlacementFlags.bAutoFitX && PlacementFlags.bAutoFitY) {
			WindowFlags |= ImGuiWindowFlags_AlwaysAutoResize;
		}
		else {
			// should we always be setting size?? have to disallow this if we want windows to be resizable...
			int UseSizeX = (PlacementFlags.bAutoFitX) ? 0 : PlacementFlags.SizeRangeX.X;
			int UseSizeY = (PlacementFlags.bAutoFitY) ? 0 : PlacementFlags.SizeRangeY.X;
			ImGui::SetNextWindowSize(ImVec2(UseSizeX, UseSizeY));
		}

		// One-shot resize override: forces window width down to intrinsic content
		// when AlwaysAutoResize would otherwise refuse to shrink (fill-width child
		// widgets cause CursorMaxPos to track the current window size, leaving
		// nothing to drive shrink). Height left at 0 → ImGui still auto-fits Y.
		if (ControlPanel.ConsumePendingResize())
		{
			ImGui::SetNextWindowSize(ImVec2((float)minx, 0.0f), ImGuiCond_Always);
		}
	}


	bool bOpen = true;
	bool* pOpen = ControlPanel.GetShowCloseButton() ? &bOpen : nullptr;
	ImGui::Begin(PanelWindowName, pOpen, WindowFlags);

	if (ControlPanel.HasMenuBar() && ImGui::BeginMenuBar())
	{
		ControlPanel.DrawMenuBar();
		ImGui::EndMenuBar();
	}

	ControlPanel.EnumerateSections([&](int SectionIndex, const std::string& sectionLabel)
	{
		// count visible rows
		int NumVisible = 0;
		ControlPanel.EnumerateRows(SectionIndex, [&](int RowIndex, const std::vector<GS::WidgetPtr>& Widgets) {
			for (GS::WidgetPtr ptr : Widgets) {
				if (ptr && ptr->DetermineIsVisible())
					NumVisible++;
			}
		});
		if (NumVisible == 0)		// skip if nothing visible
			return;

		ImGui::BeginGroup();
		if ( sectionLabel.length() > 0 )
			ImGui::SeparatorText(sectionLabel.c_str());

		DrawWidgetState DrawState;
		DrawState.bLabelsOnLeft = true;
		//DrawState.LeftLabelFixedWidth = ImGui::GetFontSize() * 6;		// TODO this should not be hardcoded...configurable somehow??
		//DrawState.LeftLabelFixedWidth = ImGui::CalcTextSize("mmm mmm mmm").x;
		DrawState.LeftLabelFixedWidth = MaxLabelWidth;

		ControlPanel.EnumerateRows(SectionIndex, [&](int RowIndex, const std::vector<GS::WidgetPtr>& RowWidgets) {
			DrawWidgetRow(RowWidgets, ActionList, DrawState);
		});

		ImGui::EndGroup();
	});


	//ImGui::Spacing();
	//if (ImGui::BeginMenu("Advanced"))
	//{
	//	ImGui::MenuItem("Reset to Defaults", nullptr, nullptr);
	//	ImGui::EndMenu();
	//}

	ImVec2 WindowSize = ImGui::GetWindowSize();

	bool bShowMenuBarContent = ControlPanel.GetEnableAdvancedToggle() || ControlPanel.IsTitleBarMenuEnabled() || ControlPanel.HasTitleBarTabs();
	if (bShowMenuBarContent)
	{
		ImGuiExt::ExtImRect titleBarRect = ImGuiExt::GetCurrentWindowTitleBarRect();
		ImGui::PushClipRect(titleBarRect.Min, titleBarRect.Max, false);
		float RectWidth = titleBarRect.Max.x - titleBarRect.Min.x;

		if (ControlPanel.HasTitleBarTabs())
		{
			const std::vector<std::string>& TabLabels = ControlPanel.GetTitleBarTabs();
			int ActiveIdx = ControlPanel.GetActiveTitleBarTab();
			ImDrawList* DrawList = ImGui::GetWindowDrawList();
			ImU32 BorderColor = ImGui::GetColorU32(ImGuiCol_WindowBg);
			const float BorderThickness = 2.0f;
			float TabCursorX = 24.0f;		// leave room for collapse arrow
			ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
			for (int i = 0; i < (int)TabLabels.size(); ++i)
			{
				ImGui::SetCursorPos(ImVec2(TabCursorX, 0.0f));
				bool bActive = (i == ActiveIdx);
				ImGui::PushStyleColor(ImGuiCol_Button,        bActive ? ImVec4(0.20f, 0.45f, 0.80f, 1.0f) : ImVec4(0.30f, 0.30f, 0.30f, 1.0f));
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, bActive ? ImVec4(0.30f, 0.55f, 0.90f, 1.0f) : ImVec4(0.40f, 0.40f, 0.40f, 1.0f));
				ImGui::PushStyleColor(ImGuiCol_ButtonActive,  bActive ? ImVec4(0.15f, 0.40f, 0.75f, 1.0f) : ImVec4(0.35f, 0.35f, 0.35f, 1.0f));
				ImGui::PushID(i);
				bool bClicked = ImGui::Button(TabLabels[i].c_str());
				ImGui::PopID();
				ImVec2 MinPos = ImGui::GetItemRectMin();
				ImVec2 MaxPos = ImGui::GetItemRectMax();
				ImGui::PopStyleColor(3);

				// Active tab only: draw a 3-sided border (left/top/right) in the
				// content-area background color so the tab visually "opens" downward
				// into the panel content below.
				if (bActive)
				{
					DrawList->AddLine(ImVec2(MinPos.x, MaxPos.y), ImVec2(MinPos.x, MinPos.y), BorderColor, BorderThickness);
					DrawList->AddLine(ImVec2(MinPos.x, MinPos.y), ImVec2(MaxPos.x, MinPos.y), BorderColor, BorderThickness);
					DrawList->AddLine(ImVec2(MaxPos.x, MinPos.y), ImVec2(MaxPos.x, MaxPos.y), BorderColor, BorderThickness);
				}

				if (bClicked && i != ActiveIdx) {
					ControlPanel.SetActiveTitleBarTab(i);
					ControlPanel.NotifyTitleBarTabChanged(i);
				}
				TabCursorX += (MaxPos.x - MinPos.x) + 4.0f;
			}
			ImGui::PopStyleVar();
		}

		if (ControlPanel.GetEnableAdvancedToggle())
		{
			ImVec2 buttonPos = ImVec2(RectWidth - 50.0f, 0.0f);
			ImGui::SetCursorPos(buttonPos);
			bool bShowingAdvanced = ControlPanel.GetAdvancedToggleState();
			const char* UseLabel = (bShowingAdvanced) ? "-" : "+";
			ImGui::PushStyleColor(ImGuiCol_Button, bShowingAdvanced ? ImVec4(0.2f, 0.7f, 0.2f, 1.0f) : ImVec4(0.5f, 0.5f, 0.5f, 1.0f));
			if (ImGui::Button(UseLabel)) {
				ControlPanel.SetAdvancedToggleState(!bShowingAdvanced);
			}
			ImGui::PopStyleColor();
			ImGui::SetItemTooltip("Show Advanced Options");
		}

		if (ControlPanel.IsTitleBarMenuEnabled())
		{
			const GS::SimpleMenuSource* Menu = ControlPanel.GetTitleBarMenu();
			if (Menu != nullptr && Menu->NumItems() > 0)
			{
				ImVec2 buttonPos = ImVec2(RectWidth - 100.0f, 0.0f);
				ImGui::SetCursorPos(buttonPos);
				if (ImGui::Button("m")) {
					ImGui::OpenPopup("TitleBarMenu");
				}
				if (ImGui::BeginPopup("TitleBarMenu"))
				{
					for (auto& item : Menu->GetItems())
					{
						if (ImGui::MenuItem(item.Label.c_str())) {
							item.Action();
						}
					}
					ImGui::EndPopup();
				}
			}
		}

		ImGui::PopClipRect();
	}

	ImGui::End();

	if (ControlPanel.GetShowCloseButton() && bOpen == false)
		ControlPanel.SetIsVisible(false);

	SetWindowPlacement_Post(PanelWindowName, PlacementFlags, WindowSize);
}



static void DrawHotkeyReference(
	GS::HotkeyReference& HotkeyRef,
	const GS::ViewportPlacementFlags& PlacementFlags,
	UIActionList& ActionList)
{
	if (HotkeyRef.GetIsVisible() == false)
		return;

	const std::string& WindowLabel = HotkeyRef.GetLabel();
	ImGuiWindowName PanelWindowName(WindowLabel, &HotkeyRef, "hotkeys");

	bool bAllowCollapse = HotkeyRef.GetBehaviorInfo().AllowCollapse;
	ImGuiWindowFlags WindowFlags = MakeWindowFlags(WindowLabel.empty(), false, PlacementFlags.bFixedPosition, false, /*bNoCollapse=*/!bAllowCollapse);

	SetWindowPlacement_Pre(PlacementFlags);

	float MaxLabelWidth = ImGui::GetFontSize() * 7;
	float MaxItemWidth = ImGui::GetFontSize() * 25;

	ImGui::SetNextWindowSizeConstraints(ImVec2(MaxLabelWidth+MaxItemWidth, 400), ImVec2(MaxLabelWidth+MaxItemWidth, 9999));
	ImGui::Begin(PanelWindowName, nullptr, WindowFlags);

	DrawWidgetState DrawState;
	DrawState.bLabelsOnLeft = true;
	//DrawState.LeftLabelFixedWidth = ImGui::GetFontSize() * 6;		// TODO this should not be hardcoded...configurable somehow??
	//DrawState.LeftLabelFixedWidth = ImGui::CalcTextSize("mmm mmm mmm").x;
	DrawState.LeftLabelFixedWidth = MaxLabelWidth;

//	ImGuiWindowName table_name("row_table", &HotkeyRef, "row_table_temp");

	char keysbuf[128];
	ImGuiTableFlags table_flags = ImGuiTableFlags_BordersInner;
	static int table_counter = 0;
	auto begin_table = [&](const char* section_name) {
		if (ImGui::BeginTable(section_name, 2, table_flags)) {
			ImGui::TableSetupColumn("Shortcut", ImGuiTableColumnFlags_WidthFixed, MaxLabelWidth);
			ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			return true;
		}
		return false;
	};
	auto end_table = [&]() {
		ImGui::EndTable();
	};

	if (begin_table("header_section"))
	{
		//ImGui::TableHeadersRow();

		int ScopeCount = 0;
		auto ScopeFunc = [&](const std::string& scopeLabel)
			{
				end_table();
				if (ScopeCount++ > 0)
					ImGui::Dummy(ImVec2(0.0f, 30.0f));

				snprintf(keysbuf, 127, "%s Shortcuts", scopeLabel.c_str());
				ImGui::PushStyleVar(ImGuiStyleVar_SeparatorTextBorderSize, 30);
				//ImGui::GetStyle().SeparatorTextAlign = ;
				ImGui::SeparatorText(keysbuf);
				ImGui::PopStyleVar();
				begin_table(scopeLabel.c_str());
			};
		auto GroupFunc = [&](const std::string& groupLabel)
			{
				end_table();
				snprintf(keysbuf, 127, "%s", groupLabel.c_str());
				ImGui::PushStyleVar(ImGuiStyleVar_SeparatorTextAlign, ImVec2(0.5f, 0.5f));
				ImGui::PushStyleVar(ImGuiStyleVar_SeparatorTextBorderSize, 0);
				ImGui::SeparatorText(keysbuf);
				ImGui::PopStyleVar(2);
				begin_table(groupLabel.c_str());
			};

		HotkeyRef.EnumerateHotkeys(ScopeFunc, GroupFunc,
			[&](const GS::HotkeyDescription& HotkeyDesc)
			{
				int NumKeys = HotkeyDesc.NumKeys();
				ImGui::TableNextRow();

				ImGui::TableNextColumn();

				char* bufptr = keysbuf;
				int num = HotkeyDesc.KeyOption[0].AppendText(bufptr);
				ImGui::Text(keysbuf);

				ImGui::TableNextColumn();

				ImGui::PushTextWrapPos(MaxItemWidth);
				ImGui::Text(HotkeyDesc.Description.c_str());
				ImGui::PopTextWrapPos();
			});

		end_table();
	}

	ImGui::End();

	ImVec2 WindowSize = ImGui::GetWindowSize();
	SetWindowPlacement_Post(PanelWindowName, PlacementFlags, WindowSize);
}





void DrawMenuItems(const FGSMenuItem& Item) 
{
	if (Item.SubItems.Num() > 0) {
		if (ImGui::BeginMenu(TCHAR_TO_UTF8(*Item.Name)))
		{
			for (const FGSMenuItem& SubItem : Item.SubItems)
				DrawMenuItems(SubItem);
			ImGui::EndMenu();
		}
	}
	else {
		bool bEnabled = (!!Item.IsEnabled) ? Item.IsEnabled() : true;
		if (!bEnabled)
			ImGui::BeginDisabled();
		if (ImGui::MenuItem(TCHAR_TO_UTF8(*Item.Name), nullptr, nullptr)) {
			if (!!Item.Action)
				Item.Action();
		}
		if (Item.Tooltip.IsEmptyOrWhitespace() == false) {
			ImGui::SetItemTooltip(TCHAR_TO_ANSI(*Item.Tooltip.ToString()));
		}
		if (!bEnabled)
			ImGui::EndDisabled();
	}

};


namespace local
{
	static int disabled_depth = 0;

	// Toggled from Debug > View Mode > Show FPS; when set, an FPS readout is drawn
	// just to the left of the Debug menu in the main menu bar.
	static bool bShowFPSInMenuBar = false;

	static void PushDisabled()
	{
		if (disabled_depth == 0)
			ImGui::BeginDisabled();
		disabled_depth++;
	}

	static void TryPopDisabled()
	{
		if (disabled_depth == 0)
			return;
		disabled_depth--;
		if (disabled_depth == 0)
			ImGui::EndDisabled();
	}

} // end namespace local



// Fullscreen dimming scrim drawn behind a modal ControlPanel. The window covers the whole
// viewport and, because it's an ordinary (non-passthrough) ImGui window, captures all mouse
// input over its area — so nothing behind the modal dialog is clickable. Submitting it here
// only creates/sizes it; OnDrawUI fixes its z-order at the end of the frame so it lands
// directly beneath the dialog and above every other window.
static const char* GModalScrimWindowName = "##GSModalScrim";

static void DrawModalScrim()
{
	const ImGuiViewport* Viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(Viewport->Pos);
	ImGui::SetNextWindowSize(Viewport->Size);

	// Pure input-blocking backdrop: no decoration, no nav, no auto-focus. NoBringToFrontOnFocus
	// is essential — clicking the scrim must not raise it over the dialog, since OnDrawUI owns
	// its ordering explicitly each frame.
	const ImGuiWindowFlags Flags =
		ImGuiWindowFlags_NoDecoration |
		ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoBringToFrontOnFocus |
		ImGuiWindowFlags_NoNavInputs |
		ImGuiWindowFlags_NoNavFocus |
		ImGuiWindowFlags_NoFocusOnAppearing;

	// Darkening scrim. Not ImGuiCol_ModalWindowDimBg — under the app's dark theme that color
	// is a light grey that washes the background out rather than dimming it. A plain black at
	// ~45% reads as the conventional "modal backdrop"; bump the alpha to taste.
	const ImVec4 DimColor(0.0f, 0.0f, 0.0f, 0.45f);

	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
	ImGui::PushStyleColor(ImGuiCol_WindowBg, DimColor);

	ImGui::Begin(GModalScrimWindowName, nullptr, Flags);
	ImGui::End();

	ImGui::PopStyleColor(1);
	ImGui::PopStyleVar(3);
}


void UImGuiWidgetView::OnDrawUI()
{
	UGSToolUISubsystem* ToolSubsystem = UGSToolUISubsystem::Get();
	if (!ToolSubsystem)
		return;

	UIActionList ActionList;

	//ImGui::PushFont(StandardFont);

	// Find a visible modal top-level panel (e.g. API Keys, Weights Manager). If one is up, draw
	// the dimming scrim now; its z-order is forced at the end of the frame so it sits directly
	// beneath the dialog and over everything else. Last visible modal wins — it's drawn front-most.
	GS::ControlPanel* ModalPanel = nullptr;
	ToolSubsystem->EnumerateTopLevelWidgets([&](GS::TopLevelWidgetPtr TopLevelWidgetPtr)
	{
		GS::WidgetPtr WidgetPtr = TopLevelWidgetPtr->Widget;
		if (!WidgetPtr || WidgetPtr->DetermineIsVisible() == false)
			return;
		if (WidgetPtr->GetWidgetTypeInfo().WidgetType == GS::EWidgetType::ControlPanel) {
			GS::ControlPanel* Panel = static_cast<GS::ControlPanel*>(WidgetPtr.get());
			if (Panel->GetIsModal())
				ModalPanel = Panel;
		}
	});
	if (ModalPanel != nullptr)
		DrawModalScrim();

	ToolSubsystem->EnumerateTopLevelWidgets([&](GS::TopLevelWidgetPtr TopLevelWidgetPtr)
	{
		GS::ViewportPlacementFlags PlacementFlags = TopLevelWidgetPtr->Config.ViewportPlacement;

		GS::WidgetPtr WidgetPtr = TopLevelWidgetPtr->Widget;
		if (WidgetPtr->DetermineIsVisible() == false)
			return;

		GS::WidgetTypeInfo TypeInfo = WidgetPtr->GetWidgetTypeInfo();
		if (TypeInfo.WidgetType == GS::EWidgetType::ControlPanel)
			DrawControlPanel(*static_cast<GS::ControlPanel*>(WidgetPtr.get()), PlacementFlags, ActionList);
		else if (TypeInfo.WidgetType == GS::EWidgetType::Toolbar)
			DrawToolbar(*static_cast<GS::Toolbar*>(WidgetPtr.get()), PlacementFlags, ActionList);
		else if (TypeInfo.WidgetType == GS::EWidgetType::HotkeyReference)
			DrawHotkeyReference(*static_cast<GS::HotkeyReference*>(WidgetPtr.get()), PlacementFlags, ActionList);
		else
			UE_LOG(LogTemp, Warning, TEXT("[UImGuiWidgetView] - unknown top-level widget type"));

	});

	for (auto func : ActionList.RunActions)
		func();


	if (ImGui::BeginMainMenuBar())
	{
		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("New Scene", nullptr, nullptr))
				UGSSceneSubsystem::Get()->NewScene();
			if (ImGui::MenuItem("Open Scene...", nullptr, nullptr))
				UGSSceneSubsystem::Get()->LoadScene();
			if (ImGui::MenuItem("Save Scene", nullptr, nullptr))
				UGSSceneSubsystem::Get()->SaveCurrentScene();
			if (ImGui::MenuItem("Save Scene As...", nullptr, nullptr))
				UGSSceneSubsystem::Get()->SaveCurrentSceneAs();

			ImGui::Separator();

			if (ImGui::MenuItem("Import Mesh...", nullptr, nullptr))
				URuntimeToolsFrameworkSubsystem::Get()->BeginToolByName("Import Mesh");
			if (ImGui::MenuItem("Export Mesh...", nullptr, nullptr))
				URuntimeToolsFrameworkSubsystem::Get()->BeginToolByName("ExportMesh");

			ImGui::Separator();


			if (UGSSceneSubsystem::Get()->HaveActiveSceneFile() == false)
				local::PushDisabled();

			if (ImGui::MenuItem("Quick Version", nullptr, nullptr))
				UGSSceneSubsystem::Get()->SaveAsNewVersion();
			if (ImGui::MenuItem("Next Version", nullptr, nullptr))
				UGSSceneSubsystem::Get()->SwitchToVersion(false);
			if (ImGui::MenuItem("Previous Version", nullptr, nullptr))
				UGSSceneSubsystem::Get()->SwitchToVersion(true);

			local::TryPopDisabled();

			ImGui::Separator();

			if (ImGui::BeginMenu("Recent Scenes"))
			{
				TArray<FString> RecentFiles = UGSSceneSettings::GetRecentFilesList();
				for (FString FilePath : RecentFiles) {
					if (ImGui::MenuItem(TCHAR_TO_UTF8(*FilePath), nullptr, nullptr))
						UGSSceneSubsystem::Get()->LoadScene(FilePath);
				}

				ImGui::EndMenu();
			}

			
			if (ImGui::BeginMenu("Recent Meshes"))
			{
				TArray<FString> RecentFiles = UGSPersistentUEToolSettings::GetRecentMeshImportsList();
				for (FString FilePath : RecentFiles) {
					if (ImGui::MenuItem(TCHAR_TO_UTF8(*FilePath), nullptr, nullptr))
						UGSSceneSubsystem::Get()->ImportMeshFile(FilePath);
				}

				ImGui::EndMenu();
			}

			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Edit"))
		{
			if (ImGui::MenuItem("Undo", nullptr, nullptr))
				URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->Undo();
			if ( ImGui::MenuItem("Redo", nullptr, nullptr) )
				URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->Redo();
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Scene"))
		{
			if (ImGui::BeginMenu("Gizmo Frame"))
			{
				bool bIsLocal = (UGSSceneSettings::GetActiveGizmoCoordSystem() == EToolContextCoordinateSystem::Local);
				if (ImGui::MenuItem("Local", nullptr, &bIsLocal))
					UGSSceneSettings::SetActiveGizmoCoordSystem(EToolContextCoordinateSystem::Local);

				bool bIsWorld = (UGSSceneSettings::GetActiveGizmoCoordSystem() == EToolContextCoordinateSystem::World);
				if (ImGui::MenuItem("World", nullptr, &bIsWorld))
					UGSSceneSettings::SetActiveGizmoCoordSystem(EToolContextCoordinateSystem::World);

				ImGui::EndMenu();
			}

			bool bShowGizmo = UGSSceneSettings::GetShowSelectedObjectsGizmo();
			if (ImGui::MenuItem("Show Gizmo [g]", nullptr, &bShowGizmo))
				UGSSceneSettings::SetShowSelectedObjectsGizmo(bShowGizmo);

			bool bShowGrid = UGSSceneSettings::GetShowGrid();
			if (ImGui::MenuItem("Show Grid", nullptr, &bShowGrid))
				UGSSceneSettings::SetShowGrid(bShowGrid);


			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("View"))
		{
			bool bFlatShading = UGSSceneSettings::GetFlatShading();
			if (ImGui::MenuItem("Flat Shading", nullptr, &bFlatShading))
				UGSSceneSettings::SetFlatShading(bFlatShading);

			bool bWireframe = UGSSceneSettings::GetEnableWireframe();
			if (ImGui::MenuItem("Show Wireframe [w]", nullptr, &bWireframe))
				UGSSceneSettings::SetEnableWireframe(bWireframe);

			bool bShowBoundaries = UGSSceneSettings::GetShowBoundaries();
			if (ImGui::MenuItem("Show Boundaries", nullptr, &bShowBoundaries))
				UGSSceneSettings::SetShowBoundaries(bShowBoundaries);

			bool bGroupColors = (UGSSceneSettings::GetColorOverrideMode() == EGSMeshColorOverrideMode::FaceGroups);
			if (ImGui::MenuItem("Group Colors", nullptr, &bGroupColors)) {
				UGSSceneSettings::SetColorOverrideMode(
					(bGroupColors) ? EGSMeshColorOverrideMode::FaceGroups : EGSMeshColorOverrideMode::None);
			}

			ImGui::Separator();

			if (ImGui::MenuItem("Hide Selected [h]", nullptr))
				UGSSceneSubsystem::Get()->SetSelectedObjectsVisibility(false);
			ImGui::SetItemTooltip("Hide Selected Objets     [h]");
			if (ImGui::MenuItem("Show Selected", nullptr))
				UGSSceneSubsystem::Get()->SetSelectedObjectsVisibility(true);
			ImGui::SetItemTooltip("Show Selected Objets     [shift + h]");
			if (ImGui::MenuItem("Show All", nullptr))
				UGSSceneSubsystem::Get()->ShowAllObjects();
			ImGui::SetItemTooltip("Show All Objects     [ctrl + shift + h]");

			ImGui::Separator();

			bool bShortcutsViewer = UGSToolUISubsystem::Get()->IsShortcutsViewerVisible();
			if (ImGui::MenuItem("Shortcuts", nullptr, &bShortcutsViewer))
				UGSToolUISubsystem::Get()->ToggleShortcutsVisibility();

			if (ImGui::MenuItem("Toggle Show FPS", nullptr))
				GEngine->Exec(GS::GetToolsWorld(), TEXT("stat fps"));

			ImGui::EndMenu();
		}

		// add custom menus
		UGSToolUISubsystem::Get()->EnumerateMenus([&](UGSMenu* Menu) {
			if (ImGui::BeginMenu(TCHAR_TO_UTF8(*Menu->MenuName)))
			{
				for (const FGSMenuItem& Item : Menu->Items)
					DrawMenuItems(Item);

				ImGui::EndMenu();
			}
		});


		ImGui::Spacing();
		ImGui::Spacing();

		bool bHaveActiveFile, bIsModified; FString Filename, FilePath;
		UGSSceneSubsystem::Get()->GetSceneInfo(bHaveActiveFile, Filename, FilePath, bIsModified);
		//ImGui::Text("%s %s", TCHAR_TO_UTF8(*Filename), (bIsModified) ? "[*]" : "");
		//ImGui::SetItemTooltip("%s", TCHAR_TO_UTF8(*FilePath));
		ImGui::Text("%s %s", TCHAR_TO_UTF8(*FilePath), (bIsModified) ? "[*]" : "");

		// Debug menu - right-aligned
		{
			const char* DebugLabel = "Debug";
			float MenuWidth = ImGui::CalcTextSize(DebugLabel).x + ImGui::GetStyle().FramePadding.x * 2.0f;
			const float DebugMenuX = ImGui::GetWindowWidth() - MenuWidth - ImGui::GetStyle().ItemSpacing.x;

			// FPS readout, placed just left of the Debug menu (toggled via Debug > View Mode > Show FPS)
			if (local::bShowFPSInMenuBar)
			{
				const FString FPSText = FString::Printf(TEXT("%.0f FPS"), ImGui::GetIO().Framerate);
				const FTCHARToUTF8 FPSUtf8(*FPSText);
				const float FPSWidth = ImGui::CalcTextSize(FPSUtf8.Get()).x;
				ImGui::SetCursorPosX(DebugMenuX - FPSWidth - ImGui::GetStyle().ItemSpacing.x * 2.0f);
				ImGui::Text("%s", FPSUtf8.Get());
			}

			ImGui::SetCursorPosX(DebugMenuX);
			if (ImGui::BeginMenu(DebugLabel))
			{
				if (ImGui::BeginMenu("View Mode"))
				{
					if (ImGui::MenuItem("Lit"))
						GEngine->Exec(GS::GetToolsWorld(), TEXT("viewmode lit"));
					if (ImGui::MenuItem("Unlit"))
						GEngine->Exec(GS::GetToolsWorld(), TEXT("viewmode unlit"));
					if (ImGui::MenuItem("Wireframe"))
						GEngine->Exec(GS::GetToolsWorld(), TEXT("viewmode wireframe"));
					if (ImGui::MenuItem("Detail Lighting"))
						GEngine->Exec(GS::GetToolsWorld(), TEXT("viewmode lit_detaillighting"));
					if (ImGui::MenuItem("Lighting Only"))
						GEngine->Exec(GS::GetToolsWorld(), TEXT("viewmode lightingonly"));
					if (ImGui::MenuItem("BaseColor"))
						GEngine->Exec(GS::GetToolsWorld(), TEXT("viewmode basecolor"));
					if (ImGui::MenuItem("Normal"))
						GEngine->Exec(GS::GetToolsWorld(), TEXT("viewmode normal"));
					ImGui::Separator();
					if (ImGui::MenuItem("Player Collision"))
						GEngine->Exec(GS::GetToolsWorld(), TEXT("viewmode collisionpawn"));
					if (ImGui::MenuItem("Visibility Collision"))
						GEngine->Exec(GS::GetToolsWorld(), TEXT("viewmode collisionvisibility"));
					ImGui::Separator();
					ImGui::MenuItem("Show FPS", nullptr, &local::bShowFPSInMenuBar);
					ImGui::EndMenu();
				}

				if (ImGui::BeginMenu("Render Info"))
				{
					GS::DrawRenderInfo();
					ImGui::EndMenu();
				}

				// Opens the UE viewport console (same as the ` key). FakeGotoState(Typing)
				// matches a single ` press from the closed state; the console then captures
				// keyboard input for command entry.
				if (ImGui::MenuItem("Console"))
				{
					if (GEngine && GEngine->GameViewport && GEngine->GameViewport->ViewportConsole)
						GEngine->GameViewport->ViewportConsole->FakeGotoState(FName(TEXT("Typing")));
				}

				// Toggles the unit-timing overlay (Frame/Game/Draw/GPU ms). 'stat unit' is itself a toggle.
				if (ImGui::MenuItem("Show Stats"))
					GEngine->Exec(GS::GetToolsWorld(), TEXT("stat unit"));

				ImGui::Separator();

				bool bHistoryVisible = UGSToolUISubsystem::Get()->IsHistoryViewerVisible();
				if (ImGui::MenuItem("History", nullptr, &bHistoryVisible))
					UGSToolUISubsystem::Get()->ToggleHistoryVisibility();

				ImGui::EndMenu();
			}
		}

		ImGui::EndMainMenuBar();
	}

	// Force modal z-order: dialog on top, scrim immediately beneath it. Done after every window
	// (including the main menu bar) is submitted, so the ordering isn't undone later this frame.
	// The scrim then dims and blocks all other windows — main menu bar included — until the
	// dialog closes. BringWindowToDisplayFront/Behind only touch render+hit-test order, not
	// keyboard focus, so the dialog's active text field keeps its focus.
	if (ModalPanel != nullptr)
	{
		ImGuiWindowName ModalWindowName(ModalPanel->GetLabel(), ModalPanel, "panel");
		ImGuiWindow* DialogWindow = ImGui::FindWindowByName(ModalWindowName);
		ImGuiWindow* ScrimWindow = ImGui::FindWindowByName(GModalScrimWindowName);
		if (DialogWindow != nullptr && ScrimWindow != nullptr)
		{
			ImGui::BringWindowToDisplayFront(DialogWindow);
			ImGui::BringWindowToDisplayBehind(ScrimWindow, DialogWindow);
		}
	}

	//// We specify a default position/size in case there's no data in the .ini file.
	//// We only do it to make the demo applications a little more welcoming, but typically this isn't required.
	//const ImGuiViewport* main_viewport = ImGui::GetMainViewport();
	//ImGui::SetNextWindowPos(ImVec2(main_viewport->WorkPos.x + 650, main_viewport->WorkPos.y + 20), ImGuiCond_FirstUseEver);
	//ImGui::SetNextWindowSize(ImVec2(550, 680), ImGuiCond_FirstUseEver);

	//ImGui::PopFont();

	//ImGui::ShowDemoWindow();
}


