# New Machine Setup

## Building against the GSUnrealEngine fork (UE5.5)

0. Sync GSUnrealEngine fork, switch to `gs_apps` branch.
1. Generate and build engine. Must do this once to seed repository key.
2. Open regedit, go to key `Computer\HKEY_CURRENT_USER\Software\Epic Games\Unreal Engine\Builds`, select the UUID for the build that points to GSUnrealEngine and press F2 to rename it to `GSUnrealBuild5p5`.
3. Sync the Cotangent2 repo.
4. Generate project files for `Cotangent2.uproject` (in the repo root). If the Engine Version popup appears, something is wrong. If GSUnrealEngine appears in the list, select it, otherwise repeat step 1 & 2.
5. Open sln and set Cotangent2 as active project, if it's not already.
6. Run!

## Building ThirdParty AI Libraries

This step is not required, however if you don't do it, then none of the Local AI Models can be run (eg for brush stamp generation, texture editing, mesh selection).

The `GSMLToolkit` plugin wraps four native inference libraries. Headers are checked in, but the `.lib`/`.dll` files under `Plugins/GSMLToolkit/Source/{GgmlLibrary, LlamaCppLibrary, Sam3CppLibrary, StableDiffusionCppLibrary}/{lib\Win64,bin\Win64}` are gitignored and must be built locally. All four consumers link against ONE shared ggml (from `_build_ggml/`); this matters because two static ggml copies in the same process corrupt each other's singletons.

Prerequisites (Windows / Win64 only):

- CMake 3.14+ on PATH.
- Visual Studio 2022 with the MSVC toolset pinned in each `_build_*/MSVCTOOLSET_VERSION.txt` (currently `v14.38`) and the Windows SDK pinned in `WINPLATFORM_VERSION.txt` (currently `10.0.22621.0`). These must match the UE engine's toolset/SDK pin, otherwise the built DLLs reference newer STL symbols the UE link can't resolve. Bump them only when the engine's pin moves.
- git (all four `setup.bat` scripts clone their upstream sources).
- Optional CUDA Toolkit 12.x with `nvcc` on PATH — needed for `build_cuda.bat` and, at install time, for `CUDA_PATH` env var so `cudart`/`cublas`/`cublasLt` DLLs get staged.
- Optional LunarG Vulkan SDK with `VULKAN_SDK` env var set — needed for `build_vulkan.bat`.

Build ggml first (all three consumers `find_package()` this install):

```bat
cd Plugins\GSMLToolkit\_build_ggml
setup.bat            :: clones ggml-org/ggml, checks out GGML_COMMIT.txt (default: master),
                     :: patches GGML_MAX_NAME 64 -> 128 (required by stable-diffusion.cpp)
build_cpu.bat        :: always run this - CPU backend is the baseline
build_cuda.bat       :: only if you want GPU acceleration and have CUDA installed
build_vulkan.bat     :: only if you want Vulkan acceleration and have the Vulkan SDK
install.bat          :: stages _install\{bin,lib,include} into
                     :: ..\Source\GgmlLibrary\{bin\Win64, lib\Win64, include}.
                     :: Wipes stale artifacts first, so switching CPU-only <-> CUDA
                     :: leaves a clean set. Also copies CUDA runtime DLLs from
                     :: %CUDA_PATH%\bin if ggml-cuda.dll was built.
```

Then build the three consumers (order among these three does not matter; each needs the ggml install from above):

```bat
cd Plugins\GSMLToolkit\_build_llamacpp
setup.bat            :: clones ggml-org/llama.cpp
build.bat            :: LLAMA_USE_SYSTEM_GGML=ON + BUILD_SHARED_LIBS=ON, ggml_DIR
                     :: points at _build_ggml\_install\lib\cmake\ggml
install.bat          :: stages llama.h + llama.dll/.lib into ..\Source\LlamaCppLibrary
```

```bat
cd Plugins\GSMLToolkit\_build_sam3cpp
setup.bat            :: clones the rms80/sam3.cpp fork (upstream PABannier/sam3.cpp is
                     :: static + bundled-ggml; the fork adds SAM3_USE_EXTERNAL_GGML +
                     :: BUILD_SHARED_LIBS + SAM3_API export markers)
build.bat
install.bat          :: stages into ..\Source\Sam3CppLibrary
```

