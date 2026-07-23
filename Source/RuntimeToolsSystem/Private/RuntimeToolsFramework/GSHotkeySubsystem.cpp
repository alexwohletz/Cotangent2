#include "RuntimeToolsFramework/GSHotkeySubsystem.h"
#include "GameFramework/GameModeBase.h"



#define LOCTEXT_NAMESPACE "UGSHotkeySubsystem"

UGSHotkeySubsystem* UGSHotkeySubsystem::InstanceSingleton = nullptr;

void UGSHotkeySubsystem::InitializeSingleton(UGSHotkeySubsystem* Subsystem)
{
	check(InstanceSingleton == nullptr);
	InstanceSingleton = Subsystem;

	InstanceSingleton->PushScope("Default");
}

UGSHotkeySubsystem* UGSHotkeySubsystem::Get()
{
	return InstanceSingleton;
}


void UGSHotkeySubsystem::Deinitialize()
{
	InstanceSingleton = nullptr;
}






bool UGSHotkeySubsystem::TryHandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent)
{
	// TODO: somehow handle chords... ?

	if (bInPendingHotkey) {
		return true;
	}

	EModifierKey::Type ActiveModifiers = EModifierKey::FromBools(
		InKeyEvent.GetModifierKeys().IsControlDown(),
		InKeyEvent.GetModifierKeys().IsAltDown(),
		InKeyEvent.GetModifierKeys().IsShiftDown(),
		InKeyEvent.GetModifierKeys().IsCommandDown() );

	EnumerateByKey(InKeyEvent.GetKey(), [&](TPair<int,int> ScopeIndex, const FGSHotkeyAction& Action) {
		if (Action.DefaultModifiers == ActiveModifiers) {
			bInPendingHotkey = true;
			PendingPotentialHotkeys.Add(ScopeIndex);
		}
	});

	if (bInPendingHotkey) {
		WaitingOnKey = InKeyEvent.GetKey();
		return true;
	}

	return false;
}

bool UGSHotkeySubsystem::TryHandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent)
{
	// if we are not waiting for a pending keyup, ignore
	if (!bInPendingHotkey)
		return false;

	// if we are waiting for a pending keyup, but not this key, keep waiting
	// (todo can we recover from fuckups?)
	if (InKeyEvent.GetKey() != WaitingOnKey)
		return true;

	EModifierKey::Type ActiveModifiers = EModifierKey::FromBools(
		InKeyEvent.GetModifierKeys().IsControlDown(),
		InKeyEvent.GetModifierKeys().IsAltDown(),
		InKeyEvent.GetModifierKeys().IsShiftDown(),
		InKeyEvent.GetModifierKeys().IsCommandDown());

	TPair<int, int> FoundScopeIndex(-1, -1);
	for (TPair<int,int> ScopeIndex : PendingPotentialHotkeys) {
		if (IsValidScopeIndex(ScopeIndex) == false)
			continue;
		const FGSHotkeyAction& Action = GetHotkey(ScopeIndex).Action;
		if (Action.DefaultKey == InKeyEvent.GetKey()) {
			if (Action.DefaultModifiers == ActiveModifiers) {
				FoundScopeIndex = ScopeIndex;
				break;
			}
		}
	}

	bool bConsumed = false;
	if ( IsValidScopeIndex(FoundScopeIndex) )
	{
		const FGSHotkeyAction& Action = GetHotkey(FoundScopeIndex).Action;
		if (Action.CanExecuteActionF()) {
			Action.ExecuteActionF();
			bConsumed = true;
		}
	}

	bInPendingHotkey = false;
	PendingPotentialHotkeys.Reset();
	return bConsumed;
}



void UGSHotkeySubsystem::EnumerateByKey(FKey Key, TFunctionRef<void(TPair<int,int> ScopeIndex, const FGSHotkeyAction&)> EnumerateF) const
{
	int NumScopes = ScopeStack.Num();
	for (int j = NumScopes - 1; j >= 0; --j) {
		const FHotkeyScope& Scope = ScopeStack[j];
		int N = Scope.RegisteredActions.Num();
		for (int i = 0; i < N; ++i) {
			if (Scope.RegisteredActions[i]->Action.DefaultKey == Key)
				EnumerateF(TPair<int, int>(j,i), Scope.RegisteredActions[i]->Action);
		}
	}

}


void UGSHotkeySubsystem::EnumerateScopes(TFunctionRef<void(FString, int)> ScopeCallback,
	TFunctionRef<void(const FGSHotkeyAction&, const FText& GroupName)> HotkeyCallback) const
{
	int NumScopes = ScopeStack.Num();
	for (int j = NumScopes - 1; j >= 0; --j) {
		const FHotkeyScope& Scope = ScopeStack[j];
		int N = Scope.RegisteredActions.Num();
		if (N == 0)
			continue;

		ScopeCallback(Scope.Name, j);

		for (int i = 0; i < N; ++i)
			HotkeyCallback(Scope.RegisteredActions[i]->Action, Scope.RegisteredActions[i]->HotkeyGroup);
	}
}




