// Copyright Gradientspace Corp. All Rights Reserved.
#include "init_csharp.h"

#include "Misc/AssertionMacros.h"
#include "Logging/LogMacros.h"
#include "CoreGlobals.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "Generators/SphereGenerator.h"
#include "GeometryBuffers/ToDynamicMesh.h"
using namespace UE::Geometry;

#include <iostream>

// Provided by the AppHost NuGet package and installed as an SDK pack
#include "nethost.h"
// Header files copied from https://github.com/dotnet/core-setup
#include "coreclr_delegates.h"
#include "hostfxr.h"


#ifdef PLATFORM_WINDOWS
#define BUILDING_WITH_WINDOWS
#endif


#ifdef BUILDING_WITH_WINDOWS
#include <windows.h>

#define STR(s) L ## s
#define CH(c) L ## c
#define DIR_SEPARATOR L'\\'
#define string_compare wcscmp

#else
#include <dlfcn.h>
#include <limits.h>

#define STR(s) s
#define CH(c) c
#define DIR_SEPARATOR '/'
#define MAX_PATH PATH_MAX
#define string_compare strcmp

#endif

using string_t = std::basic_string<char_t>;


namespace locals
{
    // some other docs:
    // https://github.com/dotnet/runtime/blob/main/docs/design/features/native-hosting.md
    // https://github.com/dotnet/runtime/blob/main/docs/design/features/hosting-layer-apis.md
    // https://github.com/dotnet/runtime/blob/main/docs/design/features/host-tracing.md

    bool is_hostfxr_initialized = false;

    // Globals to hold hostfxr exports
    hostfxr_initialize_for_runtime_config_fn init_for_config_Func;
    hostfxr_get_runtime_delegate_fn get_delegate_Func;
    hostfxr_close_fn close_Func;

    // Forward declarations
    bool load_hostfxr(const char_t* app);
    load_assembly_and_get_function_pointer_fn find_dotnet_LoadAssemblyAndFindMethod_Func(const char_t* assembly);
    load_assembly_fn find_dotnet_LoadAssembly_Func(const char_t* assembly);
}


