#include "MeshScene/SceneHistoryManager.h"


bool FChangeHistoryRecord::HasExpired() const
{
	return ChangeWrapper->Change->HasExpired(TargetObject);
}

bool FChangeHistoryTransaction::HasExpired() const
{
	for (const FChangeHistoryRecord& Record : Records)
	{
		if (Record.HasExpired() == false)
		{
			return false;
		}
	}
	return true;
}


void USceneHistoryManager::BeginTransaction(const FText& Description)
{
	if (BeginTransactionDepth != 0)
	{
		BeginTransactionDepth++;
		return;
	}
	else
	{
		TruncateHistory();

		ActiveTransaction = FChangeHistoryTransaction();
		ActiveTransaction.Description = Description;

		BeginTransactionDepth++;
	}
}


void USceneHistoryManager::EndTransaction()
{
	if (ensure(BeginTransactionDepth > 0) == false) return;

	BeginTransactionDepth--;

	if (BeginTransactionDepth == 0)
	{
		if (ActiveTransaction.Records.Num() > 0)
		{
			Transactions.Add(MoveTemp(ActiveTransaction));
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[EndTransaction] Empty Transaction Record!"));
		}

		ActiveTransaction = FChangeHistoryTransaction();

		CurrentIndex = Transactions.Num();
	}
}


void USceneHistoryManager::TruncateHistory()
{
	// truncate history if we are in undo step
	if (CurrentIndex < Transactions.Num())
	{
		Transactions.SetNum(CurrentIndex);
	}
}

void USceneHistoryManager::ResetHistory()
{
	Transactions.Reset();
	CurrentIndex = 0;
	SceneModificationCounter = 0;
}


void USceneHistoryManager::CompactHistory()
{
	// Don't touch the history while a Transaction is being built.
	if (BeginTransactionDepth > 0)
		return;

	// Two-pointer compaction: keep non-expired Transactions in place, and for every
	// expired Transaction dropped from before the cursor, shift CurrentIndex down by one
	// so it keeps pointing at the same logical undo/redo position.
	int32 NewCurrentIndex = CurrentIndex;
	int32 WriteIdx = 0;
	for (int32 ReadIdx = 0; ReadIdx < Transactions.Num(); ++ReadIdx)
	{
		if (Transactions[ReadIdx].HasExpired())
		{
			if (ReadIdx < CurrentIndex)
				NewCurrentIndex--;
		}
		else
		{
			if (WriteIdx != ReadIdx)
				Transactions[WriteIdx] = MoveTemp(Transactions[ReadIdx]);
			WriteIdx++;
		}
	}

	if (WriteIdx < Transactions.Num())
		Transactions.SetNum(WriteIdx);

	CurrentIndex = FMath::Clamp(NewCurrentIndex, 0, Transactions.Num());
}


void USceneHistoryManager::AppendChange(UObject* TargetObject, TUniquePtr<FCommandChange> Change, const FText& Description, bool bIsSceneModificationChange)
{
	FString ChangeName = Change->ToString();
	//UE_LOG(LogTemp, Warning, TEXT("[AppendChange] %s"), *ChangeName);

	// This is a hack...currently the Gizmo system usage directly emits changes to the TransactionsAPI implementation,
	// which update the Actor transform (actually it seems like what happens is the change is bound to the UTransformProxy...
	// which is probably being kept alive by the .Transactions array, and forwarding transform updates on undo/redo!!!).
	// So we have no way to know when it happens and redirect to our TransactionsAPI.AppendChangeExt() function that 
	// has the scene-modified flag
	if (ChangeName.Compare(TEXT("FTransformProxyChange")) == 0)
		bIsSceneModificationChange = true;

	bool bAutoCloseTransaction = false;
	if (ensure(BeginTransactionDepth > 0) == false)
	{
		BeginTransaction(Description);
		bAutoCloseTransaction = true;
	}

	FChangeHistoryRecord Record;
	Record.TargetObject = TargetObject;
	Record.Description = Description;
	Record.ChangeWrapper = MakeShared<FChangeHistoryRecord::FChangeWrapper>();
	Record.ChangeWrapper->Change = MoveTemp(Change);
	Record.bIsSceneModificationChange = bIsSceneModificationChange;
	if (bIsSceneModificationChange)
		SceneModificationCounter++;

	UE_LOG(LogTemp, Warning, TEXT("[HISTORY] %s"), *Record.Description.ToString());

	ActiveTransaction.Records.Add(MoveTemp(Record));

	if (bAutoCloseTransaction)
	{
		EndTransaction();
	}
}




