#include "FrameworkUI/GSAcceptCancelPanel.h"

#include "InteractiveTool.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "RuntimeToolsFramework/GSToolManager.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"

#include "WidgetModel/GSUIToolbar.h"
#include "WidgetModel/GSUIActionButton.h"

void UGSAcceptCancelPanel::Initialize()
{
	Toolbar = std::make_shared<GS::Toolbar>("AcceptToolbar");
	CurToolbarState = EState::NoActiveTool;
	Toolbar->SetIsVisible(false);
}

std::shared_ptr<GS::Widget> UGSAcceptCancelPanel::GetWidget() const
{
	return Toolbar;
}

void UGSAcceptCancelPanel::Update()
{
	URuntimeToolsFrameworkSubsystem* ToolSubsytem = URuntimeToolsFrameworkSubsystem::Get();
	
	EState SetState = EState::NoActiveTool;
	if (ToolSubsytem->GetActiveTool() != nullptr)
	{
		SetState = ToolSubsytem->IsActiveToolAcceptCancelType() ? EState::AcceptCancelTool : EState::CompleteTool;
	}
	if (SetState == CurToolbarState)
		return;

	CurToolbarState = SetState;
	Toolbar->ClearAll();
	if (CurToolbarState == EState::NoActiveTool) {
		Toolbar->SetIsVisible(false);
		return;
	}

	Toolbar->SetIsVisible(true);

	if (CurToolbarState == EState::CompleteTool)
	{
		GS::ActionButtonPtr CompleteButton = std::make_shared<GS::ActionButton>( "Complete",
			GS::ActionSource::MakeAction(
				[ToolSubsytem]() { ToolSubsytem->CancelOrCompleteActiveTool(); })
		);
		Toolbar->AddWidget(CompleteButton);
	}
	else
	{
		GS::ActionButtonPtr AcceptButton = std::make_shared<GS::ActionButton>("Accept",
			GS::ActionSource::MakeAction(
				[ToolSubsytem]() { ToolSubsytem->AcceptActiveTool(); },
				[ToolSubsytem]() { return ToolSubsytem->CanAcceptActiveTool(); } )
		);
		GS::ActionButtonPtr CancelButton = std::make_shared<GS::ActionButton>("Cancel",
			GS::ActionSource::MakeAction(
				[ToolSubsytem]() { ToolSubsytem->CancelOrCompleteActiveTool(); })
		);

		Toolbar->AddWidget(AcceptButton);
		Toolbar->AddWidget(CancelButton);
	}
}