//
//void GS::initialize_csharp_test2(std::string BinariesPath)
//{
//    //
//
//    // test
//    string_t root_path = STR("D:\\UEProjects\\UECSharpTests\\Plugins\\CSharpContainerPlugin\\Binaries\\ThirdParty\\CSharpContainerPluginLibrary\\Win64\\");
//    
//
//    // STEP 1: Load HostFxr (Host Framework Resolver) and get exported hosting functions
//    // (some background info: https://www.stevejgordon.co.uk/how-dotnet-muxer-resolves-and-loads-the-hostfxr-library)
//    if (!locals::load_hostfxr(nullptr))
//    {
//        check(false && "Failure: load_hostfxr()");
//        return; // EXIT_FAILURE;
//    }
//
//    // STEP 2: Initialize and start the .NET Core runtime, by finding the function pointer
//    // to the function that can load an assembly and find a C# function/method inside it, and return
//    // a function-pointer to that function
//    // Note there are also more granular functions like load_assembly_fn, load_assembly_bytes_fn and get_function_pointer_fn,
//    // that might be useful and/or more performant?
//    const string_t config_path = root_path + STR("GSToolCoreSharp.runtimeconfig.json");
//
//    load_assembly_and_get_function_pointer_fn LoadAssemblyAndFindMethod_Func = nullptr;
//    LoadAssemblyAndFindMethod_Func = locals::find_dotnet_LoadAssemblyAndFindMethod_Func(config_path.c_str());
//    check(LoadAssemblyAndFindMethod_Func != nullptr && "Failure: find_dotnet_LoadAssemblyAndFindMethod_Func()");
//
//    load_assembly_fn LoadAssembly_Func = nullptr;
//    LoadAssembly_Func = locals::find_dotnet_LoadAssembly_Func(config_path.c_str());
//    check(LoadAssembly_Func != nullptr && "Failure: find_dotnet_LoadAssembly_Func()");
//
//    // STEP 3: Load managed assembly and get function pointer to a managed method
//
//    // test - explicitly load dependent assembly?   shouldn't be needed if deps.json is there...
//    {
//        //const string_t dependent_path = root_path + STR("CSharpDependencyLib.dll");
//        //int retcode = LoadAssembly_Func(dependent_path.c_str(), nullptr, nullptr);
//        //check(retcode == 0 && "Failure: LoadAssembly_Func() for CSharpDependencyLib");
//    }
//
//    // TODO: would debugging work if we loaded from the Debug build directory instead of this copy?
//
//    // our C# DLL path, and our C# type (class) inside that DLL
//    const string_t dotnetlib_path = root_path + STR("GSToolCoreSharp.dll");
//    const char_t* dotnet_type = STR("GSToolCore.GSTest, GSToolCoreSharp");
//
//    //
//    // this is how to call a "standard" function defined like MyCSharpFunc(IntPtr arg, int argLength)
//    // this function can be managed. Anything can be passed as arg/length (eg can pass a ptr to struct, etc)
//    // but those are the only two arguments you get 
//    //
//
//    // find function pointer to function GSToolCore.GSTest.TestFunction() in GSToolCoreSharp.dll
//    component_entry_point_fn GSTest_TestFunction_CSharp = nullptr;
//    int return_code = LoadAssemblyAndFindMethod_Func(
//        dotnetlib_path.c_str(),
//        dotnet_type,
//        STR("TestFunction"),
//        nullptr /*delegate_type_name*/,
//        nullptr,
//        (void**)&GSTest_TestFunction_CSharp);
//    check(return_code == 0 && GSTest_TestFunction_CSharp != nullptr && "Failure: LoadAssemblyAndFindMethod_Func() for GSTest::TestFunction()");
//
//    GSTest_TestFunction_CSharp(nullptr, 0);
//
//
//
//    //
//    // this is how to call an UnmanagedCallersOnly function which can take any kind of standard arguments.
//    // this function is unmanaged (and maybe always unsafe? or can be unsafe anyway).
//    // C# can pass back UnmanagedCallersOnly functions that C++ can then call
//    // (see https://learn.microsoft.com/en-us/dotnet/api/system.runtime.interopservices.unmanagedcallersonlyattribute?view=net-9.0)
//    //
//
//
//    // define function pointer type for managed delegate with non-default signature
//    typedef void (CORECLR_DELEGATE_CALLTYPE* FloatBufferTestF_fn)(float* floatArrayPtr, int NumElements);
//
//    // look up and call GSToolCore.GSTest.FloatBufferTestF()
//    FloatBufferTestF_fn FloatBufferTestF_CSharp = nullptr;
//    return_code = LoadAssemblyAndFindMethod_Func(
//        dotnetlib_path.c_str(),
//        dotnet_type,
//        STR("FloatBufferTestF") /*method_name*/,
//        UNMANAGEDCALLERSONLY_METHOD,
//        nullptr,
//        (void**)&FloatBufferTestF_CSharp);
//    check(return_code == 0 && FloatBufferTestF_CSharp != nullptr && "Failure: LoadAssemblyAndFindMethod_Func() for GSToolCore.GSTest.FloatBufferTestF()");
//
//    float array[3] = {7.0f, 2.0f, 1.f};
//    FloatBufferTestF_CSharp(array, 3);
//
//
//
//    // define function pointer type for managed delegate with non-default signature
//    typedef void (test_callback_fn)(int val);
//    typedef void (CORECLR_DELEGATE_CALLTYPE* CallbackTestF_fn)(test_callback_fn func);
//
//    // look up and call GSToolCore.GSTest.CallbackTestF, using GSToolCore.GSTest.CallbackTestF_Delegate as the signature
//    CallbackTestF_fn CallbackTestF_CSharp = nullptr;
//    return_code = LoadAssemblyAndFindMethod_Func(
//        dotnetlib_path.c_str(),
//        dotnet_type,
//        STR("CallbackTestF") /*method_name*/,
//        STR("GSToolCore.GSTest+CallbackTestF_Delegate, GSToolCoreSharp") /*delegate_type_name*/,
//        nullptr,
//        (void**)&CallbackTestF_CSharp);
//    check(return_code == 0 && CallbackTestF_CSharp != nullptr && "Failure: LoadAssemblyAndFindMethod_Func() for GSToolCore.GSTest.CallbackTestF()");
//    CallbackTestF_CSharp(&test_callback_for_csharp);
//
//}





