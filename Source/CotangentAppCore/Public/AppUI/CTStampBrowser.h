#pragma once

#include "UObject/Object.h"
#include "UObject/StrongObjectPtr.h"
#include "WidgetModel/GSUICustomWidget.h"
#include "ImGuiTextureHandle.h"

#include "CTStampBrowser.generated.h"

namespace GS { class Widget; }
namespace GS { class ControlPanel; }
class FStampManager;
class FImageStamp;
class CTStampBrowserWidget;
class UTexture2D;
struct FImage;
enum class ESDModel : uint8;
struct FMLWeightsDownloadEvent;
typedef TSharedPtr<FStampManager> FStampManagerPtr;
typedef std::shared_ptr<CTStampBrowserWidget> CTStampBrowserWidgetPtr;


enum class ECTStampBrowserMode : uint8
{
	Browse,
	Vibe
};


enum class ECTBackgroundRemovalMode : uint8
{
	None,
	RemBG,
	Value
};


enum class ECTStampOutputType : uint8
{
	RGBA,	// FullRGBA — stamp's RGBA is used directly
	Alpha	// AlphaMask — stamp modulates the active stroke color via its alpha channel
};


/**
 * Top-level panel that displays the available image stamps loaded from the
 * shared user stamps folder (FStampManager::GetStampsDir()). Owns a GS::ControlPanel ("Stamps") wrapping a
 * CTStampBrowserWidget that draws the thumbnail grid. Initialize() must be
 * called before GetWidget() is used. Show()/Hide() toggle the panel's
 * visibility — the widget remains in the WidgetScene either way.
 */
UCLASS()
class COTANGENTAPPCORE_API UCTStampBrowser : public UObject
{
	GENERATED_BODY()
public:
	UCTStampBrowser();

	void Initialize();

	std::shared_ptr<GS::Widget> GetWidget() const;

	void Show();
	void Hide();
	bool IsVisible() const;

	//! Re-scan the configured stamp folders. Called automatically by Show() and after deletion.
	void RescanStamps();

	FStampManagerPtr GetStampManager() const { return StampManager; }

	int GetSelectedIndex() const { return SelectedIndex; }
	void SetSelectedIndex(int Index);

	bool GetShowDetailPane() const { return bShowDetailPane; }
	void SetShowDetailPane(bool bShow) { bShowDetailPane = bShow; }

	bool GetShowCheckerboards() const { return bShowCheckerboards; }
	void SetShowCheckerboards(bool bShow) { bShowCheckerboards = bShow; }

	//! Delete the .json source file for the currently-selected stamp, then rescan.
	//! Leaves the referenced image files on disk. No-op if nothing is selected.
	void DeleteSelectedStamp();

	//! Browse vs. Vibe mode. Browse shows the thumbnail detail pane;
	//! Vibe replaces it with the SD generation panel.
	ECTStampBrowserMode GetBrowserMode() const { return BrowserMode; }
	void EnterVibeMode();
	void ExitVibeMode();

	//! Push a Txt2Img request through the StableDiffusionCpp subsystem. Returns
	//! immediately; the callback fires on the game thread on a future frame and
	//! populates VibedPixels + the UTexture2D preview. While a request is in flight
	//! IsVibing() returns true and re-clicking Go is a no-op.
	void RequestVibe(const FString& Prompt);

	//! Which SD model the next RequestVibe() will use. Persists across requests.
	//! Switching models resets Size/Steps/CfgScale to that model's defaults; Seed is preserved.
	ESDModel GetSelectedModel() const;
	void SetSelectedModel(ESDModel Model);

	//! Square output size in pixels. Must be one of the model's SupportedSizes.
	int32 GetVibeSize() const { return VibeSize; }
	void SetVibeSize(int32 Size) { VibeSize = Size; }

	//! Sampling steps. UI clamps to the model's [MinSteps, MaxSteps] range.
	int32 GetVibeSteps() const { return VibeSteps; }
	void SetVibeSteps(int32 Steps) { VibeSteps = Steps; }

	//! Classifier-free guidance scale. Turbo models prefer 1.0.
	float GetVibeCfgScale() const { return VibeCfgScale; }
	void SetVibeCfgScale(float Cfg) { VibeCfgScale = Cfg; }

	//! 0 means random (mapped to subsystem's -1 sentinel). Any other value is the literal seed.
	int32 GetVibeSeed() const { return VibeSeed; }
	void SetVibeSeed(int32 Seed) { VibeSeed = Seed; }

