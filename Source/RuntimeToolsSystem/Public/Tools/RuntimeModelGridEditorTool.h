#pragma once

#include "Tools/ModelGridEditorTool.h"
#include "Engine/World.h"
#include "GridActor/ModelGridActor.h"
#include "EngineUtils.h"
#include "InteractiveToolManager.h"

#include "RuntimeModelGridEditorTool.generated.h"

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSModelGridEditorToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

public:
	static AGSModelGridActor* FindSuitableGridActor(const FToolBuilderState& SceneState) {
		if (SceneState.SelectedActors.Num() == 1) {
			if (AGSModelGridActor* Actor = Cast<AGSModelGridActor>(SceneState.SelectedActors[0]))
				return Actor;
		}

		for (TActorIterator<AGSModelGridActor> ActorItr(SceneState.World); ActorItr; ++ActorItr)
		{
			return *ActorItr;
		}

		return nullptr;
	}

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override
	{
		return (FindSuitableGridActor(SceneState) != nullptr);
	}

	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override
	{
		UModelGridEditorTool* Tool = NewObject<UModelGridEditorTool>(SceneState.ToolManager);
		Tool->SetTargetWorld(SceneState.World);

		AGSModelGridActor* FoundActor = FindSuitableGridActor(SceneState);
		if ( FoundActor != nullptr )
			Tool->SetExistingActor(FoundActor);

		return Tool;
	}
};

