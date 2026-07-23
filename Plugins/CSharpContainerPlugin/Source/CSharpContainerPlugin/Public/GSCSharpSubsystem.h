// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "Subsystems/EngineSubsystem.h"
#include "Tickable.h"
#include "Templates/PimplPtr.h"

#include "GSCSharpSubsystem.generated.h"


namespace GS { struct CSharpHostContext; }


//! Broadcast when LazyInitialize() fails to bring up the C# runtime (host context or function
//! bindings). The single argument is a human-readable description of the failure suitable for
//! display in a dialog. Fires at most once per process - see UGSCSharpSubsystem::bInitializeFailed.
DECLARE_MULTICAST_DELEGATE_OneParam(FGSCSharpInitializeFailed, const FString& /*ErrorMessage*/);


/**
 * UGSCSharpSubsystem provides C# interop
 */
UCLASS()
class CSHARPCONTAINERPLUGIN_API UGSCSharpSubsystem : public UEngineSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	UGSCSharpSubsystem();

	// UEngineSubsystem API
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool IsInitialized() const;
protected:
	bool InitializeHostContext(FString PluginBinariesPath);
	bool InitializeBindings();
public:

	//! for now, this should be called before calling into any C# API.
	//! It will call InitializeHostContext() and InitializeBindings() if needed.
	//! Doing it this way for two reasons. First, it means C# loading failures will only
	//! crash app when relevant C# code is called. Second, if we load the C# DLLs on startup,
	//! then they are locked (open handles) and this will result in packaging failures,
	//! when trying to process the RuntimeDependencies (as it may try to overwrite
	//! the existing DLLs, which will fail due to the locks)
	//!
	//! Returns true if the C# runtime is ready to use (already initialized, or initialized
	//! successfully by this call), false if initialization failed. Callers should no-op their
	//! C# work when this returns false. On the transition into the failed state, OnInitializeFailed()
	//! is broadcast (once) so the app can surface the error to the user.
	static bool LazyInitialize();

	//! Bind here to be notified (once) when LazyInitialize() fails. Typically the app shows a
	//! modal error dialog. Fires on the game thread from inside LazyInitialize().
	FGSCSharpInitializeFailed& OnInitializeFailed() { return InitializeFailedDelegate; }

public:


protected:
	TPimplPtr<GS::CSharpHostContext> HostContext;

	//! Latches true once an initialization attempt fails, so we neither retry a known-bad load
	//! every time a C# API is called nor re-broadcast OnInitializeFailed() (which would re-open
	//! the error dialog). Recovery requires an app restart.
	bool bInitializeFailed = false;

	FGSCSharpInitializeFailed InitializeFailedDelegate;


public:
	// Begin FTickableGameObject interface
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override;
	virtual TStatId GetStatId() const override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickableInEditor() const override { return true; }
	// End FTickableGameObject interface

};