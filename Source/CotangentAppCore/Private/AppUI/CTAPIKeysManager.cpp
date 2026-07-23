// Copyright Gradientspace Corp. All Rights Reserved.
#include "AppUI/CTAPIKeysManager.h"
#include "WidgetModel/GSUIControlPanel.h"

#include "ImGuiModule.h"
#include "imgui.h"

#include "FalAISubsystem.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"


namespace
{
	// Copy SrcUtf8 into a freshly-allocated KeyBufferSize-sized buffer, null-terminated and
	// truncated if necessary. Used both at PopulateEntries() time (empty seed) and at
	// LoadCurrentValuesIntoBuffers() time (existing key prefill).
	static void InitBufferFromString(TArray<char>& Buffer, const FString& Value)
	{
		Buffer.SetNumZeroed(UCTAPIKeysManager::KeyBufferSize);
		if (Value.IsEmpty()) return;
		const FTCHARToUTF8 Utf8(*Value);
		const int Cap = UCTAPIKeysManager::KeyBufferSize - 1;
		const int Len = FMath::Min((int)Utf8.Length(), Cap);
		FMemory::Memcpy(Buffer.GetData(), Utf8.Get(), Len);
		Buffer[Len] = 0;
	}

	static FString BufferToFString(const TArray<char>& Buffer)
	{
		if (Buffer.Num() == 0 || Buffer[0] == 0)
			return FString();
		return FString(UTF8_TO_TCHAR(Buffer.GetData()));
	}
}


UCTAPIKeysManager::UCTAPIKeysManager() = default;


FString UCTAPIKeysManager::GetDefaultIniFilePath()
{
	// %LOCALAPPDATA%/Cotangent2/apikeys.ini on Windows. UserSettingsDir() is the LOCALAPPDATA
	// root (with trailing slash) and is identical in editor and packaged builds, so dev keys
	// round-trip into the shipping build automatically — no per-config special-casing.
	return FPaths::Combine(
		FPlatformProcess::UserSettingsDir(),
		TEXT("Cotangent2"),
		TEXT("apikeys.ini"));
}


void UCTAPIKeysManager::Initialize(const FString& InIniFilePath)
{
	IniFilePath = InIniFilePath;

	ControlPanel = std::make_shared<GS::ControlPanel>("API Keys");
	// Match CTWeightsManager: fixed-centered dialog, no collapse arrow, close button visible
	// so the user can dismiss without using the menu (Cancel below does the same).
	ControlPanel->SetAllowCollapse(false);
	ControlPanel->SetShowCloseButton(true);
	// Hide the title-bar menu; every action lives in the inner widget already.
	ControlPanel->SetEnableTitleBarMenu(false);
	// Behave modally: dim + block the rest of the UI while the dialog is up (the renderer
	// draws the scrim). Pairs with the Escape-to-cancel handling in the inner widget.
	ControlPanel->SetIsModal(true);

	PopulateEntries();

	InnerWidget = std::make_shared<CTAPIKeysManagerWidget>(TWeakObjectPtr<UCTAPIKeysManager>(this));
	ControlPanel->AddWidget(InnerWidget);

	// Pull persisted keys from disk and push them to their owning subsystems before any tool
	// runs. First-run (file absent) is a silent no-op — subsystems keep whatever default they
	// started with (which should be empty).
	LoadFromIniAndApply();
}


void UCTAPIKeysManager::PopulateEntries()
{
	Entries.Reset();

	// Fal.AI - currently the only row. Both adapters bind via UFalAISubsystem::Get(), which
	// stays alive for the GameInstance lifetime so the captures are safe across dialog Shows.
	{
		FCTAPIKeyEntry Entry;
		Entry.ServiceName = TEXT("Fal.AI");
		Entry.IniKey = TEXT("FALAI");
		Entry.GetCurrentKey = []() -> FString {
			if (UFalAISubsystem* Sub = UFalAISubsystem::Get())
				return Sub->GetAPIKey();
			return FString();
		};
		Entry.ApplyKey = [](const FString& Key) {
			if (UFalAISubsystem* Sub = UFalAISubsystem::Get())
				Sub->SetAPIKey(Key);
		};
		InitBufferFromString(Entry.Buffer, FString());
		Entries.Add(MoveTemp(Entry));
	}
}


void UCTAPIKeysManager::LoadCurrentValuesIntoBuffers()
{
	for (FCTAPIKeyEntry& Entry : Entries) {
		const FString Current = Entry.GetCurrentKey ? Entry.GetCurrentKey() : FString();
		InitBufferFromString(Entry.Buffer, Current);
	}
}


