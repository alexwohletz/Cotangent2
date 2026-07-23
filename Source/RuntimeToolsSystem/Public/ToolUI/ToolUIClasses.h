#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "ToolUIClasses.generated.h"

class URuntimeCreateModelGridTool;
class UModelGridEditorTool;
class UGSMeshBooleanTool;
class UGSRemeshMeshTool;
class UGSDynamicMeshSculptTool;
class UGSAddBoxPrimitiveTool;
class UGSAppExportMeshesTool;
class UGSMakeSolidTool;
class UGSPlaneCutTool;
class UGSTriSelectTool;
class UGSMeshAutoRepairTool;
namespace GS { class WidgetScene; class ControlPanel; class Toolbar; }


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSCreateModelGridToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		URuntimeCreateModelGridTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSMeshBooleanToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		UGSMeshBooleanTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAddBoxPrimitiveToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		UGSAddBoxPrimitiveTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSDynamicMeshSculptToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		UGSDynamicMeshSculptTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSRemeshMeshToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		UGSRemeshMeshTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);

	static bool bShowAdvanced;
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSMakeSolidToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		UGSMakeSolidTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);
};


UCLASS(MinimalAPI)
class UGSMeshAutoRepairToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		UGSMeshAutoRepairTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSPlaneCutToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		UGSPlaneCutTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);
};

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSTriSelectToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		UGSTriSelectTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);
};

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSExportMeshesToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		UGSAppExportMeshesTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);
};