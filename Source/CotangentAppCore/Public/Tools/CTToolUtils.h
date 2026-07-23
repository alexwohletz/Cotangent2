#pragma once

#include "HAL/Platform.h"
#include "Tools/GSToolUtils.h"

#define GS_API COTANGENTAPPCORE_API

class UDynamicMeshSO;
class UMaterialInterface;
class UPreviewMesh;
class UMeshWireframeComponent;

namespace GS
{
	enum class ECurrentMeshSOTargetState
	{
		NoMeshes,
		SingleMesh,
		SingleMeshWithSelection,
		MultipleMeshes
	};
	GS_API ECurrentMeshSOTargetState
	GetCurrentMeshTargetState(int* NumMeshesOut = nullptr);

	//! returns single selection *or* single mesh if scene only contains one
	GS_API UDynamicMeshSO*
	GetSingleTargetMeshSO();

	GS_API TArray<UDynamicMeshSO*> 
	GetTargetMeshSOs();

	GS_API UMaterialInterface*
	GetStandardSectionPlaneMaterial();





	GS_API UMeshWireframeComponent*
	CreateWireframeComponentForPreview(UPreviewMesh* PreviewMesh);

}

#undef GS_API