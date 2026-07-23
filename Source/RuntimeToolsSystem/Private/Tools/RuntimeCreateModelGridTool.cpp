#include "Tools/RuntimeCreateModelGridTool.h"

#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/ModelGridSO.h"

#include "InteractiveToolManager.h"

using namespace GS;
using namespace UE::Geometry;


UCreateModelGridTool* URuntimeCreateModelGridToolBuilder::CreateNewToolOfType(const FToolBuilderState& SceneState) const
{
	return NewObject<URuntimeCreateModelGridTool>(SceneState.ToolManager);
}


void URuntimeCreateModelGridTool::OnCreateNewModelGrid(GS::ModelGrid&& SourceGrid)
{
	// this function emits a change for new object so we want to use initializer rather than do it afterwards...
	// (todo maybe that is not the best way to handle this??)
	UModelGridSO* NewGridSO = UGSSceneSubsystem::Get()->CreateNewGridSceneObject([&](UModelGridSO& InitializeSO) {

		InitializeSO.ReplaceGrid(MoveTemp(SourceGrid));

		// todo: this isn't being saved/transacted, is it?
		FFrame3d NewGridFrame = this->GridFrame;		// from parent class...maybe should be a parameter?
		InitializeSO.SetTransform(GridFrame.ToFTransform());
	});

}

