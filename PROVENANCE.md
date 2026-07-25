# Provenance

The Gradientspace libraries this project builds on are checked in directly rather than
pulled in as git submodules. There are no submodules here, and no `.gitmodules`.

## Vendored dependencies

Copied 2026-07-23 from these commits:

| Path in this repo | Upstream repository | Commit | Commit date |
|---|---|---|---|
| `Plugins/UEToolbox` | https://github.com/gradientspace/UEToolboxPlugin | `552b2c4c0c3a1b76e54ae06d2ab190dfeac553b2` | 2026-06-04 |
| `Plugins/UEToolbox/Source/GradientspaceCore` | https://github.com/gradientspace/GradientspaceCore | `cd8fc99f230d89810a5e6d15555e115e3a445cfd` | 2026-05-06 |
| `Plugins/UEToolbox/Source/GradientspaceGrid` | https://github.com/gradientspace/GradientspaceGrid | `4ef4202f7b4db5d19c674bde10daa21d66b7a83a` | 2026-05-03 |
| `Plugins/UEToolbox/Source/GradientspaceIO` | https://github.com/gradientspace/GradientspaceIO | `d2f0b2d2a365b2dd2ac69e94df4a97bb45252966` | 2026-06-04 |

`GradientspaceCore`, `GradientspaceGrid` and `GradientspaceIO` are submodules of
`UEToolboxPlugin` upstream, which is why they sit under `Plugins/UEToolbox/Source/`.

All four were on `main` with clean working trees when they were copied. Only files tracked
by git were taken, and each is byte-for-byte identical to its upstream counterpart. The one
exception is `Plugins/UEToolbox/.gitmodules`, dropped because the repositories it pointed
at are checked in here directly.

## Third-party vendored plugins

These three plugins wrap external, non-Gradientspace libraries. Unlike the Gradientspace
plugins above, the upstream projects are not UE modules — either a subset of the upstream
source was copied and wrapped in a hand-written `*.Build.cs` + module glue (Clipper2,
BoostPolygon), or an existing community UE integration was vendored wholesale (ImGui).

### `Plugins/Clipper2`
- **Upstream**: https://github.com/AngusJohnson/Clipper2
- **Version**: 1.5.4 — tag `Clipper2_1.5.4`, commit `ef88ee97c0e759792e43a2b2d8072def6c9244e8` (recorded in `Source/Public/Clipper2/clipper.version.h`)
- **Author**: Angus Johnson
- **License**: Boost Software License 1.0 (see `Plugins/Clipper2/LICENSE`)
- **Wrapping**: Gradientspace-authored `Clipper2.Build.cs`, `Clipper2Module.cpp`/`.h`. Only the C++ core sources (`clipper.*.h/.cpp`) from `CPP/Clipper2Lib/` upstream were taken; other language bindings, tests, and examples were omitted. `CLIPPER2_HI_PRECISION` is hardcoded to `0` for UE (see the comment in `clipper.version.h`).

### `Plugins/BoostPolygon`
- **Upstream**: Boost.Polygon, part of the Boost C++ Libraries — https://www.boost.org/library/latest/polygon/ (source mirror: https://github.com/boostorg/polygon)
- **Version**: not recorded in the vendored files; Boost.Polygon is stable and rarely changes. Files carry Intel Corporation copyrights dating to 2008 (original donation to Boost); Voronoi additions by Andrii Sydorchuk.
- **License**: Boost Software License 1.0
- **Wrapping**: Gradientspace-authored `BoostPolygon.Build.cs`, `BoostPolygonModule.cpp`/`.h`. Only the headers from `boost/polygon/` (top-level plus the `detail/` subfolder) were taken — this is a header-only library. `BOOST_POLYGON_NO_DEPS` is defined in `BoostPolygon.Build.cs` so the code builds without pulling in the rest of Boost.

### `Plugins/ImGui`
- **Upstream fork**: https://github.com/IDI-Systems/UnrealImGui, `master` branch (recorded in `Plugins/ImGui/GITHUB_SOURCE.txt`). The exact fork commit was not recorded at copy time.
- **Bundled Dear ImGui**: v1.91.4 — https://github.com/ocornut/imgui/releases/tag/v1.91.4 (commit `99109c0b3b052cffa154a9295440f68868a39f74`)
- **Bundled ImPlot**: v0.17+419a8a0f — https://github.com/epezent/implot/tree/419a8a0f5fcb77e1e7c19ab540441686bfe21bca
- **License**: MIT (see `Plugins/ImGui/LICENSE` and `Plugins/ImGui/Source/ThirdParty/ImGuiLibrary/LICENSE.txt`)
- **Wrapping**: none by Gradientspace — the IDI-Systems fork already ships as a UE plugin (`ImGui.uplugin`, `ImGui.Build.cs`, `ImGuiLibrary.Build.cs`, `ImPlotLibrary.Build.cs`). Vendored more-or-less as-is.
- **Local modifications**: `Source/ThirdParty/ImGuiLibrary/Include/imgui.h` defines `GS_DISABLE_CORNER_RESIZE_HANDLES` near the top of the file; grep for `[RMS]` markers to find any further hand edits.
