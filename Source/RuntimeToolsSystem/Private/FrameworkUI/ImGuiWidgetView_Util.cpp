// Render-info readout for the Debug > Render Info menu. Split out of ImGuiWidgetView.cpp
// (which was getting unwieldy) along with its Windows/DXGI GPU-memory helper. Declared at
// the call site in ImGuiWidgetView.cpp as: namespace GS { void DrawRenderInfo(); }

#include "CoreMinimal.h"

#include "GSToolsSystem.h"			// GS::GatherRenderInfoLines

#include "imgui.h"

#include "HAL/PlatformMemory.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Engine.h"			// GEngine
#include "Engine/GameViewportClient.h"
#include "UnrealClient.h"			// FViewport::GetSizeXY
#include "RHI.h"					// RHIGetTextureMemoryStats, GRHIVendorId/GRHIDeviceId

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <dxgi1_4.h>				// IDXGIAdapter3::QueryVideoMemoryInfo for current GPU usage/budget
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif


namespace GS
{

#if PLATFORM_WINDOWS
	// Current GPU local (VRAM) usage and budget via DXGI - this is the driver/OS view that matches
	// Task Manager, which RHIGetTextureMemoryStats does not provide. Picks the adapter the RHI is
	// rendering on by vendor/device id, falling back to the first hardware adapter. Returns false
	// when unavailable (headless, or a driver without IDXGIAdapter3::QueryVideoMemoryInfo).
	static bool QueryGPUMemoryDXGI(uint64& OutCurrentUsage, uint64& OutBudget)
	{
		OutCurrentUsage = 0;
		OutBudget = 0;

		IDXGIFactory4* Factory = nullptr;
		if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory4), (void**)&Factory)) || Factory == nullptr)
			return false;

		auto QueryAdapter = [&](IDXGIAdapter1* Adapter1) -> bool
		{
			IDXGIAdapter3* Adapter3 = nullptr;
			bool bOk = false;
			if (SUCCEEDED(Adapter1->QueryInterface(__uuidof(IDXGIAdapter3), (void**)&Adapter3)) && Adapter3)
			{
				DXGI_QUERY_VIDEO_MEMORY_INFO Info = {};
				if (SUCCEEDED(Adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Info)))
				{
					OutCurrentUsage = Info.CurrentUsage;
					OutBudget = Info.Budget;
					bOk = true;
				}
				Adapter3->Release();
			}
			return bOk;
		};

		bool bSuccess = false;
		IDXGIAdapter1* FirstHardware = nullptr;
		for (UINT Index = 0; !bSuccess; ++Index)
		{
			IDXGIAdapter1* Adapter1 = nullptr;
			const HRESULT EnumResult = Factory->EnumAdapters1(Index, &Adapter1);
			if (FAILED(EnumResult) || Adapter1 == nullptr)		// DXGI_ERROR_NOT_FOUND ends enumeration
				break;

			DXGI_ADAPTER_DESC1 Desc = {};
			if (SUCCEEDED(Adapter1->GetDesc1(&Desc)) && (Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0)
			{
				if (FirstHardware == nullptr)
				{
					FirstHardware = Adapter1;
					FirstHardware->AddRef();
				}
				if (Desc.VendorId == GRHIVendorId && Desc.DeviceId == GRHIDeviceId)
					bSuccess = QueryAdapter(Adapter1);
			}
			Adapter1->Release();
		}

		// No exact id match (e.g. ids unset) - fall back to the first hardware adapter
		if (!bSuccess && FirstHardware != nullptr)
			bSuccess = QueryAdapter(FirstHardware);
		if (FirstHardware != nullptr)
			FirstHardware->Release();

		Factory->Release();
		return bSuccess;
	}
