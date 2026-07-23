// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include <string>
#include "coreclr_delegates.h"


namespace GS
{
#ifdef _WCHAR_T_DEFINED
    typedef wchar_t char_t;
#else
    typedef unsigned short char_t;
#endif
	using string_t = std::basic_string<char_t>;


	struct CSharpHostContext
	{
		load_assembly_and_get_function_pointer_fn LoadAssemblyAndFindMethod_Func = nullptr;
		load_assembly_fn LoadAssembly_Func = nullptr;
		string_t root_path;
	};

	/**
	 * load C# host frame / resolver and find the functions that can load an assembly and find static methods.
	 * @param root_path path to ThirdParty binaries folder that contains the C# dll's and nethost.dll
	 * @param config_filename name of one CSharpLibrary.runtimeconfig.json file  (currently always use GSToolCoreSharp.runtimeconfig.json...)
	 * @param Context resulting initialized context struct
	 */
	bool initialize_csharp_context(string_t root_path, string_t config_filename, CSharpHostContext& Context);


	/**
	 * find C# static function with a signature defined by a C# delegate
	 * @param Context the C# HostContext that must have been initialized by initialize_csharp_context()
	 * @param library_name the C# DLL containing the function, without the ".dll" suffix
	 * @param namespace_name the namespace inside the DLL
	 * @param class_name the name of the C# class containing the static function
	 * @param function_name the name of the C# static function in the class
	 * @param signature_delegate_name the name of the C# delegate that defines the signature of function_name. Currently assumed to be in the same Namespace.Class as the function
	 * @return function pointer, or nullptr if any issues are found
	 */
	void* find_function_via_delegate(const CSharpHostContext& Context, string_t library_name, string_t namespace_name, string_t class_name, string_t function_name, string_t signature_delegate_name);



}