int UGSHotkeySubsystem::RegisterHotkey(
	FString ActionName, 
	FKey Key, EModifierKey::Type Modifiers,
	TUniqueFunction<void()> ExecuteActionF,
	TUniqueFunction<bool()> CanExecuteF,
	FText UIShortName, FText UIDescription,
	EGSHotkeyFlags Flags,
	const void* SourceObject)
{
	FGSHotkeyAction Tmp;
	Tmp.ActionName = ActionName;
	Tmp.UIShortName = UIShortName;
	Tmp.UIDescription = UIDescription;
	Tmp.DefaultKey = Key;
	Tmp.DefaultModifiers = Modifiers;
	Tmp.Flags = Flags;
	Tmp.CanExecuteActionF = MoveTemp(CanExecuteF);
	Tmp.ExecuteActionF = MoveTemp(ExecuteActionF);
	return RegisterHotkey(MoveTemp(Tmp), SourceObject);
}


int UGSHotkeySubsystem::RegisterHotkey(FGSHotkeyAction&& Action, const void* SourceObject)
{
	ensure(ScopeStack.Num() > 0);
	FHotkeyScope& CurScope = ScopeStack.Last();

	// check for conflicts?

	TSharedPtr<FHotkeyWithID> NewItem = MakeShared<FHotkeyWithID>();
	NewItem->Action = MoveTemp(Action);
	NewItem->Identifier = IDGenerator++;
	NewItem->SourceObject = SourceObject;
	NewItem->HotkeyGroup = ActiveGroup;
	CurScope.RegisteredActions.Add(NewItem);

	return NewItem->Identifier;
}

bool UGSHotkeySubsystem::UnregisterHotkeyByID(int ID)
{
	for (int si = ScopeStack.Num() - 1; si >= 0; --si) {
		FHotkeyScope& CurScope = ScopeStack[si];
		int32 Index = CurScope.RegisteredActions.IndexOfByPredicate([&](const TSharedPtr<FHotkeyWithID>& Obj) { return Obj->Identifier == ID; });
		if (Index != INDEX_NONE) {
			CurScope.RegisteredActions.RemoveAt(Index);
			return true;
		}
	}
	return false;
}

void UGSHotkeySubsystem::UnregisterBySourceObject(const void* SourceObject)
{
	ensure(ScopeStack.Num() > 0);
	FHotkeyScope& CurScope = ScopeStack.Last();

	for (int k = 0; k < CurScope.RegisteredActions.Num(); ++k) {
		if (CurScope.RegisteredActions[k]->SourceObject == SourceObject) {
			CurScope.RegisteredActions.RemoveAt(k);
			k--;
		}
	}
}


void UGSHotkeySubsystem::RegisterToolHotkeys(UInteractiveTool* Tool)
{
	FText ToolName = Tool->GetToolInfo().ToolDisplayName;
	FText ToolSuffix = LOCTEXT("ToolSuffix", " Tool");
	FString ToolNameString = ToolName.ToString();
	FString Suffix = ToolSuffix.ToString();
	if (ToolNameString.EndsWith(Suffix) == false)
		ToolNameString += Suffix;

	PushScope(ToolNameString);

	FInteractiveToolActionSet* ToolActionSet = Tool->GetActionSet();
	TArray<FInteractiveToolAction> ToolActions;
	ToolActionSet->CollectActions(ToolActions);
	for (FInteractiveToolAction& ToolAction : ToolActions)
	{
		FGSHotkeyAction Hotkey;
		Hotkey.ActionName = ToolAction.ActionName;
		Hotkey.UIShortName = ToolAction.ShortName;
		Hotkey.UIDescription = ToolAction.Description;
		Hotkey.DefaultModifiers = ToolAction.DefaultModifiers;
		Hotkey.DefaultKey = ToolAction.DefaultKey;
		//Hotkey.CanExecuteActionF		// not currently supported by ITF...always can execute
		Hotkey.ExecuteActionF = ToolAction.OnAction;

		int idx;
		if (Hotkey.ActionName.FindChar('|', idx)) {
			FString GroupName = Hotkey.ActionName.Left(idx);
			// argh need to get proper FText in here somehow...
			SetActiveScopeGroup(FText::FromString(GroupName));
			Hotkey.ActionName = Hotkey.ActionName.Mid(idx + 1);
		}

		RegisterHotkey(MoveTemp(Hotkey), Tool);
	}
}

void UGSHotkeySubsystem::UnregisterToolHotkeys(const UInteractiveTool* Tool)
{
	// not really necessary if we are popping scope...
	UnregisterBySourceObject(Tool);

	PopScope();
}


void UGSHotkeySubsystem::PushScope(FString Name)
{
	FHotkeyScope NewScope;
	NewScope.Name = Name;
	ScopeStack.Add(NewScope);
	ActiveGroup = FText::GetEmpty();
}
void UGSHotkeySubsystem::PopScope()
{
	ScopeStack.Pop(EAllowShrinking::No);

	ensureMsgf(ScopeStack.Num() > 0, TEXT("Mismatched UGSHotkeySubsystem::PushScope/PopScope()"));
}

void UGSHotkeySubsystem::SetActiveScopeGroup(FText Group)
{
	ActiveGroup = Group;
}

#undef LOCTEXT_NAMESPACE