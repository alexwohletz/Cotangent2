# Sam3CppLibrary

UE External module wrapping the `sam3.dll` produced by
`Plugins/GSMLToolkit/_build_sam3cpp/`. Built with
`SAM3_USE_EXTERNAL_GGML=ON` + `BUILD_SHARED_LIBS=ON` against the sibling
`GgmlLibrary` module — so ggml is **not** embedded here and the runtime
loads a single ggml instance shared with LlamaCpp / StableDiffusionCpp.

Requires the [rms80/sam3.cpp](https://github.com/rms80/sam3.cpp) fork —
the patch adds the `SAM3_USE_EXTERNAL_GGML` cmake option, drops the
`STATIC` keyword from `add_library(sam3 ...)` so `BUILD_SHARED_LIBS` is
honored, and decorates the public sam3.h symbols with a `SAM3_API` macro
(dllexport on the build side, dllimport on consumers). Upstream
PABannier/sam3.cpp lacks all of this.

## Layout

```
include/sam3.h           (consumers also see ggml*.h via GgmlLibrary)
lib/Win64/sam3.lib       (DLL import lib — link-time)
bin/Win64/sam3.dll       (delay-loaded, pre-resolved in module Startup)
```

`bin/` and `lib/` are populated by
`Plugins/GSMLToolkit/_build_sam3cpp/install.bat`; this dir holds only
`sam3.h` (the public header) in a fresh checkout.

The ggml DLLs (`ggml-base.dll`, `ggml-cuda.dll`, etc.) and CUDA runtime
DLLs (`cudart64_*`, `cublas64_*`, `cublasLt64_*`) live in
`../GgmlLibrary/bin/Win64/` and get staged into `Binaries/ThirdParty/`
beside `sam3.dll` automatically via the `PublicDependencyModuleNames`
link.

## Backend selection

There is no longer a compile-time backend toggle (the old `bUseCUDA` /
`bUseVulkan` constants are gone). Backend is runtime-discovered: ggml
calls `ggml_backend_load_all()` and uses whichever `ggml-*.dll` plugins
were staged by `_build_ggml/install.bat`. Build CUDA + Vulkan plugins
both, ship them both, ggml picks the best available device per system.

## Models

Weights live on Hugging Face at
[PABannier/sam3.cpp](https://huggingface.co/PABannier/sam3.cpp) and are
downloaded on demand by `USam3CppSubsystem` (via the shared
`MLWeightsDownloader` plugin). The catalog covers SAM 2.1 Hiera Tiny,
SAM 3 visual-only, full SAM 3 (with text-prompted detection), and
EdgeTAM.
