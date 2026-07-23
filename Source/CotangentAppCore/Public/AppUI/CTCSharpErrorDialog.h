// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "WidgetModel/GSUICustomWidget.h"

#include "CTCSharpErrorDialog.generated.h"

namespace GS { class Widget; }
namespace GS { class ControlPanel; }
class CTCSharpErrorDialogWidget;
typedef std::shared_ptr<CTCSharpErrorDialogWidget> CTCSharpErrorDialogWidgetPtr;


/**
 * Minimal modal message dialog used to surface C# runtime initialization failures
 * (see UGSCSharpSubsystem::OnInitializeFailed). Shows a wrapped message and a single OK
 * button. Fixed-centered floating panel with Escape-to-dismiss, matching the loose-modal
 * convention of CTAPIKeysManager / CTWeightsManager. Purely informational - dismissing it
 * does nothing beyond closing the panel.
 */
UCLASS()
class COTANGENTAPPCORE_API UCTCSharpErrorDialog : public UObject
{
	GENERATED_BODY()
public:
	UCTCSharpErrorDialog();

	//! Build the underlying ControlPanel + inner widget. Call once before registering with the
	//! ToolUI subsystem.
	void Initialize();

	std::shared_ptr<GS::Widget> GetWidget() const;

	//! Set the displayed message and show the dialog.
	void Show(const FString& Message);
	void Hide();
	bool IsVisible() const;

	const FString& GetMessage() const { return MessageText; }

	//! Speculative best-effort probe (filesystem only): true if a Microsoft.NETCore.App 8.x
	//! runtime folder was found under the dotnet install root. Computed in Show().
	bool IsNet8RuntimeInstalled() const { return bNet8RuntimeInstalled; }

	//! Highest 8.x version string found (e.g. "8.0.21"), or empty if none. Only meaningful
	//! when IsNet8RuntimeInstalled() is true.
	const FString& GetHighestNet8Version() const { return HighestNet8Version; }

protected:
	//! Filesystem probe for an installed .NET 8 runtime. Looks for version subfolders under
	//! <dotnet root>/shared/Microsoft.NETCore.App and records the highest 8.x one found. This
	//! is intentionally speculative - it doesn't account for roll-forward or process arch, it's
	//! just a hint shown in the dialog. Fills bNet8RuntimeInstalled / HighestNet8Version.
	void DetectNet8Runtime();

	std::shared_ptr<GS::ControlPanel> ControlPanel;
	CTCSharpErrorDialogWidgetPtr InnerWidget;

	FString MessageText;

	bool bNet8RuntimeInstalled = false;
	FString HighestNet8Version;
};


/**
 * Inner GS::CustomWidget for UCTCSharpErrorDialog. Renders the wrapped message text and a
 * right-aligned OK button that hides the dialog. Mirrors CTAPIKeysManagerWidget - a thin
 * widget that pokes through to the owning UObject for state.
 */
class COTANGENTAPPCORE_API CTCSharpErrorDialogWidget : public GS::CustomWidget
{
public:
	static constexpr int32_t CustomWidgetType = 0x4345;  // 'CE' for Cotangent Error

	explicit CTCSharpErrorDialogWidget(TWeakObjectPtr<UCTCSharpErrorDialog> Owner);

	virtual void DrawImmediate(GS::EWidgetBackend backendType) override;

	// Escape dismisses the dialog, matching the other CT* modal dialogs.
	virtual bool WantsHandleEscape() const override;
	virtual void HandleEscape() override;

protected:
	TWeakObjectPtr<UCTCSharpErrorDialog> OwnerWeak;
};