	//! Post-process step applied to the SD output before publishing it as the vibe preview.
	//! None preserves the raw SD alpha (typically 255). RemBG runs the ONNX RMBG-1.4 model.
	//! Value sets each pixel's alpha to its HSV V (max of R,G,B) — locally computed, no model weights.
	ECTBackgroundRemovalMode GetBackgroundRemovalMode() const { return BackgroundRemovalMode; }
	void SetBackgroundRemovalMode(ECTBackgroundRemovalMode Mode) { BackgroundRemovalMode = Mode; }

	//! How the next CreateStampFromVibe() writes the stamp's .json:
	//! RGBA  → type: "FullRGBA" (stamp painted as-is)
	//! Alpha → type: "AlphaMask", use_as_alpha_channel: "Alpha"
	ECTStampOutputType GetStampOutputType() const { return StampOutputType; }
	void SetStampOutputType(ECTStampOutputType Type) { StampOutputType = Type; }

	//! True between Started and Completed/Failed events for an active weights download.
	bool IsDownloadingWeights() const { return bDownloadActive; }
	//! 0..1 fraction across all files in the active download. 0 if no download is active.
	float GetDownloadProgressFraction() const { return DownloadProgressFraction; }
	//! Human-readable single-line status (filename + bytes + percent). Empty if not downloading.
	FString GetDownloadStatusText() const;

	//! Save the current vibed image as a new RGBA stamp under the project Stamps
	//! folder (PNG + .json), then rescan. No-op if no image has been generated.
	//! ExplicitFilename, when non-empty, takes priority over the LLM-generated
	//! VibedFilename and the timestamp fallback.
	bool CreateStampFromVibe(const FString& ExplicitFilename = FString());

	//! LLM-generated PascalCase filename for the current vibe. Empty until the
	//! async LlamaCpp query started by RequestVibe() returns.
	const FString& GetVibedFilename() const { return VibedFilename; }

	bool HasVibedImage() const { return VibedWidth > 0 && VibedHeight > 0 && VibedPixels.Num() == VibedWidth * VibedHeight; }
	bool IsVibing() const { return bVibing; }
	UTexture2D* GetVibedTexture() const { return VibedTexture.Get(); }
	int GetVibedRefreshKey() const { return VibedRefreshKey; }

protected:
	FStampManagerPtr StampManager;
	std::shared_ptr<GS::ControlPanel> ControlPanel;
	CTStampBrowserWidgetPtr ListWidget;

	int SelectedIndex = -1;
	bool bShowDetailPane = true;
	bool bShowCheckerboards = true;

	ECTStampBrowserMode BrowserMode = ECTStampBrowserMode::Browse;

	TArray<FColor> VibedPixels;	// BGRA8 / sRGB
	int VibedWidth = 0;
	int VibedHeight = 0;
	TStrongObjectPtr<UTexture2D> VibedTexture;
	int VibedRefreshKey = 0;	// bumped each successful generation so the widget can invalidate its ImGui handle
	bool bVibing = false;		// true between RequestVibe() and the callback firing

	// Default is set in the .cpp constructor (FluxKlein4B) — the header keeps only a
	// forward decl of ESDModel, so we can't reference an enumerator here.
	// ApplyModelDefaults() refreshes Size/Steps/CfgScale on model change.
	ESDModel SelectedModel{};

	// Generation parameters surfaced to the Vibe panel. Initialized to SDXL-Turbo's
	// defaults; ApplyModelDefaults() refreshes Size/Steps/CfgScale on model change.
	// Seed = 0 means "pick a random seed" (mapped to FSDTxt2ImgOptions::Seed = -1
	// inside RequestVibe).
	int32 VibeSize = 512;
	int32 VibeSteps = 4;
	float VibeCfgScale = 1.0f;
	int32 VibeSeed = 0;

	ECTBackgroundRemovalMode BackgroundRemovalMode = ECTBackgroundRemovalMode::RemBG;
	ECTStampOutputType StampOutputType = ECTStampOutputType::RGBA;

	void ApplyModelDefaults();

	// Snapshot of the latest weights-download event, copied flat to avoid pulling
	// FMLWeightsDownloadEvent's full definition into this header. Updated on the game
	// thread by OnDownloadEvent (subscribed via AddUObject in Initialize()).
	bool bDownloadActive = false;
	int32 DownloadFileIndex = 0;
	int32 DownloadFileCount = 0;
	uint64 DownloadBytesReceived = 0;
	uint64 DownloadBytesTotal = 0;
	float DownloadProgressFraction = 0.0f;
	FString DownloadCurrentFilename;

