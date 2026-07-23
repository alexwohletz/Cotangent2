// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "coreclr_delegates.h"	// only including for CORECLR_DELEGATE_CALLTYPE which is either stdcall or nothing...could repalce?
#include "init_csharp.h"		// todo rename or move type or something


namespace GSI
{

#pragma pack(push, 4)
struct PackedMeshCS
{
	void* Buffer = nullptr;
	uint64_t TotalBytes = 0;
};
#pragma pack(pop)


#pragma pack(push, 4)
struct CallbackParams
{
	void* PointerA = nullptr;
	void* PointerB = nullptr;
	void* PointerC = nullptr;
	int64_t ValueA = 0;
	int64_t ValueB = 0;
	int64_t ValueC = 0;
};
#pragma pack(pop)

typedef void (*ReadMeshCallbackFunc_fn)(PackedMeshCS mesh, CallbackParams callerParams);





#pragma pack(push, 4)
struct AutoRepairMeshOptionsCS
{
	int32_t bValidateInputMesh = 1;

	double RepairTolerance = 1e-06;
	double MinEdgeLengthTol = 0.0001;
	int32_t ErosionIterations = 5;
	int32_t RemoveMode = 0;      // 0 = None, 1 = Interior, 2 = Occluded
};
#pragma pack(pop)


typedef void (CORECLR_DELEGATE_CALLTYPE* AutoRepairMesh_fn)(PackedMeshCS InputMesh, ReadMeshCallbackFunc_fn ReturnMeshCallback, CallbackParams CallerParams, AutoRepairMeshOptionsCS* Options, int* CancelFlag);



struct MeshOpFunctions
{
	static AutoRepairMesh_fn AutoRepairMesh;

	static void InitializeFunctions(const GS::CSharpHostContext& Context);
};



}