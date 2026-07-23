#pragma once

#include "Subsystems/GameInstanceSubsystem.h"
#include "RuntimeToolsFramework/GSToolsContext.h"
#include "RuntimeToolsFramework/GSToolManager.h"

#include "CotangentAppSubsystem.generated.h"

class UCTStampBrowser;
class UCTWeightsManager;
class UCTAPIKeysManager;
class UCTCSharpErrorDialog;
class UCTConfirmationDialog;

/**
 *
 */
UCLASS()
class COTANGENTAPPCORE_API UCotangentAppSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

	//
	// Small hack to workaround the fact that you generally need the UGameInstance pointer to
	// look up a GameInstance subsystem. We store the pointer and then allow ::Get() to return it (ie actually a Singleton)
	//
public:
	static void InitializeSingleton(UCotangentAppSubsystem* Subsystem);
	static UCotangentAppSubsystem* Get();
protected:
	static UCotangentAppSubsystem* InstanceSingleton;


	//
	// UGameInstanceSubsystem API implementation
	//
public:
	virtual void Deinitialize() override;


public:

	void Setup(UWorld* TargetWorldIn);
	void Tick(float DeltaTime);


	//
	// Shared modal confirmation dialog. Any subsystem/tool can request a yes/no confirmation
	// without owning its own dialog UI. There is a single shared instance, so only one prompt
	// can be active at a time.
	//
public:

	//! Show the shared modal confirmation dialog. The caller supplies the title, message, and
	//! both button labels. OnClosed is invoked exactly once, deferred to a later Tick (never
	//! inline), with true if the user pressed the confirm button or false if they pressed cancel
	//! / dismissed with Escape — so the callback can safely tear down tools or UI. Returns false
	//! if a confirmation dialog is already showing; in that case OnClosed is dropped, never called.
	bool ShowConfirmationDialog(
		const FString& Title,
		const FString& Message,
		const FString& ConfirmButtonLabel,
		const FString& CancelButtonLabel,
		TFunction<void(bool bConfirmed)> OnClosed);

	//! Hide the confirmation dialog (if up) and drop its pending callback WITHOUT invoking it.
	//! Call this when the requester no longer wants the result (e.g. a tool shutting down for an
	//! unrelated reason). No-op if no dialog is active.
	void DismissConfirmationDialog();


protected:
	void InitializeStandardHotkeys();
	void InitializeMenus();

public:
	UPROPERTY()
	TObjectPtr<UWorld> TargetWorld;

	UPROPERTY()
	TObjectPtr<UCTStampBrowser> StampBrowser;

	UPROPERTY()
	TObjectPtr<UCTWeightsManager> WeightsManager;

	UPROPERTY()
	TObjectPtr<UCTAPIKeysManager> APIKeysManager;

	UPROPERTY()
	TObjectPtr<UCTCSharpErrorDialog> CSharpErrorDialog;

	UPROPERTY()
	TObjectPtr<UCTConfirmationDialog> ConfirmationDialog;

};
