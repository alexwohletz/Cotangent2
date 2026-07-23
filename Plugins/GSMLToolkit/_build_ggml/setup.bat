@echo off
rem Clone ggml-org/ggml into ggml\ and (optionally) check out a pinned commit
rem from GGML_COMMIT.txt. Run once before any build_*.bat / install_*.bat.
rem
rem Pinning the ggml commit decouples our build from upstream churn — and the
rem same commit is consumed by _build_llamacpp / _build_sam3cpp / _build_sd
rem via LLAMA_USE_SYSTEM_GGML / SAM3_USE_EXTERNAL_GGML / SD_USE_SYSTEM_GGML, so
rem the three consumer libraries all see the same ggml ABI.

where cmake >nul 2>&1
if errorlevel 1 (
    echo [setup] ERROR: cmake not found on PATH. Install CMake 3.14+ and re-run.
    exit /b 1
)
cmake --version
if errorlevel 1 (
    echo [setup] ERROR: 'cmake --version' failed.
    exit /b 1
)

if not exist ggml (
    git clone --recursive https://github.com/ggml-org/ggml.git
    if errorlevel 1 (
        echo [setup] ERROR: git clone failed.
        exit /b 1
    )
) else (
    echo [setup] ggml clone already present; fetching latest.
    cd ggml
    git fetch --all --tags
    cd ..
)

rem ----- Pinned commit -------------------------------------------------------
rem GGML_COMMIT.txt holds either "master" (track tip) or an explicit SHA / tag.
rem Indirected via a file so the pin can be bumped without editing this script
rem (and so _build_llamacpp / _build_sam3cpp / _build_sd can read the same file
rem if they ever want to sanity-check version alignment).
for /f "usebackq tokens=*" %%i in ("%~dp0GGML_COMMIT.txt") do set "GGML_COMMIT=%%i"
if not defined GGML_COMMIT set "GGML_COMMIT=master"

cd ggml
echo [setup] checking out ggml @ %GGML_COMMIT%
git checkout %GGML_COMMIT%
if errorlevel 1 (
    echo [setup] ERROR: git checkout %GGML_COMMIT% failed.
    exit /b 1
)
git submodule update --init --recursive
cd ..

rem ----- Local patches -------------------------------------------------------
rem Bump GGML_MAX_NAME from the upstream default of 64 to 128.
rem stable-diffusion.cpp's source (`src/ggml_extend.hpp`) has a hard
rem `static_assert(GGML_MAX_NAME >= 128)` because it uses long key-based tensor
rem names that don't fit in 64 chars. The value lives in the public ggml.h
rem header inside an `#ifndef` block, so patching the header is sufficient to
rem give the ggml DLL, llama.cpp, sam3.cpp and stable-diffusion.cpp a single
rem consistent struct layout for `ggml_tensor` — they all #include the
rem installed header from _install/include/.
rem
rem Idempotent: PowerShell's -replace is a no-op if the pattern doesn't match.
echo [setup] patching ggml.h: GGML_MAX_NAME 64 -^> 128
powershell -NoProfile -Command "$f='ggml\include\ggml.h'; (Get-Content -Raw $f) -replace '(?m)^#   define GGML_MAX_NAME        64$', '#   define GGML_MAX_NAME        128' | Set-Content -NoNewline $f"
if errorlevel 1 (
    echo [setup] ERROR: GGML_MAX_NAME patch failed.
    exit /b 1
)

echo [setup] done. Next: run build_cpu.bat / build_cuda.bat / build_vulkan.bat as needed, then install.bat.
exit /b 0