```bat
cd Plugins\GSMLToolkit\_build_stablediffusioncpp
setup.bat            :: clones the rms80/stable-diffusion.cpp fork (upstream is
                     :: leejet/stable-diffusion.cpp; fork carries changes needed
                     :: for GSMLToolkit integration)
build.bat            :: SD_BUILD_SHARED_LIBS=ON + SD_USE_SYSTEM_GGML=ON
install.bat          :: stages into ..\Source\StableDiffusionCppLibrary
```

After all four `install.bat` runs succeed, the four `*Library` ThirdParty modules under `Plugins/GSMLToolkit/Source/` have everything they need and `GSMLToolkit` will link. Each Runtime module (`LlamaCpp`, `Sam3Cpp`, `StableDiffusionCpp`) declares its sibling `*Library` as a private dependency, and each `*Library` declares `GgmlLibrary` as a public dependency, so the ggml DLL set gets staged into `Binaries\ThirdParty\GgmlLibrary\Win64\` alongside each consumer DLL automatically at package time.

Rebuilds: `setup.bat` is one-time (idempotent — re-runs will `git pull` the clone). `build*.bat` + `install.bat` are what to re-run after a toolset bump or a `GGML_COMMIT.txt` bump. When you rebuild ggml, you MUST also rebuild all three consumers — the ggml ABI (in particular the patched `GGML_MAX_NAME`) is baked into every consumer DLL.

See `Plugins/GSMLToolkit/README.md` and `Plugins/GSMLToolkit/_build_ggml/README.md` for the architecture rationale (why one shared ggml, why `BACKEND_DL`, why the toolset pinning).

## Building against stock UE 5.5 (no GSUnrealEngine fork)

This compiles and links, but the app will not work properly — see "what you lose" below. Steps 0–2 above become unnecessary.

- **a)** Comment out the `USING_GSENGINE` define in both of these:
    - `Source/CotangentAppCore/CotangentAppCore.Build.cs` (line 11)
    - `Source/RuntimeToolsSystem/RuntimeToolsSystem.Build.cs` (line 11)

    Each already has a "comment out if not using GSUnrealEngine fork" note above it.

- **b)** In `Cotangent2.uproject`, change `"EngineAssociation": "GSUnrealBuild5p5"` to `"EngineAssociation": "5.5"`. Only needed for a Launcher-installed engine. If you build stock 5.5 from source you can instead register it under the `GSUnrealBuild5p5` registry key (step 2) and leave the uproject alone.

- **c)** `GSMLToolkit` will not link as-is. Its four thirdparty libraries (`GgmlLibrary`, `LlamaCppLibrary`, `StableDiffusionCppLibrary`, `Sam3CppLibrary`) ship headers only — the `.lib`/`.dll` files are gitignored. Either build them via the steps in "Building ThirdParty AI Libraries" above, or disable the `GSMLToolkit` plugin in `Cotangent2.uproject`. UBT only prints a warning about the missing libs; the failure shows up at link time.

    NOTE this one is not fork-related — it applies to a fork build from a fresh clone too.

Then continue from step 3 above.

### What `USING_GSENGINE` gates

Two `UDynamicMeshComponent` methods that only exist in the fork:

- `SetEnableBarycentricUVChannel()` — `GSToolsSystem.cpp`, `GSTriSelectTool.cpp`, `DynamicMeshSO.cpp`
- `SetEnableColorOverrideModeMaterial()` — `GSToolsSystem.cpp`, `DynamicMeshSO.cpp`

All five call sites are inside `#ifdef USING_GSENGINE`, so nothing else needs touching. Every other plugin the uproject enables either ships in `Plugins/` or is stock 5.5, and every engine module named in a `*.Build.cs` is stock.

### What you lose

- No barycentric UV channel on UV1, so anything keyed off per-triangle/edge data in the materials loses its input.
- Polygroup / vertex-color override modes fall back to the engine's automatic VertexColor material swap instead of the Cotangent materials.

Caveat: this list comes from reading the source, not from a completed stock-engine build. It cannot rule out fork changes that still compile — a changed virtual signature, an added struct field, a different default.
