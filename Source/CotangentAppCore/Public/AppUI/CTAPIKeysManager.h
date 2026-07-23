// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "WidgetModel/GSUICustomWidget.h"

#include "CTAPIKeysManager.generated.h"

namespace GS { class Widget; }
namespace GS { class ControlPanel; }
class CTAPIKeysManagerWidget;
typedef std::shared_ptr<CTAPIKeysManagerWidget> CTAPIKeysManagerWidgetPtr;


/**
 * One row in the API Keys dialog: a service label, an editable in-memory key buffer, and the
 * two adapters that link the row to whatever subsystem actually owns the key. GetCurrentKey is
 * called by Show() to pre-fill the buffer; ApplyKey is called by Done to push the (possibly
 * empty) buffer back. The dialog never persists the key itself - tear-down clears the buffer
 * and the subsystem-side storage is whatever the host chose.
 */
struct FCTAPIKeyEntry
{
	FString ServiceName;
	FString IniKey;                 // stable identifier in apikeys.ini (e.g. "FALAI"); display-independent
	TFunction<FString()> GetCurrentKey;
	TFunction<void(const FString&)> ApplyKey;
	TArray<char> Buffer;            // null-terminated, sized to UCTAPIKeysManager::KeyBufferSize
};


/**
 * Transient API-key entry dialog. Lists every supported service (currently just Fal.AI) with
 * an editable input field and a per-row Clear button; Done pushes each row's buffer to its
 * subsystem (including empty buffers - that's how a key gets unset through this dialog),
 * Cancel discards the buffer edits without touching the subsystems.
 *
 * Modal in the same loose sense as CTWeightsManager: a fixed-centered floating panel with
 * Escape-to-dismiss. Nothing about the key is persisted to disk; the host project is expected
 * to re-prompt the user each session or wire its own persistence around the subsystem setters.
 */
UCLASS()
class COTANGENTAPPCORE_API UCTAPIKeysManager : public UObject
{
	GENERATED_BODY()
public:
	UCTAPIKeysManager();

	//! Initialize the manager against a specific apikeys.ini path. Populates the entry table,
	//! then loads any saved keys from disk and pushes them to their owning subsystems (so a
	//! key persisted last session is live before any tool tries to use it). Pass
	//! GetDefaultIniFilePath() unless the caller has a reason to override.
	void Initialize(const FString& InIniFilePath);

	//! Canonical apikeys.ini location: %LOCALAPPDATA%/Cotangent2/apikeys.ini on Windows
	//! (same path in editor and packaged builds). All subsystems that read API keys should
	//! share this path so dev/runtime stays consistent.
	static FString GetDefaultIniFilePath();

	std::shared_ptr<GS::Widget> GetWidget() const;

	void Show();
	void Hide();
	bool IsVisible() const;

	//! Apply each row's current buffer to its ApplyKey adapter, then hide.
	void ApplyAndClose();

	//! Hide without applying. Buffer edits since the last Show() are discarded.
	void DiscardAndClose();

	//! Clear a single row's input buffer in place. Does NOT push to the subsystem; the
	//! cleared state only sticks if the user then hits Done.
	void ClearRow(int Index);

	const TArray<FCTAPIKeyEntry>& GetEntries() const { return Entries; }
	TArray<FCTAPIKeyEntry>& GetEntries() { return Entries; }

	//! Per-row ImGui::InputText buffer size. 256 bytes is far larger than any real API key
	//! (Fal keys are ~50 chars; even base64'd tokens stay under 200) and avoids the awkward
	//! UX of typing past a limit mid-paste.
	static constexpr int32 KeyBufferSize = 256;

protected:
	//! Populate Entries with one row per supported service. Called from Initialize().
	void PopulateEntries();

	//! Re-read every row's current key from its subsystem into the row's Buffer. Called by
	//! Show() so the dialog opens reflecting whatever the user (or another path) last set.
	void LoadCurrentValuesIntoBuffers();

	//! Parse IniFilePath as flat KEY=VALUE pairs (one per line, # comments + blanks skipped)
	//! and push each value to the matching entry's ApplyKey. Silently no-ops if the file is
	//! missing — first-run state has no apikeys.ini yet.
	void LoadFromIniAndApply();

	//! Write every entry's current subsystem-side key (via GetCurrentKey()) to IniFilePath
	//! as KEY=VALUE. Called from ApplyAndClose so disk state always reflects what was just
	//! pushed to the subsystems. Empty values are written as `KEY=` so a clear-then-Done
	//! round-trips cleanly.
	void SaveToIni() const;

	std::shared_ptr<GS::ControlPanel> ControlPanel;
	CTAPIKeysManagerWidgetPtr InnerWidget;

	TArray<FCTAPIKeyEntry> Entries;

	FString IniFilePath;
};


/**
 * Inner GS::CustomWidget for UCTAPIKeysManager. Renders a table with Service / API Key /
 * (Clear) columns, plus a [ Done ] [ Cancel ] row underneath. Mirrors CTWeightsManagerWidget's
 * pattern - thin widget that pokes through to the parent for state.
 */
class COTANGENTAPPCORE_API CTAPIKeysManagerWidget : public GS::CustomWidget
{
public:
	static constexpr int32_t CustomWidgetType = 0x4341;  // 'CA' for Cotangent APIKeys

	explicit CTAPIKeysManagerWidget(TWeakObjectPtr<UCTAPIKeysManager> Manager);

	virtual void DrawImmediate(GS::EWidgetBackend backendType) override;

	// Escape cancels the dialog (no key push), matching the destructive-default convention used
	// by CTWeightsManager. Deferred while ImGui has an active item so InputText's own
	// deactivate-on-Escape still wins for that frame.
	virtual bool WantsHandleEscape() const override;
	virtual void HandleEscape() override;

protected:
	TWeakObjectPtr<UCTAPIKeysManager> ManagerWeak;

	// Per-row "is this key field being edited?" flag, parallel to the manager's Entries. An
	// ImGui item's active state is only known after it's drawn, so this carries last frame's
	// result into this frame's draw to decide whether the row renders obscured (Password) or
	// in the clear. Resized to match the entry count each frame.
	TArray<bool> RowIsEditing;
};
