#pragma once

#include "InteractiveToolManager.h"
#include "Misc/EnumClassFlags.h"

#include "GSToolManager.generated.h"

// Bitset of which tab/category a registered tool belongs to. A tool may belong
// to multiple categories simultaneously (e.g. Model | Texture).
enum class EGSToolType : uint8
{
	None	= 0,
	Model	= 1 << 0,
	Texture	= 1 << 1,
};
ENUM_CLASS_FLAGS(EGSToolType);

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSToolManager : public UInteractiveToolManager
{
	GENERATED_BODY()
public:
	// argh, this is protected in UInteractiveToolManager so it can't be called from custom context setup in URuntimeToolsFrameworkSubsystem!
	virtual void InitializeExt(IToolsContextQueriesAPI* QueriesAPI, IToolsContextTransactionsAPI* TransactionsAPI, UInputRouter* InputRouter);


	virtual void RegisterToolTypeExt(
		const UInteractiveTool* ToolCDO,
		const FString& Identifier,
		UInteractiveToolBuilder* Builder,
		EGSToolType ToolType = EGSToolType::Model,
		int ToolPriority = 0);


	struct FToolInfoExt
	{
		const UInteractiveTool* ToolCDO;
		FString Identifier;
		EGSToolType ToolType = EGSToolType::Model;
		int ToolPriority = 0;
	};

	void EnumerateTools(TFunctionRef<void(const FToolInfoExt&)> ToolFunc)
	{
		for (auto Info : AvailableTools)
			ToolFunc(Info);
	}

protected:
	TArray<FToolInfoExt> AvailableTools;

};