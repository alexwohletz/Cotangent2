#include "MeshOps/AutoRepairMesh.h"
#include "MeshOps/MeshOpsInternal.h"
#include "GSCSharpSubsystem.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "GeometryBuffers/ToDynamicMesh.h"
using namespace UE::Geometry;




static FDynamicMesh3 BadGlobalMesh;


static void gs_read_mesh_callback(GSI::PackedMeshCS mesh, GSI::CallbackParams callbackParams)  // ReadMeshCallbackFunc_fn
{
    FDynamicMesh3 ResultMesh;
    bool bOK = GeometryBuffers::ToDynamicMesh(mesh.Buffer, ResultMesh);
    if (bOK)
    {
        if (ensure(callbackParams.PointerA != nullptr)) {
            FDynamicMesh3* OutputMesh = (FDynamicMesh3*)callbackParams.PointerA;
            *OutputMesh = MoveTemp(ResultMesh);
        }
    }
}



bool GS::AutoRepairMesh(
    const FDynamicMesh3& InputMesh, 
    FDynamicMesh3& OutputMesh,
    const AutoRepairMeshOptions& Options)
{
    // for now we need this - C# libraries are only initialized when actually used,
    // and we have no top-level way to do that. If the C# runtime failed to come up,
    // LazyInitialize() returns false (and has surfaced an error dialog to the user); bail
    // rather than invoke through a null function binding.
    if (!UGSCSharpSubsystem::LazyInitialize())
        return false;

    TArray<uint8_t> InputMeshBuffer; bool bWasCompacted = false;
    GeometryBuffers::DynamicMeshToBuffer(InputMesh, InputMeshBuffer, bWasCompacted);

    GSI::PackedMeshCS InputMeshCS;
    InputMeshCS.Buffer = (void*)&InputMeshBuffer[0];
    InputMeshCS.TotalBytes = InputMeshBuffer.Num();

    GSI::AutoRepairMeshOptionsCS OptionsCS;
    OptionsCS.bValidateInputMesh = 1;
    OptionsCS.RepairTolerance = Options.RepairTolerance;
    OptionsCS.MinEdgeLengthTol = Options.MinEdgeLengthTol;
    OptionsCS.ErosionIterations = Options.ErosionIterations;
    OptionsCS.RemoveMode = Options.RemoveMode;

    int CancelFlag = 0;

    GSI::CallbackParams CallerParamsCS;
    CallerParamsCS.PointerA = &OutputMesh;

    GSI::MeshOpFunctions::AutoRepairMesh(InputMeshCS, &gs_read_mesh_callback, CallerParamsCS, &OptionsCS, &CancelFlag);
    
    return true;
}