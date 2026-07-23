#include "RuntimeToolsFramework/GSToolManager.h"


void UGSToolManager::InitializeExt(IToolsContextQueriesAPI* queriesAPI, IToolsContextTransactionsAPI* transactionsAPI, UInputRouter* inputRouter)
{
	UInteractiveToolManager::Initialize(queriesAPI, transactionsAPI, inputRouter);
}


void UGSToolManager::RegisterToolTypeExt(
	const UInteractiveTool* ToolCDO, const FString& Identifier,
	UInteractiveToolBuilder* Builder,
	EGSToolType ToolType,
	int ToolPriority)
{
	UInteractiveToolManager::RegisterToolType(Identifier, Builder);

	FToolInfoExt ExtInfo;
	ExtInfo.ToolCDO = ToolCDO;
	ExtInfo.Identifier = Identifier;
	ExtInfo.ToolType = ToolType;
	ExtInfo.ToolPriority = ToolPriority;
	AvailableTools.Add(ExtInfo);
}