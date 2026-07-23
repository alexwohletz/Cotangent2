# StableDiffusionCppLibrary

UE External module wrapping the `stable-diffusion.dll` produced by
`Plugins/GSMLToolkit/_build_stablediffusioncpp/`. Built with
`SD_BUILD_SHARED_LIBS=ON` + `SD_USE_SYSTEM_GGML=ON` against the sibling
`GgmlLibrary` module — so the dll no longer embeds its own ggml and
shares the one used by LlamaCpp / Sam3Cpp.

## Layout

```
include/stable-diffusion.h
lib/Win64/stable-diffusion.lib       (DLL import lib — link-time)
bin/Win64/stable-diffusion.dll       (delay-loaded, pre-resolved in module Startup)
```

`bin/` and `lib/` are populated by
`Plugins/GSMLToolkit/_build_stablediffusioncpp/install.bat`; this dir
holds only `stable-diffusion.h` (the public header) in a fresh checkout.

The ggml DLLs (`ggml-base.dll`, `ggml-cuda.dll`, etc.) and CUDA runtime
DLLs live in `../GgmlLibrary/bin/Win64/` and get staged into
`Binaries/ThirdParty/` beside `stable-diffusion.dll` automatically via
the `PublicDependencyModuleNames` link.

## Backend selection

No compile-time backend toggle anymore. Backend is runtime-discovered by
ggml — whichever `ggml-*.dll` plugins were staged by
`_build_ggml/install.bat` get loaded at startup. Ship CUDA + Vulkan
plugins both and ggml picks per system.

## Models

The runtime test calls expect an SDXL-Turbo checkpoint, e.g.
`sd_xl_turbo_1.0_fp16.safetensors` from the
[SDXL-Turbo release](https://huggingface.co/stabilityai/sdxl-turbo/tree/main).