#endif // PLATFORM_WINDOWS

	// Read-only readout of viewport/render state, FPS, process memory, and GPU memory. Drawn
	// inside the Debug > Render Info submenu - nothing here is interactive, it's purely feedback.
	void DrawRenderInfo()
	{
		// Viewport (back-buffer) resolution in pixels
		FIntPoint ViewportSize(0, 0);
		if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
			ViewportSize = GEngine->GameViewport->Viewport->GetSizeXY();

		// Screen percentage: prefer the manual r.ScreenPercentage override; when it's <= 0
		// (the "not overridden" sentinel) fall back to the configured default.
		float ScreenPct = 0.0f;
		if (IConsoleVariable* CVarSP = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
			ScreenPct = CVarSP->GetFloat();
		bool bDefaulted = false;
		if (ScreenPct <= 0.0f)
		{
			bDefaulted = true;
			if (IConsoleVariable* CVarSPDef = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage.Default")))
				ScreenPct = CVarSPDef->GetFloat();
			if (ScreenPct <= 0.0f)
				ScreenPct = 100.0f;
		}

		// Effective 3D render resolution = viewport size scaled by screen percentage
		const FIntPoint RenderSize(
			FMath::RoundToInt(ViewportSize.X * ScreenPct / 100.0f),
			FMath::RoundToInt(ViewportSize.Y * ScreenPct / 100.0f));

		ImGui::Text("Viewport:   %d x %d", ViewportSize.X, ViewportSize.Y);
		ImGui::Text("Screen %%:    %.1f%%%s", ScreenPct, bDefaulted ? "  (default)" : "");
		ImGui::Text("Render:     %d x %d", RenderSize.X, RenderSize.Y);

		ImGui::Separator();

		// FPS - ImGui already maintains a smoothed framerate, no extra plumbing needed
		const ImGuiIO& IO = ImGui::GetIO();
		const float FrameMs = (IO.Framerate > 0.0f) ? 1000.0f / IO.Framerate : 0.0f;
		ImGui::Text("FPS:        %.1f  (%.2f ms)", IO.Framerate, FrameMs);

		ImGui::Separator();

		// Process / system memory
		const FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();
		const double ToMB = 1.0 / (1024.0 * 1024.0);
		ImGui::Text("Process Phys:  %.0f MB  (peak %.0f MB)", MemStats.UsedPhysical * ToMB, MemStats.PeakUsedPhysical * ToMB);
		ImGui::Text("Process Virt:  %.0f MB  (peak %.0f MB)", MemStats.UsedVirtual * ToMB, MemStats.PeakUsedVirtual * ToMB);
		ImGui::Text("Phys Avail:    %.0f MB / %.0f MB", MemStats.AvailablePhysical * ToMB, MemStats.TotalPhysical * ToMB);

		ImGui::Separator();

		// GPU memory - cross-RHI texture/VRAM accounting (works on D3D11/D3D12/Vulkan)
		FTextureMemoryStats GPUStats;
		RHIGetTextureMemoryStats(GPUStats);
		if (GPUStats.DedicatedVideoMemory > 0)
			ImGui::Text("GPU VRAM:      %.0f MB total", GPUStats.DedicatedVideoMemory * ToMB);
		const uint64 TexMem = GPUStats.StreamingMemorySize + GPUStats.NonStreamingMemorySize;
		if (TexMem > 0)
			ImGui::Text("GPU Textures:  %.0f MB allocated", TexMem * ToMB);
		if (GPUStats.TexturePoolSize > 0)
			ImGui::Text("Stream Pool:   %.0f MB", GPUStats.TexturePoolSize * ToMB);

#if PLATFORM_WINDOWS
		// Driver/OS current usage vs budget (DX11/DX12 via DXGI) - matches Task Manager's GPU memory
		uint64 GPUUsage = 0, GPUBudget = 0;
		if (QueryGPUMemoryDXGI(GPUUsage, GPUBudget))
			ImGui::Text("GPU Usage:     %.0f MB / %.0f MB budget", GPUUsage * ToMB, GPUBudget * ToMB);
#endif

		// Extra lines contributed by higher layers (e.g. the GSMLToolkit ggml backend), pushed
		// down via GS::RegisterRenderInfoProvider so the framework stays decoupled from them.
		TArray<FString> ExtraLines;
		GS::GatherRenderInfoLines(ExtraLines);
		if (ExtraLines.Num() > 0)
		{
			ImGui::Separator();
			for (const FString& Line : ExtraLines)
				ImGui::Text("%s", TCHAR_TO_UTF8(*Line));
		}
	}

} // namespace GS