void USceneHistoryManager::Undo()
{
	int32 NumReverted = 0;
	while (CurrentIndex > 0)
	{
		CurrentIndex = CurrentIndex - 1;
		UE_LOG(LogTemp, Warning, TEXT("[UNDO] %s"), *Transactions[CurrentIndex].Description.ToString());

		// if entire transaction has expired, it is effectively a no-op and so we will continue to Undo()
		bool bContinue = Transactions[CurrentIndex].HasExpired();

		const TArray<FChangeHistoryRecord>& Records = Transactions[CurrentIndex].Records;
		for (int32 k = Records.Num() - 1; k >= 0; --k)
		{
			const FChangeHistoryRecord& Record = Records[k];
			if (Record.TargetObject)
			{
				// if nested Change has expired, skip it
				if (Record.HasExpired())
					continue;

				Record.ChangeWrapper->Change->Revert(Record.TargetObject);
				if (Record.bIsSceneModificationChange)
					SceneModificationCounter--;
			}
			NumReverted++;
		}

		if (!bContinue)
		{
			return;
		}
	}

	if (NumReverted > 0)
	{
		OnHistoryStateChange.Broadcast();
	}
}

void USceneHistoryManager::Redo()
{
	int32 NumApplied = 0;
	while (CurrentIndex < Transactions.Num())
	{
		// if entire transaction has expired, it is effectively a no-op and so we will continue to Redo()
		bool bContinue = Transactions[CurrentIndex].HasExpired();

		const TArray<FChangeHistoryRecord>& Records = Transactions[CurrentIndex].Records;
		for (int32 k = 0; k < Records.Num(); ++k)
		{
			const FChangeHistoryRecord& Record = Records[k];
			if (Record.TargetObject)
			{
				// if nested Change has expired, skip it
				if (Record.HasExpired())
					continue;

				Record.ChangeWrapper->Change->Apply(Record.TargetObject);
				if (Record.bIsSceneModificationChange)
					SceneModificationCounter++;
			}
			++NumApplied;
		}

		UE_LOG(LogTemp, Warning, TEXT("[REDO] %s"), *Transactions[CurrentIndex].Description.ToString());
		CurrentIndex = CurrentIndex + 1;

		if (!bContinue)
		{
			return;
		}
	}

	if (NumApplied > 0)
	{
		OnHistoryStateChange.Broadcast();
	}
}


int USceneHistoryManager::GetSceneModificationCount() const
{
	return SceneModificationCounter;
}



void USceneHistoryManager::EnumerateTransactions(TFunctionRef<void(const FChangeHistoryTransaction&)> Func) const
{
	for (const FChangeHistoryTransaction& Txn : Transactions)
	{
		Func(Txn);
	}
}


void USceneHistoryManager::DebugPrint() const
{
	UE_LOG(LogTemp, Warning, TEXT("==== HISTORY (CurrentIdx=%d) ===="), CurrentIndex);
	for (int i = 0; i < Transactions.Num(); ++i) {
		const FChangeHistoryTransaction& Txn = Transactions[i];
		bool bIsCurrent = (CurrentIndex == i);
		UE_LOG(LogTemp, Warning, TEXT("%s[%2d]: %s %s"), (bIsCurrent?TEXT("*"):TEXT(" ")), i, *Txn.Description.ToString(), (Txn.HasExpired()?TEXT("(Expired)"):TEXT("")) );
		for (int j = 0; j < Txn.Records.Num(); ++j) {
			const FChangeHistoryRecord& Rec = Txn.Records[j];
			UE_LOG(LogTemp, Warning, TEXT("   [%2d]: %s %s"), j, *Rec.Description.ToString(), (Rec.HasExpired() ? TEXT("(Expired)") : TEXT("")) );
		}
	}
}