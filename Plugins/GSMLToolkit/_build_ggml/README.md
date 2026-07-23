# _build_ggml

Builds **shared ggml** (DLLs) once for the entire `GSMLToolkit` plugin. The
output is consumed by `_build_llamacpp`, `_build_sam3cpp`, and
`_build_stablediffusioncpp` via `find_package(ggml CONFIG)` so all three
inference libraries link against the **same** ggml — no duplicate-static-ggml
hazards in the running process.

## One-time

```bat
cd Plugins\GSMLToolkit\_build_ggml
setup.bat            :: clones ggml-org/ggml @ commit in GGML_COMMIT.txt
```

Edit `GGML_COMMIT.txt` to pin a specific SHA or tag (defaults to `master`).

## Per-backend

The build is `GGML_BACKEND_DL=ON`, so each backend (CPU / CUDA / Vulkan)
becomes a runtime-loadable plugin DLL alongside `ggml-base.dll`. Each
backend has its own build dir + cmake configure; run only what your
machine has the toolchain for.

```bat
build_cpu.bat        :: needs cmake + MSVC (always run this)
build_cuda.bat       :: needs nvcc on PATH (CUDA Toolkit 12.x)
build_vulkan.bat     :: needs VULKAN_SDK env var (LunarG Vulkan SDK)
```

Each build script also runs `cmake --install` into `_install/`, producing
the full cmake install layout: `_install/{bin,lib,include}` plus
`_install/lib/cmake/ggml/ggmlConfig.cmake` (which the consumer builds
point `ggml_DIR` at).

## Stage into the plugin

```bat
install.bat          :: copies _install/{bin,lib,include} into
                     ::   ../Source/GgmlLibrary/
                     ::   (the UE ThirdParty layout)
```

After `install.bat`, the GgmlLibrary External module has everything it
needs. Re-running it is idempotent — stale DLLs/libs get wiped first so
switching CPU-only ↔ CUDA gives a clean staged set.

## MSVC pinning

`MSVCTOOLSET_VERSION.txt` (e.g. `14.38`) and `WINPLATFORM_VERSION.txt`
(e.g. `10.0.22621.0`) pin the toolset + Windows SDK to match the UE
engine build. Without the pin, cmake picks newer toolsets whose
`<filesystem>` impl emits vectorized STL calls that the older UE link
can't resolve. Bump them only when the UE engine's pin moves.
