// Fill out your copyright notice in the Description page of Project Settings.
using System.IO;
using UnrealBuildTool;

public class CSharpContainerPluginLibrary : ModuleRules
{

	internal bool UseDebugLibraries()
	{
        switch (Target.Configuration)
        {
            case UnrealTargetConfiguration.DebugGame:
            case UnrealTargetConfiguration.Debug:
            case UnrealTargetConfiguration.Development:
				return true;
            default:
				return false;
        }
    }


    internal string SimpleRunProcess(string ExecutablePath, string Arguments)
	{
		System.Diagnostics.Process pProcess = new System.Diagnostics.Process();
		pProcess.StartInfo.FileName = ExecutablePath;
		pProcess.StartInfo.Arguments = Arguments;

		pProcess.StartInfo.UseShellExecute = false;
		pProcess.StartInfo.RedirectStandardOutput = true;			//Set output of program to be written to process output stream
		//pProcess.StartInfo.WorkingDirectory = strWorkingDirectory;

		pProcess.Start();											//Start the process
		string strOutput = pProcess.StandardOutput.ReadToEnd();		//Get program output
		pProcess.WaitForExit();                                     //Wait for process to finish
		return strOutput;
	}


    internal string GetMSBuildPath()
	{
		string VSWherePath = Path.Combine(ModuleDirectory, "..", "Util", "vswhere.exe");
        // todo args for 2022, etc - see https://www.meziantou.net/locating-msbuild-on-a-machine.htm
        string Args = "-property resolvedInstallationPath";
		string VSInstallPath = SimpleRunProcess(VSWherePath, Args).Trim();
        System.Console.WriteLine("[CSharpBuild] Visual Studio Install Path: " + VSInstallPath);

		string MSBuildPath = Path.Combine(VSInstallPath, "MSBuild", "Current", "Bin", "MSBuild.exe");
        System.Console.WriteLine("[CSharpBuild] MSBuild Path: " + MSBuildPath);

        return MSBuildPath;
	}


	internal void BuildCSharpSolution(bool bBuildDebug)
	{
        string MSBuildPath = GetMSBuildPath();

		string SolutionPath = Path.Combine(ModuleDirectory, "CSharpBuild.sln");

		string UseConfiguration = (bBuildDebug) ? "Debug" : "Release";

        // run nuget restore
        System.Console.WriteLine("[CSharpBuild] running nuget restore for some reason...");
        string NugetRestoreOutput = SimpleRunProcess(MSBuildPath, $"/t:Restore {SolutionPath} /property:Configuration={UseConfiguration}");
		// todo: don't bother printing this unless it ended w/ Warning or Error messages...
		System.Console.WriteLine(NugetRestoreOutput);

        // run build
        System.Console.WriteLine($"[CSharpBuild] running {UseConfiguration} Build ");
        string BuildOutput = SimpleRunProcess(MSBuildPath, $"/t:Build {SolutionPath} /property:Configuration={UseConfiguration}");
        // todo: don't bother printing this unless it ended w/ Warning or Error messages...
        System.Console.WriteLine(BuildOutput);
    }


	void StageCSLibrary(string CSDLLsPath, string LibraryBaseName)
	{
		string DLLFile = LibraryBaseName + ".dll";
        string PDBFile = LibraryBaseName + ".pdb";
        string DepsFile = LibraryBaseName + ".deps.json";
        string RuntimeConfigFile = LibraryBaseName + ".runtimeconfig.json";
		string[] Files = {DLLFile, PDBFile, DepsFile, RuntimeConfigFile};
		foreach ( string filename in Files )
		{
			string FileSource = Path.Combine(CSDLLsPath, filename);

			// do we need this? do we need this *and* RuntimeDependencies?
			if (filename.EndsWith(".dll"))
				PublicDelayLoadDLLs.Add(filename);

			if (File.Exists(FileSource))
			{
				RuntimeDependencies.Add(
					"$(PluginDir)/Binaries/ThirdParty/CSharpContainerPluginLibrary/Win64/" + filename,
					FileSource);
			}
        }
    }


	public CSharpContainerPluginLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;
		//PublicSystemIncludePaths.Add("$(ModuleDir)/Public");		// this is from ExampleLibrary stuff

        bool bCSDebug = UseDebugLibraries();

        // add dependency on C# files so that they cause a rebuild if they are modified
		// (maybe can do via iteration or something??)
        ExternalDependencies.Add("$(PluginDir)/Source/ThirdParty/CSharpContainerPluginLibrary/Win64/GSToolCoreSharp/Test.cs");


        if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			// comment out this line to disable rebuilding csharp build every time
			// (todo figure out better way to handle this...)
            //BuildCSharpSolution(bCSDebug);
			string BuildConfigString = bCSDebug ? "Debug" : "Release";
			string CSLibraryPath = Path.Combine(ModuleDirectory, "x64", BuildConfigString);

			StageCSLibrary(CSLibraryPath, "GSToolCoreSharp");
            StageCSLibrary(CSLibraryPath, "GeometryBuffersSharp");
            StageCSLibrary(CSLibraryPath, "geometry3Sharp");

   //         // Add the import library
   //         PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "x64", "Release", "ExampleLibrary.lib"));
			//// Delay-load the DLL, so we can load it from the right place first
			//PublicDelayLoadDLLs.Add("ExampleLibrary.dll");
			//// Ensure that the DLL is staged along with the executable
			//RuntimeDependencies.Add("$(PluginDir)/Binaries/ThirdParty/CSharpContainerPluginLibrary/Win64/ExampleLibrary.dll");


			string NetHostPath = Path.Combine(ModuleDirectory, "dotnet_host", "Windows", "dotnet");
			System.Console.WriteLine("[CSharpBuild] using hosting headers and nethost lib located at: " + NetHostPath);

			PublicSystemIncludePaths.Add(NetHostPath);
			//RuntimeDependencies.Add("$(TargetOutputDir)/nethost.dll",
			//    Path.Combine(NetHostPath, "nethost.dll"));
			// isn't this redundant? UEToolbox does this which seems weird...
			//RuntimeDependencies.Add("$(ProjectDir)/Binaries/Win64/nethost.dll",
			//    Path.Combine(NetHostPath, "nethost.dll"));
			PublicAdditionalLibraries.Add(Path.Combine(NetHostPath, "nethost.lib"));
			PublicDelayLoadDLLs.Add("nethost.dll");
			//RuntimeDependencies.Add(Path.Combine(NetHostPath, "nethost.dll"));
			RuntimeDependencies.Add("$(PluginDir)/Binaries/ThirdParty/CSharpContainerPluginLibrary/Win64/nethost.dll",
				Path.Combine(NetHostPath, "nethost.dll"));

			System.Console.WriteLine("[CSharpBuild] complete");
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			//PublicDelayLoadDLLs.Add(Path.Combine(ModuleDirectory, "Mac", "Release", "libExampleLibrary.dylib"));
			//RuntimeDependencies.Add("$(PluginDir)/Source/ThirdParty/CSharpContainerPluginLibrary/Mac/Release/libExampleLibrary.dylib");
		}
		else if (Target.Platform == UnrealTargetPlatform.Linux)
		{
			//string ExampleSoPath = Path.Combine("$(PluginDir)", "Binaries", "ThirdParty", "CSharpContainerPluginLibrary", "Linux", "x86_64-unknown-linux-gnu", "libExampleLibrary.so");
			//PublicAdditionalLibraries.Add(ExampleSoPath);
			//PublicDelayLoadDLLs.Add(ExampleSoPath);
			//RuntimeDependencies.Add(ExampleSoPath);
		}



    }
}
