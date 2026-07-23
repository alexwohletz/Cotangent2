#include "ToolUI/CTStampPickerWidget.h"
#include "Util/StampManager.h"
#include "GSToolsSystem.h"

#include "ImGuiModule.h"
#include "imgui.h"

#include "Engine/Texture2D.h"


namespace
{
	static const TCHAR* ChannelLabel(EImageStampAlphaSource Src)
	{
		switch (Src) {
			case EImageStampAlphaSource::Red:    return TEXT("R");
			case EImageStampAlphaSource::Green:  return TEXT("G");
			case EImageStampAlphaSource::Blue:   return TEXT("B");
			case EImageStampAlphaSource::Alpha:  return TEXT("A");
			case EImageStampAlphaSource::MaxRGB: return TEXT("MaxRGB");
		}
		return TEXT("?");
	}

	static FString BuildStampInfo(const FImageStamp& Stamp)
	{
		const TCHAR* ModeLabel = (Stamp.GetMode() == EImageStampMode::AlphaMask) ? TEXT("AlphaMask") : TEXT("FullRGBA");
		FString Result = FString::Printf(TEXT("%s\nType: %s\n%dx%d"),
			*Stamp.GetName(), ModeLabel, Stamp.GetWidth(), Stamp.GetHeight());
		if (Stamp.GetMode() == EImageStampMode::AlphaMask)
			Result += FString::Printf(TEXT("\nAlpha From: %s"), ChannelLabel(Stamp.GetAlphaSource()));
		return Result;
	}
}


CTStampPickerWidget::CTStampPickerWidget(FGetStampManagerFn GetStampManager,
	FGetActiveIndexFn GetActiveIndex,
	FSetActiveIndexFn SetActiveIndex)
	: GS::CustomWidget(CustomWidgetType)
	, GetStampManagerFn(MoveTemp(GetStampManager))
	, GetActiveIndexFn(MoveTemp(GetActiveIndex))
	, SetActiveIndexFn(MoveTemp(SetActiveIndex))
{
}


CTStampPickerWidget::~CTStampPickerWidget()
{
	ReleaseAllHandles();
}


void CTStampPickerWidget::ReleaseAllHandles()
{
	if (GS::IsAppShuttingDown())
		return;
	if (!FImGuiModule::IsAvailable())
		return;
	FImGuiModule& Module = FImGuiModule::Get();
	for (StampHandle& H : CachedHandles) {
		if (H.Handle.IsValid())
			Module.ReleaseTexture(H.Handle);
	}
	CachedHandles.Reset();
}


FImGuiTextureHandle CTStampPickerWidget::GetOrRegisterHandle(int Index, const TSharedPtr<FImageStamp>& Stamp)
{
	if (!Stamp.IsValid()) return FImGuiTextureHandle();
	UTexture2D* Texture = Stamp->GetThumbnailTexture();
	if (!Texture) return FImGuiTextureHandle();

	if (CachedHandles.IsValidIndex(Index)) {
		StampHandle& Existing = CachedHandles[Index];
		if (Existing.Stamp.HasSameObject(Stamp.Get()) && Existing.Handle.IsValid())
			return Existing.Handle;
	}

	if (CachedHandles.Num() <= Index)
		CachedHandles.SetNum(Index + 1);

	const FName HandleName = *FString::Printf(TEXT("CTStamp_%s_%p"), *Stamp->GetName(), Texture);
	FImGuiTextureHandle Handle = FImGuiModule::Get().RegisterTexture(HandleName, Texture, false);

	CachedHandles[Index].Stamp = Stamp;
	CachedHandles[Index].Handle = Handle;
	return Handle;
}


