#include "RuntimeToolsFramework/RuntimeModelingObjectsCreationAPI.h"
#include "InteractiveToolsContext.h"
#include "ContextObjectStore.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/DynamicMeshSO.h"

using namespace UE::Geometry;


URuntimeModelingObjectsCreationAPI* URuntimeModelingObjectsCreationAPI::Register(UInteractiveToolsContext* ToolsContext)
{
	check(ToolsContext);

	if ( URuntimeModelingObjectsCreationAPI* CreationAPI = ToolsContext->ContextObjectStore->FindContext<URuntimeModelingObjectsCreationAPI>() )
	{
		return CreationAPI;
	}
	auto NewCreationAPI = NewObject<URuntimeModelingObjectsCreationAPI>(ToolsContext);
	ToolsContext->ContextObjectStore->AddContextObject(NewCreationAPI);
	return NewCreationAPI;
}


bool URuntimeModelingObjectsCreationAPI::Deregister(UInteractiveToolsContext* ToolsContext)
{
	check(ToolsContext);

	if (URuntimeModelingObjectsCreationAPI* FoundAPI = ToolsContext->ContextObjectStore->FindContext<URuntimeModelingObjectsCreationAPI>() )
	{
		ToolsContext->ContextObjectStore->RemoveContextObject(FoundAPI);
		return true;
	}
	return false;
}


FCreateMeshObjectResult URuntimeModelingObjectsCreationAPI::CreateMeshObject(const FCreateMeshObjectParams& CreateMeshParams)
{
	// create new SceneObject
	UDynamicMeshSO* SceneObject = UGSSceneSubsystem::Get()->CreateNewMeshSceneObject([&](UDynamicMeshSO& NewMeshSO)
	{
		// initialize the mesh, depending on whether we were passed a FMeshDescription or a FDynamicMesh3
		if (CreateMeshParams.MeshType == ECreateMeshObjectSourceMeshType::MeshDescription)
		{
			NewMeshSO.Initialize(CreateMeshParams.TargetWorld, &CreateMeshParams.MeshDescription.GetValue());
		}
		else
		{
			NewMeshSO.Initialize(CreateMeshParams.TargetWorld, &CreateMeshParams.DynamicMesh.GetValue());
		}

		NewMeshSO.SetTransform(CreateMeshParams.Transform);

		NewMeshSO.EditName([&](FGSObjectName& EditName) {
			EditName.BaseName = CreateMeshParams.BaseName;
		});
	});

	// return the created Actor/Component
	FCreateMeshObjectResult Result;
	Result.ResultCode = ECreateModelingObjectResult::Ok;
	Result.NewActor = SceneObject->GetActor();
	Result.NewComponent = SceneObject->GetMeshComponent();
	return Result;
}


FCreateTextureObjectResult URuntimeModelingObjectsCreationAPI::CreateTextureObject(const FCreateTextureObjectParams& CreateTexParams)
{
	check(false);		// not supported!
	return FCreateTextureObjectResult{ ECreateModelingObjectResult::Failed_InvalidTexture };
}