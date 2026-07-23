#pragma once

#include "CoreMinimal.h"
#include "ImageCore.h"

#define GS_API COTANGENTAPPCORE_API

namespace GS
{

// Flip an FImage in place along the Y axis (swap rows top<->bottom). Our surface UV
// space is Y-up but image conventions are Y-down, so we flip on the way to and back
// from the diffusion model. Assumes 4-byte pixels (BGRA8 / RGBA8).
inline void FlipImageRowsY(FImage& Image)
{
	if (Image.SizeX <= 0 || Image.SizeY <= 0) return;
	const int W = Image.SizeX;
	const int H = Image.SizeY;
	const int64 RowBytes = (int64)W * 4;
	uint8* Bytes = Image.RawData.GetData();
	TArray<uint8> Tmp;
	Tmp.SetNumUninitialized(RowBytes);
	for (int Y = 0; Y < H / 2; ++Y) {
		uint8* RowA = Bytes + (int64)Y * RowBytes;
		uint8* RowB = Bytes + (int64)(H - 1 - Y) * RowBytes;
		FMemory::Memcpy(Tmp.GetData(), RowA, RowBytes);
		FMemory::Memcpy(RowA, RowB, RowBytes);
		FMemory::Memcpy(RowB, Tmp.GetData(), RowBytes);
	}
}

// Bilinear sample of an sRGB FColor buffer at normalized UV, edge-clamped. Taps are
// decoded sRGB->linear and interpolated in linear space (gamma-correct), then re-encoded
// to an sRGB FColor. Use when resampling an sRGB color buffer at sub-texel positions
// (e.g. capturing a texture region at screen resolution) so the result stays smooth
// rather than blocky like a single nearest-texel fetch.
inline FColor SampleTextureBilinearSRGB(const FColor* Pixels, int W, int H, float U, float V)
{
	// Texel-center convention: pixel center i sits at (i + 0.5) / N in normalized space.
	const float cx = U * (float)W - 0.5f;
	const float cy = V * (float)H - 0.5f;
	const int x0i = FMath::FloorToInt(cx);
	const int y0i = FMath::FloorToInt(cy);
	const float tx = cx - (float)x0i;
	const float ty = cy - (float)y0i;

	const int x0 = FMath::Clamp(x0i,     0, W - 1);
	const int x1 = FMath::Clamp(x0i + 1, 0, W - 1);
	const int y0 = FMath::Clamp(y0i,     0, H - 1);
	const int y1 = FMath::Clamp(y0i + 1, 0, H - 1);

	auto Fetch = [&](int x, int y) -> FLinearColor {
		return FLinearColor::FromSRGBColor(Pixels[(int64)y * W + x]);
	};
	const FLinearColor C00 = Fetch(x0, y0);
	const FLinearColor C10 = Fetch(x1, y0);
	const FLinearColor C01 = Fetch(x0, y1);
	const FLinearColor C11 = Fetch(x1, y1);
	const FLinearColor Top = C00 + (C10 - C00) * tx;
	const FLinearColor Bot = C01 + (C11 - C01) * tx;
	return (Top + (Bot - Top) * ty).ToFColor(true);
}

// Radial blend of two same-size BGRA8/sRGB images into Output. Pixels at radius
// <= InnerRadius take Foreground; pixels at radius >= InnerRadius + FalloffWidth
// take Background; in between, smoothstep interpolation in linear color space.
//
// Center01 is the blend center in normalized image space, [0,1] x [0,1] with
// (0,0) at the top-left pixel center and (1,1) at the bottom-right. The radius
// is normalized so r=1 corresponds to min(W,H)/2 pixels — i.e. the same physical
// scale regardless of where Center01 sits, matching the prior centered behavior
// when Center01 = (0.5, 0.5).
//
// Output is reallocated to (W,H,BGRA8,sRGB) if its size doesn't match Background.
// Background and Foreground must have identical dimensions; if not, Output is
// filled from Background as a fallback.
void GS_API RadialBlendImagesBGRA8(
	const FImage& Background,
	const FImage& Foreground,
	FImage& Output,
	FVector2f Center01,
	float InnerRadius,
	float FalloffWidth);

}

#undef GS_API
