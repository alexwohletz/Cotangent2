#include "MeshOps/MeshOpsInternal.h"

#include "init_csharp.h"

using namespace GSI;

// string macro for GS::string_t
#ifdef PLATFORM_WINDOWS
#define STR(s) L ## s
#else
#define STR(s) s
#endif

AutoRepairMesh_fn GSI::MeshOpFunctions::AutoRepairMesh = nullptr;

void GSI::MeshOpFunctions::InitializeFunctions(const GS::CSharpHostContext& Context)
{
	AutoRepairMesh = (AutoRepairMesh_fn)find_function_via_delegate(Context, 
		STR("GSToolCoreSharp"), STR("GSToolCore"), STR("GSMeshOps"), STR("AutoRepairMesh"), STR("AutoRepairMesh_defn"));
}