void CTStampPickerWidget::DrawImmediate(GS::EWidgetBackend backendType)
{
	if (backendType != GS::EWidgetBackend::ImGui)
		return;

	TSharedPtr<FStampManager> StampManager = GetStampManagerFn ? GetStampManagerFn() : nullptr;
	if (!StampManager) return;

	const TArray<FImageStampPtr>& Stamps = StampManager->GetStamps();
	const int NumStamps = Stamps.Num();
	const int ActiveIndex = GetActiveIndexFn ? GetActiveIndexFn() : -1;
	TSharedPtr<FImageStamp> ActiveStamp = StampManager->GetStamp(ActiveIndex);

	// Total button frame size (the outer rect — what we want grid cells to be).
	const float ButtonFrame = ImGui::GetFrameHeight() * 2.5f;
	// ImageButton's size argument is the inner image, not the frame, so we subtract
	// FramePadding*2 to make ImageButton and Button frames match exactly.
	const ImVec2 FramePad = ImGui::GetStyle().FramePadding;
	const ImVec2 ImageInner(ButtonFrame - FramePad.x * 2.0f, ButtonFrame - FramePad.y * 2.0f);

	ImGui::PushID("CTStampPicker");

	if (ActiveStamp.IsValid()) {
		FImGuiTextureHandle ActiveHandle = GetOrRegisterHandle(ActiveIndex, ActiveStamp);
		if (ActiveHandle.IsValid()) {
			if (ImGui::ImageButton("##active_stamp", ActiveHandle.GetTextureId(), ImageInner))
				ImGui::OpenPopup("stamp_flyout");
		}
		else {
			if (ImGui::Button(TCHAR_TO_UTF8(*ActiveStamp->GetName()), ImVec2(ButtonFrame, ButtonFrame)))
				ImGui::OpenPopup("stamp_flyout");
		}
		if (ImGui::IsItemHovered()) {
			const FString Info = BuildStampInfo(*ActiveStamp);
			ImGui::SetTooltip("%s", TCHAR_TO_UTF8(*Info));
		}
		ImGui::SameLine();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(TCHAR_TO_UTF8(*ActiveStamp->GetName()));
	}
	else {
		if (ImGui::Button("none", ImVec2(ButtonFrame, ButtonFrame)))
			ImGui::OpenPopup("stamp_flyout");
	}

	const int ColsPerRow = 4;
	const float CellGap = 8.0f;
	const float PopupContentWidth = ColsPerRow * ButtonFrame + (ColsPerRow - 1) * CellGap;
	ImGui::SetNextWindowSize(ImVec2(PopupContentWidth + ImGui::GetStyle().WindowPadding.x * 2.0f, 0.0f));

	if (ImGui::BeginPopup("stamp_flyout"))
	{
		ImGui::TextUnformatted("Select Stamp");
		ImGui::Separator();

		// SameLine and row-wrap both consume style.ItemSpacing, so push it to CellGap on both
		// axes for a square grid with consistent X/Y spacing.
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(CellGap, CellGap));

		// Single loop where cell 0 is "none" and cells 1..N are stamps. The wrap check
		// only triggers a SameLine for cells that aren't starting a new row, which keeps
		// "none" as the first cell of row 0 followed by the first ColsPerRow-1 stamps.
		const int TotalCells = NumStamps + 1;
		for (int cell = 0; cell < TotalCells; ++cell) {
			if (cell > 0 && (cell % ColsPerRow) != 0)
				ImGui::SameLine();

			if (cell == 0) {
				ImGui::PushID(-1);
				if (ImGui::Button("none", ImVec2(ButtonFrame, ButtonFrame))) {
					if (SetActiveIndexFn) SetActiveIndexFn(-1);
					ImGui::CloseCurrentPopup();
				}
				ImGui::PopID();
				continue;
			}

			const int i = cell - 1;
			ImGui::PushID(i);
			TSharedPtr<FImageStamp> Stamp = Stamps[i];
			FImGuiTextureHandle Handle = GetOrRegisterHandle(i, Stamp);
			bool bClicked = false;
			if (Handle.IsValid()) {
				bClicked = ImGui::ImageButton("##stamp", Handle.GetTextureId(), ImageInner);
			}
			else if (Stamp.IsValid()) {
				bClicked = ImGui::Button(TCHAR_TO_UTF8(*Stamp->GetName()), ImVec2(ButtonFrame, ButtonFrame));
			}
			if (bClicked) {
				if (SetActiveIndexFn) SetActiveIndexFn(i);
				ImGui::CloseCurrentPopup();
			}
			if (Stamp.IsValid() && ImGui::IsItemHovered()) {
				const FString Info = BuildStampInfo(*Stamp);
				ImGui::SetTooltip("%s", TCHAR_TO_UTF8(*Info));
			}
			ImGui::PopID();
		}

		ImGui::PopStyleVar();
		ImGui::EndPopup();
	}

	ImGui::PopID();
}
