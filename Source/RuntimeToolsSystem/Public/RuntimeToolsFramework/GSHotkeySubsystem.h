#pragma once

#include "Subsystems/GameInstanceSubsystem.h"
#include "Framework/Application/SlateApplication.h"
#include "InteractiveToolsContext.h"

#include "GSHotkeySubsystem.generated.h"

class UInteractiveTool;

enum EGSHotkeyFlags
{
	None = 0,
	Hidden = 1<<1
};

class RUNTIMETOOLSSYSTEM_API FGSHotkeyAction
{
public:
	FString ActionName;
	FText UIShortName;
	FText UIDescription;

	EModifierKey::Type DefaultModifiers;
	FKey DefaultKey;

	EGSHotkeyFlags Flags = EGSHotkeyFlags::None;

	TUniqueFunction<bool()> CanExecuteActionF = []() { return true; };
	TUniqueFunction<void()> ExecuteActionF = []() {};
};





UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSHotkeySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static void InitializeSingleton(UGSHotkeySubsystem* Subsystem);
	static UGSHotkeySubsystem* Get();
protected:
	static UGSHotkeySubsystem* InstanceSingleton;



public:
	// UGameInstanceSubsystem API
	virtual void Deinitialize() override;


public:

	bool TryHandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent);
	bool TryHandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent);

protected:
	bool bInPendingHotkey = false;
	TArray<TPair<int,int>> PendingPotentialHotkeys;
	FKey WaitingOnKey;


public:

	int RegisterHotkey(FString ActionName, FKey Key, EModifierKey::Type Modifiers,
		TUniqueFunction<void()> ExecuteActionF,
		TUniqueFunction<bool()> CanExecuteF = []() { return true; },
		FText UIShortName = FText::GetEmpty(),
		FText UIDescription = FText::GetEmpty(),
		EGSHotkeyFlags Flags = EGSHotkeyFlags::None,
		const void* SourceObject = nullptr);

	int RegisterHotkey(FGSHotkeyAction&& Action, const void* SourceObject = nullptr);

	bool UnregisterHotkeyByID(int ID);
	void UnregisterBySourceObject(const void* SourceObject);

	void RegisterToolHotkeys(UInteractiveTool* Tool);
	void UnregisterToolHotkeys(const UInteractiveTool* Tool);

	void PushScope(FString Name);
	void PopScope();

	void SetActiveScopeGroup(FText Group);

	void EnumerateScopes(TFunctionRef<void(FString, int)> ScopeCallback,
		TFunctionRef<void(const FGSHotkeyAction&, const FText& GroupName)> HotkeyCallback ) const;

protected:

	struct FHotkeyWithID
	{
		int Identifier;
		const void* SourceObject;
		FText HotkeyGroup;
		FGSHotkeyAction Action;
	};
	int IDGenerator = 0;

	struct FHotkeyScope
	{
		FString Name;
		TArray<TSharedPtr<FHotkeyWithID>> RegisteredActions;
	};

	FText ActiveGroup = FText::GetEmpty();
	TArray<FHotkeyScope> ScopeStack;

	void EnumerateByKey(FKey Key, TFunctionRef<void(TPair<int,int>, const FGSHotkeyAction&)> EnumerateF) const;
	bool IsValidScopeIndex(TPair<int, int> ScopeIndex) const {
		return ScopeStack.IsValidIndex(ScopeIndex.Key) && ScopeStack[ScopeIndex.Key].RegisteredActions.IsValidIndex(ScopeIndex.Value);
	}
	const FHotkeyWithID& GetHotkey(TPair<int, int> ScopeIndex) const { return *ScopeStack[ScopeIndex.Key].RegisteredActions[ScopeIndex.Value].Get(); }
};