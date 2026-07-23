#pragma once

#include "Tools/CreateModelGridTool.h"

#include "RuntimeCreateModelGridTool.generated.h"


UCLASS()
class RUNTIMETOOLSSYSTEM_API URuntimeCreateModelGridToolBuilder : public UCreateModelGridToolBuilder
{
	GENERATED_BODY()
public:
	virtual UCreateModelGridTool* CreateNewToolOfType(const FToolBuilderState& SceneState) const override;
};



UCLASS()
class RUNTIMETOOLSSYSTEM_API URuntimeCreateModelGridTool
	: public UCreateModelGridTool
{
	GENERATED_BODY()
public:
	virtual void OnCreateNewModelGrid(GS::ModelGrid&& SourceGrid) override;
};
