#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "EditModelGridToolUI.generated.h"

class URuntimeCreateModelGridTool;
class UModelGridEditorTool;
class URuntimeMeshBooleanTool;
class UGSAddBoxPrimitiveTool;
namespace GS { class WidgetScene; class ControlPanel; class Toolbar; }


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSModelGridEditorToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual void Initialize(
		UModelGridEditorTool* Tool,
		std::shared_ptr<GS::ControlPanel> settingsPanel);

	virtual void EnumerateAdditionalTopLevelWidgets(
		TFunctionRef<void(std::shared_ptr<GS::Widget>, const GS::TopLevelWidgetConfig&)> AddWidgetFunc) override;

protected:
	std::shared_ptr<GS::Toolbar> SubToolsPalette;
	void MakeSubToolsPalette(UModelGridEditorTool* Tool);
};