void UCTAPIKeysManager::LoadFromIniAndApply()
{
	if (IniFilePath.IsEmpty())
		return;

	// Missing file is the normal first-run case; nothing to load.
	if (!IFileManager::Get().FileExists(*IniFilePath))
		return;

	FString Contents;
	if (!FFileHelper::LoadFileToString(Contents, *IniFilePath))
		return;

	// Flat KEY=VALUE schema, one per line. '#' starts a comment. Whitespace around the key
	// and around the value is trimmed. Anything after the first '=' (including further '='s)
	// is part of the value, since real keys can contain '='.
	TMap<FString, FString> Parsed;
	TArray<FString> Lines;
	Contents.ParseIntoArrayLines(Lines);
	for (FString& Line : Lines) {
		Line.TrimStartAndEndInline();
		if (Line.IsEmpty() || Line.StartsWith(TEXT("#")))
			continue;
		int32 EqIdx = INDEX_NONE;
		if (!Line.FindChar(TEXT('='), EqIdx))
			continue;
		FString Key = Line.Left(EqIdx);
		FString Value = Line.Mid(EqIdx + 1);
		Key.TrimStartAndEndInline();
		Value.TrimStartAndEndInline();
		if (Key.IsEmpty())
			continue;
		Parsed.Add(MoveTemp(Key), MoveTemp(Value));
	}

	// Walk entries (not the parsed map) so unknown keys in the file are preserved on the
	// next save? — actually no, SaveToIni rewrites the file from entries, so unknown keys
	// get dropped. That's intentional for now: the file is owned by this manager.
	for (const FCTAPIKeyEntry& Entry : Entries) {
		if (Entry.IniKey.IsEmpty() || !Entry.ApplyKey)
			continue;
		if (const FString* Found = Parsed.Find(Entry.IniKey))
			Entry.ApplyKey(*Found);
	}
}


