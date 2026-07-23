// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "WidgetModel/GSUICustomWidget.h"

#include "CTWeightsManager.generated.h"

namespace GS { class Widget; }
namespace GS { class ControlPanel; }
class CTWeightsManagerWidget;
typedef std::shared_ptr<CTWeightsManagerWidget> CTWeightsManagerWidgetPtr;


/** Coarse user-facing classification for a weights file on disk. */
enum class ECTWeightsType : uint8
{
	ImageGeneration,	// stable-diffusion.cpp diffusion/VAE/CLIP/T5 files
	LanguageModel,		// llama.cpp .gguf text-encoder / chat LLMs
	Segmentation,		// sam3.cpp .ggml mask/visual encoders
	ImageProcessing,	// ONNX models (e.g. RMBG-1.4)
	Unknown,
};


/** One row in the Weights Manager's table. Built fresh each Rescan. */
struct FCTWeightsEntry
{
	FString Filename;           // bare filename under the shared Weights/ dir
	FString AbsolutePath;       // resolved path for Delete + display
	int64 SizeBytes = 0;
	ECTWeightsType Type = ECTWeightsType::Unknown;
};


/**
 * Top-level panel that lists every ML weights file currently on disk under the
 * shared MLWeightsDownloader Weights/ directory. Companion to UCTStampBrowser:
 * launched from the Cotangent menu, hidden by default, floating.
 *
 * The panel doesn't subscribe to download events — it's a snapshot view, and
 * the directory only changes between sessions in practice (downloads happen
 * before this dialog is opened, deletions happen through this dialog). Show()
 * rescans before flipping the panel visible so users always see a current view.
 */
UCLASS()
class COTANGENTAPPCORE_API UCTWeightsManager : public UObject
{
	GENERATED_BODY()
public:
	UCTWeightsManager();

	void Initialize();

	std::shared_ptr<GS::Widget> GetWidget() const;

	void Show();
	void Hide();
	bool IsVisible() const;

	//! Re-scan the shared Weights/ directory. Called automatically by Show() and after deletion.
	void RescanWeights();

	const TArray<FCTWeightsEntry>& GetEntries() const { return Entries; }
	int64 GetTotalSizeBytes() const { return TotalSizeBytes; }

	int GetSelectedIndex() const { return SelectedIndex; }
	void SetSelectedIndex(int Index);

	//! Delete the currently-selected file from disk, then rescan. No-op if nothing
	//! is selected or the file no longer exists.
	void DeleteSelected();

	//! Map a bare filename to its classification by checking against the known
	//! catalogs from each ML subsystem (SD, Llama, SAM3, ONNX). Falls back to a
	//! .gguf/.safetensors/.ggml/.onnx extension sniff before returning Unknown.
	static ECTWeightsType ClassifyFilename(const FString& Filename);

	//! Human-readable label for a type ("Image Generation", "Language Model", ...).
	static const TCHAR* GetTypeLabel(ECTWeightsType Type);

protected:
	std::shared_ptr<GS::ControlPanel> ControlPanel;
	CTWeightsManagerWidgetPtr InnerWidget;

	TArray<FCTWeightsEntry> Entries;
	int64 TotalSizeBytes = 0;
	int SelectedIndex = -1;
};


/**
 * Inner GS::CustomWidget for UCTWeightsManager. Paints a 3-column table
 * (Name / Type / Size), tracks row-selection through the parent, and renders
 * the action buttons below the list.
 */
class COTANGENTAPPCORE_API CTWeightsManagerWidget : public GS::CustomWidget
{
public:
	static constexpr int32_t CustomWidgetType = 0x4357;  // 'CW' for Cotangent Weights

	explicit CTWeightsManagerWidget(TWeakObjectPtr<UCTWeightsManager> Manager);

	virtual void DrawImmediate(GS::EWidgetBackend backendType) override;

	// Escape dismisses the dialog, matching CTStampBrowser. Deferred while any
	// ImGui item is active (e.g. a hovered-down button) so ImGui's built-in
	// deactivate-on-escape still wins for that frame.
	virtual bool WantsHandleEscape() const override;
	virtual void HandleEscape() override;

protected:
	TWeakObjectPtr<UCTWeightsManager> ManagerWeak;
};
