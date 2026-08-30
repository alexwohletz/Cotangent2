# Cotangent2

A 3D Mesh Editor & Texture Painting Tool built using Unreal Engine 5 (runtime, not Editor). 

Originally developed by [rms80](www.rms80.com), who you can also find [on Twitter](https://x.com/rms80). Claude Code also contributed extensively.

More info (and installable binaries) at [www.cotangent.io](www.cotangent.io)


# Building

See [NEW_MACHINE_SETUP.md](NEW_MACHINE_SETUP.md).

Builds against stock UE 5.5 — no engine fork, no CMake step, no locally-built native libraries.

A UE5.5 fork adds two `UDynamicMeshComponent` methods that improve material handling (barycentric UVs on UV1, and Cotangent's own polygroup / vertex-color override materials). It is optional and gated behind `USING_GSENGINE`. It is only accessible if you have accepted the UE5 EULA — contact gradientspace and we can share the changes with you.

AI image generation and editing run remotely on [fal.ai](https://fal.ai) and need an API key set in app settings. Background removal runs locally via UE's built-in NNE/ONNX runtime.


# License

The main app code is MIT-licensed. There are various dependencies with other licenses. 

