# GgmlLibrary

UE External module wrapping the shared **ggml** build produced by
`Plugins/GSMLToolkit/_build_ggml/`. Linked by `LlamaCppLibrary`,
`Sam3CppLibrary`, and `StableDiffusionCppLibrary` so all three consumers
share a single `ggml-base.dll` in the running process.

## Layout

```
include/             headers (ggml.h, ggml-*.h, gguf.h)
lib/Win64/           import libs (ggml-base.lib is the only one consumers link)
bin/Win64/           runtime DLLs (ggml-base.dll + ggml-cpu/cuda/vulkan.dll + cudart...)
```

`bin/` and `lib/` are populated by
`Plugins/GSMLToolkit/_build_ggml/install.bat`; this dir is empty in a
fresh checkout.

## Backend discovery

`GGML_BACKEND_DL=ON` at build time. Backend plugin DLLs
(`ggml-cpu.dll`, `ggml-cuda.dll`, `ggml-vulkan.dll`) sit next to
`ggml-base.dll` and are loaded by `ggml_backend_load_all()` at module
startup — not link-time deps. Adding/removing a backend just means
adding/removing a DLL in this folder before launch.