	void OnVibeComplete(bool bSuccess, const FImage& Image);
	void OnDownloadEvent(const FMLWeightsDownloadEvent& Event);

	// LLM-generated PascalCase filename for the current vibe, populated by an
	// async LlamaCpp query kicked off alongside RequestVibe. Empty until the
	// query returns; CreateStampFromVibe falls back to vibed_<timestamp> if so.
	FString VibedFilename;
	// Bumped each time RequestFilenameQuery fires, so stale callbacks from a
	// previous vibe (still in flight when the user re-vibes) can be discarded.
	int32 FilenameQueryGeneration = 0;
	// Last prompt actually sent to the LLM. Subsequent vibes with the same prompt
	// reuse VibedFilename instead of round-tripping through Llama again.
	FString LastFilenameQueryPrompt;

	void RequestFilenameQuery(const FString& Prompt);
	void OnFilenameQueryComplete(int32 QueryGen, bool bSuccess, const FString& Response);
	static FString SanitizeFilename(const FString& Raw);

	// Copy the given BGRA8/sRGB image into VibedPixels and (re)create VibedTexture.
	// Used by OnVibeComplete after the optional ONNX background-removal pass.
	void PublishVibeImage(const FImage& Image);

	void DrawMenuBarContent();
};


/**
 * Custom widget that paints the stamp thumbnail grid for the Stamp Browser.
 * Holds a weak ref to its owning UCTStampBrowser so it can read the active
 * stamp manager. Lazily registers each stamp's UTexture2D with the ImGui
 * module to obtain ImTextureIDs for thumbnails.
 */
class COTANGENTAPPCORE_API CTStampBrowserWidget : public GS::CustomWidget
{
public:
	static constexpr int32_t CustomWidgetType = 0x4342;  // 'CB' for Cotangent Browser

	CTStampBrowserWidget(TWeakObjectPtr<UCTStampBrowser> Browser);
	virtual ~CTStampBrowserWidget();

	virtual void DrawImmediate(GS::EWidgetBackend backendType) override;

	// Escape dismisses the browser (any in-flight vibe / weights download is left
	// running — neither has a real cancel API today — but the panel disappears
	// and the GS-side hotkey subsystem stays short-circuited via SetNextFrameWant
	// CaptureKeyboard so Escape doesn't leak to the active tool). Deferred while
	// the user is editing a focused ImGui input (prompt, filename, numeric spinner)
	// so ImGui's built-in Escape-deactivates-input still works on the first press.
	virtual bool WantsHandleEscape() const override;
	virtual void HandleEscape() override;

protected:
	TWeakObjectPtr<UCTStampBrowser> BrowserWeak;

	struct StampHandle {
		TWeakPtr<FImageStamp> Stamp;
		FImGuiTextureHandle Handle;
	};
	TArray<StampHandle> CachedHandles;

	FImGuiTextureHandle GetOrRegisterHandle(int Index, const TSharedPtr<FImageStamp>& Stamp);

	// Vibe panel state — persists between frames.
	static constexpr int PromptBufferSize = 1024;
	char PromptBuffer[PromptBufferSize] = "A realistic green slime splatter on a solid black background";
	// Editable filename for the next Create. Auto-populated from the LLM result on
	// the first Create click after a new vibe, then preserved (so repeat Creates
	// don't re-pull from the LLM). User edits stick until ExitVibeMode resets it.
	static constexpr int FilenameBufferSize = 64;
	char FilenameBuffer[FilenameBufferSize] = "";
	bool bUserEditedFilename = false;
	FImGuiTextureHandle VibePreviewHandle;
	int VibePreviewKey = -1;	// last RefreshKey we registered against; -1 = none

	void DrawStampGrid(UCTStampBrowser* Browser, const TArray<TSharedPtr<FImageStamp>>& Stamps,
		int SelectedIndex, float DetailLeftPad, float ListWidth, float PaneHeight);
	void DrawDetailPane(const TArray<TSharedPtr<FImageStamp>>& Stamps, int SelectedIndex,
		float DetailLeftPad, float PreviewMaxSize, float DetailPaneWidth, float PaneHeight,
		bool bShowCheckerboard);
	void DrawVibePane(UCTStampBrowser* Browser, float DetailLeftPad, float PreviewMaxSize,
		float VibePaneWidth, float SettingsColumnWidth, float PaneHeight, bool bShowCheckerboard);
	void ReleaseVibeHandle();

public:
	void ReleaseAllHandles();
};