bool GS::initialize_csharp_context(string_t root_path, string_t config_filename, GS::CSharpHostContext& Context)
{
    Context.root_path = root_path;

    // STEP 1: Load HostFxr (Host Framework Resolver) and get exported hosting functions
    // (some background info: https://www.stevejgordon.co.uk/how-dotnet-muxer-resolves-and-loads-the-hostfxr-library)
    if (!locals::load_hostfxr(nullptr)) {
        ensureMsgf(false, TEXT("Failure: load_hostfxr()"));
        return false;
    }

    // STEP 2: Initialize and start the .NET Core runtime, by finding the function pointer
    // to the function that can load an assembly and find a C# function/method inside it, and return
    // a function-pointer to that function
    // Note there are also more granular functions like load_assembly_fn, load_assembly_bytes_fn and get_function_pointer_fn,
    // that might be useful and/or more performant?
    const string_t config_path = root_path + config_filename;

    Context.LoadAssemblyAndFindMethod_Func = locals::find_dotnet_LoadAssemblyAndFindMethod_Func(config_path.c_str());
    if (!ensureMsgf(Context.LoadAssemblyAndFindMethod_Func != nullptr, TEXT("Failure: find_dotnet_LoadAssemblyAndFindMethod_Func()")))
        return false;

    Context.LoadAssembly_Func = locals::find_dotnet_LoadAssembly_Func(config_path.c_str());
    if (!ensureMsgf(Context.LoadAssembly_Func != nullptr, TEXT("Failure: find_dotnet_LoadAssembly_Func()")))
        return false;

    return true;
}



void* GS::find_function_via_delegate(const CSharpHostContext& Context, 
    string_t library_name, 
    string_t namespace_name, 
    string_t class_name, 
    string_t function_name, 
    string_t signature_delegate_name)
{
    if (library_name.ends_with(STR(".dll"))) {
        ensureMsgf(false, TEXT("GS::find_function_via_delegate: library_name parameter %s should not end with .dll"), WCHAR_TO_TCHAR(library_name.c_str()) );
        return nullptr;
    }
    string_t dll_path = Context.root_path + library_name + STR(".dll");
    string_t full_type_name = namespace_name + STR(".") + class_name + STR(", ") + library_name;
    string_t delegate_name = namespace_name + STR(".") + class_name + STR("+") + signature_delegate_name + STR(", ") + library_name;

    // look up and call GSToolCore.GSTest.CallbackTestF, using GSToolCore.GSTest.CallbackTestF_Delegate as the signature
    void* function_ptr = nullptr;
    int return_code = Context.LoadAssemblyAndFindMethod_Func(
        dll_path.c_str(),
        full_type_name.c_str(),
        function_name.c_str(),
        delegate_name.c_str(), /* delegate type that defines signature of method_name */
        nullptr,
        (void**)&function_ptr);

    if (return_code != 0) {
        ensureMsgf(false, TEXT("GS::find_function_via_delegate: Failed to find function %s.%s with signature %s"), 
            WCHAR_TO_TCHAR(full_type_name.c_str()),
            WCHAR_TO_TCHAR(function_name.c_str()),
            WCHAR_TO_TCHAR(delegate_name.c_str()) );
        return nullptr;
    }

    return function_ptr;
}




/********************************************************************************************
 * Function used to load and activate .NET Core
 ********************************************************************************************/

namespace locals
{
    // Forward declarations
    void *load_library(const char_t *);
    void *get_export(void *, const char *);

#ifdef BUILDING_WITH_WINDOWS
    void *load_library(const char_t *path)
    {
        HMODULE h = ::LoadLibraryW(path);
        check(h != nullptr);
        return (void*)h;
    }
    void *get_export(void *h, const char *name)
    {
        void *f = ::GetProcAddress((HMODULE)h, name);
        check(f != nullptr);
        return f;
    }
#else
    void *load_library(const char_t *path)
    {
        void *h = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
        check(h != nullptr);
        return h;
    }
    void *get_export(void *h, const char *name)
    {
        void *f = dlsym(h, name);
        check(f != nullptr);
        return f;
    }
#endif

