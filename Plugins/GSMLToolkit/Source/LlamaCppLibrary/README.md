# LlamaCppLibrary

UE External module wrapping the `llama.dll` produced by
`Plugins/GSMLToolkit/_build_llamacpp/`. Built with
`LLAMA_USE_SYSTEM_GGML=ON`, so ggml is **not** embedded here — it comes
from the sibling `GgmlLibrary` module (declared as a public dependency in
`LlamaCppLibrary.Build.cs`).

## Layout

```
include/llama.h          (consumers also see ggml*.h via GgmlLibrary)
lib/Win64/llama.lib      (DLL import lib — link-time)
bin/Win64/llama.dll      (delay-loaded, pre-resolved in module Startup)
```

`bin/` and `lib/` are populated by
`Plugins/GSMLToolkit/_build_llamacpp/install.bat`; this dir holds only
`llama.h` (the public header) in a fresh checkout.

The actual ggml DLLs (`ggml-base.dll`, `ggml-cpu.dll`, etc.) live in
`../GgmlLibrary/bin/Win64/` and get staged into `Binaries/ThirdParty/`
beside `llama.dll` automatically via the `PublicDependencyModuleNames`
link.

## Building

1. Build shared ggml first:
   `Plugins/GSMLToolkit/_build_ggml/build_cpu.bat` (+ optionally
   `build_cuda.bat` / `build_vulkan.bat`), then `install.bat`.

2. Build llama.cpp against it:
   `Plugins/GSMLToolkit/_build_llamacpp/setup.bat`, then `build.bat`
   (which passes `LLAMA_USE_SYSTEM_GGML=ON` and points `ggml_DIR` at the
   ggml install prefix), then `install.bat` to stage into this dir.

## Models

Weights are auto-downloaded by `MLWeightsDownloader` on first request.
The default catalog entry is **Qwen3-4B-Instruct-2507-Q4_K_M.gguf**
(Apache 2.0) from unsloth's GGUF redistribution, which is also already
pulled in by the StableDiffusionCpp plugin's Z-Image model — they share
the same file via URL-keyed dedup.
