# GSMLToolkit

Consolidated runtime ML inference plugin for Cotangent. Combines three former
plugins — `LlamaCpp`, `Sam3Cpp`, `StableDiffusionCpp` — into a single plugin
with a shared `ggml` native backend.

Each subsystem's UE-facing API (`ULlamaCppSubsystem`, `USam3CppSubsystem`,
`UStableDiffusionCppSubsystem`) is unchanged from the original plugins; only
the module's plugin home moves.

## Why a single plugin?

The three original plugins each statically linked or privately embedded their
own copy of `ggml`. With two static copies of `ggml` in the same process
(LlamaCpp + Sam3Cpp), unrelated subsystems can corrupt each other's state
through ggml's internal singletons. Consolidating them around one shared
`ggml-*.dll` set (built by `_build_ggml`, wrapped by the `GgmlLibrary`
External module) removes the duplicate-symbol surface area.

`StableDiffusionCpp` was previously isolated (ggml embedded inside its single
`stable-diffusion.dll`) but is also migrated to the same shared backend — for
consistency and a smaller total disk footprint.

## Layout

```
Plugins/GSMLToolkit/
  Source/
    LlamaCpp/                       UE subsystem (verbatim from old plugin)
    Sam3Cpp/                        UE subsystem
    StableDiffusionCpp/             UE subsystem
    GgmlLibrary/                    External: shared ggml-*.dll + import libs
    LlamaCppLibrary/                External: llama.dll only (ggml via GgmlLibrary)
    Sam3CppLibrary/                 External: sam3.dll + CUDA runtime DLLs
    StableDiffusionCppLibrary/      External: stable-diffusion.dll only
  _build_ggml/                      shared ggml DLL build (cpu/cuda/vulkan)
  _build_llamacpp/                  llama.cpp DLL build, LLAMA_USE_SYSTEM_GGML=ON
  _build_sam3cpp/                   sam3.cpp DLL build, SAM3_USE_EXTERNAL_GGML=ON
  _build_stablediffusioncpp/        stable-diffusion.cpp DLL build, SD_USE_SYSTEM_GGML=ON
```

Each Runtime module (`LlamaCpp`, `Sam3Cpp`, `StableDiffusionCpp`) lists its
sibling `*Library` External module as a `PrivateDependencyModuleNames`, and
each `*Library` lists `GgmlLibrary` as a `PublicDependencyModuleNames` — so
the ggml DLL set gets staged into `Binaries/ThirdParty/GgmlLibrary/Win64/`
alongside the consumer's own DLL automatically.

## Build flow

1. `_build_ggml/`: clone ggml at a pinned commit, configure with
   `BUILD_SHARED_LIBS=ON`, `GGML_BACKEND_DL=ON`, `GGML_CPU/CUDA/VULKAN=ON`,
   install into the `GgmlLibrary` ThirdParty layout.
2. `_build_llamacpp/`: clone llama.cpp, configure with
   `LLAMA_USE_SYSTEM_GGML=ON` + `BUILD_SHARED_LIBS=ON` + `ggml_DIR` pointing
   at the ggml install, install into `LlamaCppLibrary`.
3. `_build_sam3cpp/`: clone the `rms80/sam3.cpp` fork (carries the
   `SAM3_USE_EXTERNAL_GGML` patch), same pattern.
4. `_build_stablediffusioncpp/`: clone stable-diffusion.cpp, configure with
   `SD_BUILD_SHARED_LIBS=ON` + `SD_USE_SYSTEM_GGML=ON`, same pattern.

Each `_build_X/` directory pins MSVC toolset + Windows SDK via sibling
`MSVCTOOLSET_VERSION.txt` / `WINPLATFORM_VERSION.txt` files (must match the
UE engine build environment).