    // Using the nethost library, discover the location of hostfxr and get exports
    // not clear what assembly_path argument is for? it is passed as nullptr...
    bool load_hostfxr(const char_t *assembly_path = nullptr)
    {
        // only need to do this once
        if (locals::is_hostfxr_initialized)
            return true;

        // call get_hostfxr_path() from nethost.h to find the path to the framework resolver

        get_hostfxr_parameters hostfxr_params { sizeof(get_hostfxr_parameters), assembly_path, nullptr };
        char_t hostfxr_lib_path[MAX_PATH];
        size_t buffer_size = sizeof(hostfxr_lib_path) / sizeof(char_t);
        int return_code = get_hostfxr_path(hostfxr_lib_path, &buffer_size, &hostfxr_params);
        if (return_code != 0)
            return false;

        // Load hostfxr DLL and find necessary functions exported from that DLL
        // NOTE: The .NET Runtime does not support unloading any of its native libraries. 
        // Running dlclose/FreeLibrary on any .NET libraries produces undefined behavior.
        void *lib = load_library(hostfxr_lib_path);
        init_for_config_Func = (hostfxr_initialize_for_runtime_config_fn)get_export(lib, "hostfxr_initialize_for_runtime_config");
        get_delegate_Func = (hostfxr_get_runtime_delegate_fn)get_export(lib, "hostfxr_get_runtime_delegate");
        close_Func = (hostfxr_close_fn)get_export(lib, "hostfxr_close");

        // these can be used to execute C# executables? we don't want to do that currently
        //init_for_cmd_line_Func = (hostfxr_initialize_for_dotnet_command_line_fn)get_export(lib, "hostfxr_initialize_for_dotnet_command_line");
        //run_app_Func = (hostfxr_run_app_fn)get_export(lib, "hostfxr_run_app");

        locals::is_hostfxr_initialized = (init_for_config_Func && get_delegate_Func && close_Func);
        return locals::is_hostfxr_initialized;
    }


    // Load and initialize .NET Core and get desired function pointer for scenario
    load_assembly_and_get_function_pointer_fn find_dotnet_LoadAssemblyAndFindMethod_Func(const char_t *config_path)
    {
        // Load .NET Core
        void *load_assembly_and_get_function_Func = nullptr;
        hostfxr_handle cxt = nullptr;
        int return_code = init_for_config_Func(config_path, nullptr, &cxt);
        if (return_code != 0 || cxt == nullptr)
        {
            std::cerr << "Init failed: " << std::hex << std::showbase << return_code << std::endl;
            close_Func(cxt);
            return nullptr;
        }

        // Get the load_assembly_and_get_function_pointer function pointer
        return_code = get_delegate_Func(
            cxt,
            hdt_load_assembly_and_get_function_pointer,
            &load_assembly_and_get_function_Func);
        if (return_code != 0 || load_assembly_and_get_function_Func == nullptr)
            std::cerr << "Get delegate failed: " << std::hex << std::showbase << return_code << std::endl;

        close_Func(cxt);
        return (load_assembly_and_get_function_pointer_fn)load_assembly_and_get_function_Func;
    }


    // Load and initialize .NET Core and get desired function pointer for scenario
    load_assembly_fn find_dotnet_LoadAssembly_Func(const char_t* config_path)
    {
        // Load .NET Core
        void* load_assembly_Func = nullptr;
        hostfxr_handle cxt = nullptr;
        int return_code = init_for_config_Func(config_path, nullptr, &cxt);
        
        // return codes 0=Success, 1=Success_HostAlreadyInitialized, 2=Success_DifferentRuntimeProperties are all ok
        // see https://github.com/dotnet/runtime/blob/main/docs/design/features/host-error-codes.md
        if (return_code > 2 || cxt == nullptr)   
        {
            std::cerr << "Init failed: " << std::hex << std::showbase << return_code << std::endl;
            close_Func(cxt);
            return nullptr;
        }

        // Get the load-assembly function pointer
        return_code = get_delegate_Func(
            cxt,
            hdt_load_assembly,
            &load_assembly_Func);
        if (return_code != 0 || load_assembly_Func == nullptr)
            std::cerr << "Get delegate failed: " << std::hex << std::showbase << return_code << std::endl;

        close_Func(cxt);
        return (load_assembly_fn)load_assembly_Func;
    }
    


}