void UCTAPIKeysManager::SaveToIni() const
{
	if (IniFilePath.IsEmpty())
		return;

	// Ensure the containing directory exists. SaveStringToFile does not create intermediates.
	const FString DirPath = FPaths::GetPath(IniFilePath);
	if (!DirPath.IsEmpty())
		IFileManager::Get().MakeDirectory(*DirPath, /*Tree=*/true);

	FString Out;
	Out += TEXT("# Cotangent API Keys\n");
	Out += TEXT("# Managed by the in-app 'API Keys' dialog. Hand-editing is fine: flat KEY=VALUE,\n");
	Out += TEXT("# one per line. Empty value (KEY=) is equivalent to unset. '#' starts a comment.\n");
	Out += TEXT("\n");

	for (const FCTAPIKeyEntry& Entry : Entries) {
		if (Entry.IniKey.IsEmpty())
			continue;
		const FString Value = Entry.GetCurrentKey ? Entry.GetCurrentKey() : FString();
		Out += FString::Printf(TEXT("%s=%s\n"), *Entry.IniKey, *Value);
	}

	FFileHelper::SaveStringToFile(Out, *IniFilePath,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}


std::shared_ptr<GS::Widget> UCTAPIKeysManager::GetWidget() const
{
	return ControlPanel;
}


void UCTAPIKeysManager::Show()
{
	// Re-prime each buffer from its subsystem before opening, so reopening the dialog after
	// having set a key shows the current value (rather than whatever the user typed last
	// session). Doing this in Show() rather than Initialize() also means a key set through
	// some other path (CLI/test/etc.) becomes visible on the next open.
	LoadCurrentValuesIntoBuffers();
	if (ControlPanel)
		ControlPanel->SetIsVisible(true);
}


void UCTAPIKeysManager::Hide()
{
	if (ControlPanel)
		ControlPanel->SetIsVisible(false);
}


bool UCTAPIKeysManager::IsVisible() const
{
	return ControlPanel && ControlPanel->GetIsVisible();
}


void UCTAPIKeysManager::ApplyAndClose()
{
	// Push every row, even empty ones - that's how a user un-sets a key from this dialog
	// (Clear the row, hit Done). The applier is responsible for treating empty as "unset".
	for (const FCTAPIKeyEntry& Entry : Entries) {
		if (!Entry.ApplyKey) continue;
		Entry.ApplyKey(BufferToFString(Entry.Buffer));
	}
	// Persist after pushing — SaveToIni reads back through GetCurrentKey, so what lands on
	// disk is exactly what each subsystem now reports (the ApplyKey may have normalized).
	SaveToIni();
	Hide();
}


void UCTAPIKeysManager::DiscardAndClose()
{
	Hide();
}


void UCTAPIKeysManager::ClearRow(int Index)
{
	if (!Entries.IsValidIndex(Index)) return;
	FCTAPIKeyEntry& Entry = Entries[Index];
	if (Entry.Buffer.Num() > 0)
		Entry.Buffer[0] = 0;
}


// === Inner widget ===

CTAPIKeysManagerWidget::CTAPIKeysManagerWidget(TWeakObjectPtr<UCTAPIKeysManager> Manager)
	: GS::CustomWidget(CustomWidgetType)
	, ManagerWeak(Manager)
{
}


void CTAPIKeysManagerWidget::DrawImmediate(GS::EWidgetBackend backendType)
{
	if (backendType != GS::EWidgetBackend::ImGui)
		return;

	UCTAPIKeysManager* Manager = ManagerWeak.Get();
	if (!Manager) return;

	ImGui::PushID("CTAPIKeysManager");

	TArray<FCTAPIKeyEntry>& Entries = Manager->GetEntries();

	const float ContentWidth = ImGui::GetContentRegionAvail().x;

	// === Keys table ===
	// Columns: Service (fixed by content width) | API Key (stretch) | (Clear) (fixed)
	// No scroll - the row count is tiny in practice and the dialog height auto-fits.
	const ImGuiTableFlags TableFlags =
		ImGuiTableFlags_RowBg |
		ImGuiTableFlags_BordersInnerH |
		ImGuiTableFlags_SizingStretchProp;

	const float ClearW = 64.0f;

	if (ImGui::BeginTable("##APIKeysTable", 3, TableFlags, ImVec2(0.0f, 0.0f))) {
		ImGui::TableSetupColumn("Service",  ImGuiTableColumnFlags_WidthStretch, 0.25f);
		ImGui::TableSetupColumn("API Key",  ImGuiTableColumnFlags_WidthStretch, 0.65f);
		ImGui::TableSetupColumn("",         ImGuiTableColumnFlags_WidthFixed,    ClearW);
		ImGui::TableHeadersRow();

		// Keep the edit-state tracker sized to the rows. Row count is tiny and stable, so this
		// is effectively a one-time allocation; SetNumZeroed leaves freshly-grown rows obscured.
		if (RowIsEditing.Num() != Entries.Num())
			RowIsEditing.SetNumZeroed(Entries.Num());

		for (int i = 0; i < Entries.Num(); ++i) {
			FCTAPIKeyEntry& Entry = Entries[i];
			ImGui::PushID(i);

			ImGui::TableNextRow();

			ImGui::TableSetColumnIndex(0);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(TCHAR_TO_UTF8(*Entry.ServiceName));

			ImGui::TableSetColumnIndex(1);
			ImGui::SetNextItemWidth(-FLT_MIN);  // stretch input to fill the column
			// Obscure the key unless this row is the active (selected) one: an unfocused field
			// renders with the Password flag (one '*' per character), and selecting it reveals
			// the value. RowIsEditing is last frame's active state, so the click frame still
			// draws masked for an imperceptible instant before flipping to clear text the next
			// frame. AutoSelectAll highlights the whole value on focus, so a paste or Delete
			// replaces it wholesale.
			ImGuiInputTextFlags KeyFlags = ImGuiInputTextFlags_AutoSelectAll;
			if (!RowIsEditing[i])
				KeyFlags |= ImGuiInputTextFlags_Password;
			// Buffer.Num() is the full allocation (KeyBufferSize); ImGui treats it as the
			// max byte length including the null terminator, so passing Num() directly is
			// correct here.
			ImGui::InputText("##Key", Entry.Buffer.GetData(), (size_t)Entry.Buffer.Num(), KeyFlags);
			RowIsEditing[i] = ImGui::IsItemActive();

			ImGui::TableSetColumnIndex(2);
			if (ImGui::Button("Clear", ImVec2(ClearW, 0.0f)))
				Manager->ClearRow(i);
			ImGui::SetItemTooltip("Empty this row's input field. Press Done to apply.");

			ImGui::PopID();
		}

		ImGui::EndTable();
	}

	ImGui::Spacing();

	// === Done / Cancel ===
	// Layout: ............ [ Cancel ] [ Done ]
	// Done is the affirmative action so it sits in the bottom-right corner, matching
	// the OS-native convention (Windows / macOS). Cancel is to its left, same width.
	const float ButtonH = 0.0f;
	const float DoneW   = 96.0f;
	const float CancelW = 96.0f;
	const float Gap     = ImGui::GetStyle().ItemSpacing.x;
	const float ButtonsWidth = CancelW + Gap + DoneW;

	const float AvailX = ImGui::GetContentRegionAvail().x;
	if (AvailX > ButtonsWidth)
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (AvailX - ButtonsWidth));

	if (ImGui::Button("Cancel", ImVec2(CancelW, ButtonH)))
		Manager->DiscardAndClose();
	ImGui::SetItemTooltip("Discard any edits and close.");

	ImGui::SameLine();
	if (ImGui::Button("Done", ImVec2(DoneW, ButtonH)))
		Manager->ApplyAndClose();
	ImGui::SetItemTooltip("Apply the current values to each service's subsystem and close.");

	ImGui::PopID();
}


bool CTAPIKeysManagerWidget::WantsHandleEscape() const
{
	UCTAPIKeysManager* Manager = ManagerWeak.Get();
	if (!Manager || !Manager->IsVisible())
		return false;
	// Defer to ImGui's own Escape handling whenever an item is active (the typical case here
	// being an InputText that wants Escape to deactivate without firing our cancel path).
	if (ImGui::IsAnyItemActive())
		return false;
	return true;
}


void CTAPIKeysManagerWidget::HandleEscape()
{
	// Escape => Cancel semantics. Matches the destructive-default convention used by the
	// other CT* modal dialogs (close without applying).
	if (UCTAPIKeysManager* Manager = ManagerWeak.Get())
		Manager->DiscardAndClose();
}
