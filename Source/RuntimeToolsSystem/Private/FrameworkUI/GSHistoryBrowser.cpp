#include "FrameworkUI/GSHistoryBrowser.h"
#include "WidgetModel/GSUIControlPanel.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "MeshScene/SceneHistoryManager.h"

#include "imgui.h"


void UGSHistoryBrowser::Initialize()
{
	ControlPanel = std::make_shared<GS::ControlPanel>("History");
	ControlPanel->SetAllowCollapse(true);
	ControlPanel->SetShowCloseButton(true);

	HistoryTreeWidget = std::make_shared<GSHistoryTreeWidget>();
	ControlPanel->AddWidget(HistoryTreeWidget);
}

std::shared_ptr<GS::Widget> UGSHistoryBrowser::GetWidget() const
{
	return ControlPanel;
}


namespace
{
	// FCommandChange::ToString() is the only built-in identifier on the change object.
	// Guard the wrapper chain since records may be partially built / changes moved-from.
	static FString GetChangeTypeName(const FChangeHistoryRecord& Record)
	{
		if (Record.ChangeWrapper.IsValid() && Record.ChangeWrapper->Change.IsValid())
			return Record.ChangeWrapper->Change->ToString();
		return TEXT("(null change)");
	}

	static FString GetTargetObjectName(const FChangeHistoryRecord& Record)
	{
		if (Record.TargetObject == nullptr)
			return TEXT("(null)");
		return FString::Printf(TEXT("%s  [%s]"),
			*Record.TargetObject->GetName(),
			*Record.TargetObject->GetClass()->GetName());
	}

	// Mirror the guard the Undo/Redo loops use before calling HasExpired() (which
	// dereferences ChangeWrapper->Change and is passed TargetObject).
	static bool IsRecordExpired(const FChangeHistoryRecord& Record)
	{
		if (Record.TargetObject == nullptr
			|| Record.ChangeWrapper.IsValid() == false
			|| Record.ChangeWrapper->Change.IsValid() == false)
		{
			return false;
		}
		return Record.HasExpired();
	}
}


void GSHistoryTreeWidget::DrawImmediate(GS::EWidgetBackend backendType)
{
	check(backendType == GS::EWidgetBackend::ImGui);

	USceneHistoryManager* History = nullptr;
	if (URuntimeToolsFrameworkSubsystem* ToolsSystem = URuntimeToolsFrameworkSubsystem::Get())
		History = ToolsSystem->GetSceneHistory();
	if (History == nullptr)
	{
		ImGui::TextDisabled("(no scene history manager)");
		return;
	}

	const int32 CurrentIndex = History->GetCurrentIndex();
	ImGui::Text("%d transaction(s), current index = %d",
		History->GetNumTransactions(), CurrentIndex);
	ImGui::Separator();

	const ImVec4 UndoneColor(0.55f, 0.55f, 0.55f, 1.0f);	// transactions that have been Undo()'d
	const ImVec4 ExpiredColor(0.90f, 0.55f, 0.55f, 1.0f);
	const ImVec4 CursorColor(0.40f, 0.85f, 0.45f, 1.0f);

	auto DrawCursorMarker = [&](int32 Index)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, CursorColor);
		ImGui::Text("---- current position (index %d) ----", Index);
		ImGui::PopStyleColor();
	};

	int32 TxnIndex = 0;
	History->EnumerateTransactions([&](const FChangeHistoryTransaction& Txn)
	{
		// Draw the undo/redo cursor right before the first un-applied transaction.
		if (TxnIndex == CurrentIndex)
			DrawCursorMarker(CurrentIndex);

		ImGui::PushID(TxnIndex);

		const bool bIsUndone = (TxnIndex >= CurrentIndex);
		const bool bExpired = Txn.HasExpired();

		const FString TxnLabel = FString::Printf(TEXT("[%d] %s  (%d record%s)%s"),
			TxnIndex,
			Txn.Description.IsEmpty() ? TEXT("(no description)") : *Txn.Description.ToString(),
			Txn.Records.Num(), (Txn.Records.Num() == 1 ? TEXT("") : TEXT("s")),
			bExpired ? TEXT("  [expired]") : TEXT(""));

		bool bPushedColor = false;
		if (bExpired)        { ImGui::PushStyleColor(ImGuiCol_Text, ExpiredColor); bPushedColor = true; }
		else if (bIsUndone)  { ImGui::PushStyleColor(ImGuiCol_Text, UndoneColor); bPushedColor = true; }

		const bool bTxnOpen = ImGui::TreeNodeEx("##txn", ImGuiTreeNodeFlags_SpanAvailWidth,
			"%s", TCHAR_TO_UTF8(*TxnLabel));

		if (bPushedColor)
			ImGui::PopStyleColor();

		if (bTxnOpen)
		{
			for (int32 j = 0; j < Txn.Records.Num(); ++j)
			{
				const FChangeHistoryRecord& Rec = Txn.Records[j];
				ImGui::PushID(j);

				const bool bRecExpired = IsRecordExpired(Rec);
				const FString RecLabel = FString::Printf(TEXT("[%d] %s%s%s"),
					j,
					Rec.Description.IsEmpty() ? TEXT("(no description)") : *Rec.Description.ToString(),
					Rec.bIsSceneModificationChange ? TEXT("  [scene-mod]") : TEXT(""),
					bRecExpired ? TEXT("  [expired]") : TEXT(""));

				if (ImGui::TreeNodeEx("##rec", ImGuiTreeNodeFlags_SpanAvailWidth,
					"%s", TCHAR_TO_UTF8(*RecLabel)))
				{
					ImGui::BulletText("Target: %s", TCHAR_TO_UTF8(*GetTargetObjectName(Rec)));
					ImGui::BulletText("Change: %s", TCHAR_TO_UTF8(*GetChangeTypeName(Rec)));
					ImGui::TreePop();
				}

				ImGui::PopID();
			}
			ImGui::TreePop();
		}

		ImGui::PopID();
		++TxnIndex;
	});

	// Cursor sits at the very end (nothing has been undone).
	if (CurrentIndex >= TxnIndex)
		DrawCursorMarker(CurrentIndex);

	if (TxnIndex == 0)
		ImGui::TextDisabled("(history is empty)");
}
