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
