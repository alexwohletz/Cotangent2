#include "Util/ImageUtils.h"

#include "Async/ParallelFor.h"
#include "Math/Color.h"


namespace GS
{

void RadialBlendImagesBGRA8(
	const FImage& Background,
	const FImage& Foreground,
	FImage& Output,
	FVector2f Center01,
	float InnerRadius,
	float FalloffWidth)
{
	const int W = Background.SizeX;
	const int H = Background.SizeY;
	if (W <= 0 || H <= 0) return;

	if (Output.SizeX != W || Output.SizeY != H) {
		Output.Init(W, H, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	}

	const FColor* BgPixels = (const FColor*)Background.RawData.GetData();
	FColor* OutPixels = (FColor*)Output.RawData.GetData();

	const bool bHaveForeground = (Foreground.SizeX == W && Foreground.SizeY == H);
	if (!bHaveForeground) {
		FMemory::Memcpy(OutPixels, BgPixels, (int64)W * (int64)H * sizeof(FColor));
		return;
	}
	const FColor* FgPixels = (const FColor*)Foreground.RawData.GetData();

	const float Inner = FMath::Max(0.0f, InnerRadius);
	const float Outer = Inner + FMath::Max(0.0f, FalloffWidth);

	const float Cx = Center01.X * (float)W;
	const float Cy = Center01.Y * (float)H;
	// Same physical scale as the original centered blend: r=1 sits at min(W,H)/2 pixels.
	const float NormScale = 1.0f / FMath::Max(1.0f, FMath::Min((float)W, (float)H) * 0.5f);

	ParallelFor(H, [&](int Y)
	{
		const float dy = ((float)Y + 0.5f) - Cy;
		for (int X = 0; X < W; ++X)
		{
			const float dx = ((float)X + 0.5f) - Cx;
			const float r = FMath::Sqrt(dx * dx + dy * dy) * NormScale;

			float t;	// 0 = background, 1 = foreground
			if (Outer <= Inner) {
				t = (r <= Inner) ? 1.0f : 0.0f;
			} else if (r <= Inner) {
				t = 1.0f;
			} else if (r >= Outer) {
				t = 0.0f;
			} else {
				const float u = (r - Inner) / (Outer - Inner);
				t = 1.0f - (3.0f * u * u - 2.0f * u * u * u);	// smoothstep, inverted
			}

			const int Idx = Y * W + X;
			if (t <= 0.0f) {
				OutPixels[Idx] = BgPixels[Idx];
			} else if (t >= 1.0f) {
				OutPixels[Idx] = FgPixels[Idx];
			} else {
				const FLinearColor BgL = FLinearColor::FromSRGBColor(BgPixels[Idx]);
				const FLinearColor FgL = FLinearColor::FromSRGBColor(FgPixels[Idx]);
				FLinearColor Mix(
					BgL.R + (FgL.R - BgL.R) * t,
					BgL.G + (FgL.G - BgL.G) * t,
					BgL.B + (FgL.B - BgL.B) * t,
					BgL.A + (FgL.A - BgL.A) * t);
				OutPixels[Idx] = Mix.ToFColor(true);
			}
		}
	});
}

}
