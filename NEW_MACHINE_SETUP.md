# New Machine Setup

The project builds against **stock Unreal Engine 5.5**. No engine fork and no
locally-built native libraries are required.

## Prerequisites (Windows / Win64)

- **Unreal Engine 5.5**, installed via the Epic Games Launcher.
- **Visual Studio 2022** (17.8 or newer) with the *Desktop development with C++*
  workload. UE 5.5 prefers the **MSVC v14.38** toolset and the **Windows 11 SDK
  10.0.22621**; install both components explicitly, since the workload defaults to
  whatever MSVC is newest.
  - VS 2022 *Build Tools* is sufficient to compile and package. The full IDE is only
    needed if you want to open the generated `.sln` and debug.
- **.NET Framework SDK** 4.6 or newer — `winget install -e --id Microsoft.DotNet.Framework.DeveloperPack_4`.
  Packaging builds the `Cotangent2Editor` target (the cooker runs it as a commandlet), which
  pulls in `UnrealEd → SwarmInterface`, and that module needs a real NetFxSDK under
  `Windows Kits\NETFXSDK`. The 4.6.2 *targeting pack* alone is **not** enough — without the
  SDK the editor build fails with `Unable to instantiate module 'SwarmInterface': Could not
  find NetFxSDK install dir`. Not needed if you only ever build the game target.
- **git**.

If the Epic Games Launcher did not register the engine under
`HKLM\SOFTWARE\EpicGames\Unreal Engine\5.5` (it sometimes only writes a GUID entry under
`HKCU\Software\Epic Games\Unreal Engine\Builds`), the `.uproject`'s `EngineAssociation`
of `"5.5"` will not resolve by version. Setting `UE_ROOT` to the engine folder — e.g.
`C:\Program Files\Epic Games\UE_5.5` — avoids that everywhere.

Nothing else. There is no CMake step and no CUDA / Vulkan SDK requirement.

## Build

1. Clone the repo.
2. Right-click `Cotangent2.uproject` → **Generate Visual Studio project files**.
   If an "Engine Version" popup appears, the `.uproject`'s `EngineAssociation`
   (`"5.5"`) doesn't match any registered install — pick your 5.5 install there.
3. Open `Cotangent2.sln`, set **Cotangent2** as the startup project, pick the
   `Development Editor` or `Development` configuration, and build.
4. Run.

## Packaging a release

`Installer/build-release.ps1` does the whole thing — `RunUAT BuildCookRun` to cook and
stage, then Inno Setup to wrap the staged folder into a single `Cotangent2-Setup-<version>.exe`:

```powershell
./Installer/build-release.ps1                          # Shipping, version from git tag
./Installer/build-release.ps1 -Configuration Development -Version 0.1.0
./Installer/build-release.ps1 -SkipInstaller           # cook + stage only
./Installer/build-release.ps1 -InstallerOnly           # re-wrap an existing stage
```

Output lands in `Build/Installer/`. Inno Setup 6 is needed for the second stage:
`winget install -e --id JRSoftware.InnoSetup`.

[`.github/workflows/release.yml`](.github/workflows/release.yml) runs the same script on a
self-hosted Windows runner — on a `v*` tag it publishes the installer to a GitHub Release,
and it can also be triggered manually. It is self-hosted because UE 5.5 cannot practically
be installed on a GitHub-hosted runner; self-hosted minutes are free and unmetered.

## AI features

Image generation and editing (Stamp Browser "Vibe", Feature Eraser infill,
Projection-Based Texture Edit) run **remotely on [fal.ai](https://fal.ai)** and need
an API key set in the app's settings. Without a key those tools surface a warning and
do nothing; the rest of the app is unaffected.

Background removal (RMBG-1.4) runs **locally** through UE's built-in NNE / ONNX
runtime. Its model file downloads automatically on first use — no setup needed.

> **History:** earlier revisions of this project also shipped on-device inference
> (`llama.cpp`, `stable-diffusion.cpp`, `sam3.cpp`, all over a shared `ggml`) behind a
> `GSMLToolkit` plugin. That required CMake-building four native libraries against a
> pinned MSVC toolset before the project would link at all. It has been removed. The
> local-only "AI Select" tool (SAM3 mesh segmentation) went with it, as did the LLM
> that auto-named generated stamps.
>
> If you have leftover model weights from those builds, the app's **Weights Manager**
> still lists them (as type *Unknown*) so you can delete them and reclaim the disk.

## Optional: building against the GSUnrealEngine fork

The app runs fully on stock 5.5. The fork only adds two `UDynamicMeshComponent`
methods, used at five call sites, all guarded by `#ifdef USING_GSENGINE`:

- `SetEnableBarycentricUVChannel()` — `GSToolsSystem.cpp`, `GSTriSelectTool.cpp`, `DynamicMeshSO.cpp`
- `SetEnableColorOverrideModeMaterial()` — `GSToolsSystem.cpp`, `DynamicMeshSO.cpp`

Without them you lose the barycentric UV channel on UV1 (so materials keyed off
per-triangle/edge data lose their input), and polygroup / vertex-color override modes
fall back to the engine's automatic VertexColor material swap instead of the Cotangent
materials.

The fork is only accessible if you have accepted the UE5 EULA; contact gradientspace
to get the changes. To build against it:

0. Sync the GSUnrealEngine fork, switch to the `gs_apps` branch.
1. Generate and build the engine. Must be done once to seed the repository key.
2. In `regedit`, under `HKEY_CURRENT_USER\Software\Epic Games\Unreal Engine\Builds`,
   rename the UUID pointing at GSUnrealEngine to `GSUnrealBuild5p5`.
3. Set `"EngineAssociation": "GSUnrealBuild5p5"` in `Cotangent2.uproject`.
4. Uncomment `PublicDefinitions.Add("USING_GSENGINE");` in **both**
   `Source/CotangentAppCore/CotangentAppCore.Build.cs` and
   `Source/RuntimeToolsSystem/RuntimeToolsSystem.Build.cs`.
5. Regenerate project files and build.
