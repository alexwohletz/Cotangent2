#pragma once

#include "CoreMinimal.h"
#include "WidgetModel/GSUICustomWidget.h"
#include "ImGuiTextureHandle.h"

class FStampManager;
class FImageStamp;


/**
 * Custom widget for stamp pickers. Shows a button with the active stamp's thumbnail
 * (or "no stamp"); clicking opens a popup of thumbnail buttons for the available
 * stamps, dismissed when one is clicked.
 *
 * Tool-agnostic — takes accessors for the StampManager and active-index get/set so
 * any tool with a stamp index property can drive the same widget. Lazily registers
 * each stamp's UTexture2D with the ImGui module to obtain ImTextureIDs for the
 * thumbnails.
 */
class COTANGENTAPPCORE_API CTStampPickerWidget : public GS::CustomWidget
{
public:
	static constexpr int32_t CustomWidgetType = 0x4353;  // 'CS' for Cotangent Stamp

	using FGetStampManagerFn = TFunction<TSharedPtr<FStampManager>()>;
	using FGetActiveIndexFn  = TFunction<int()>;
	using FSetActiveIndexFn  = TFunction<void(int)>;

	CTStampPickerWidget(FGetStampManagerFn GetStampManager,
		FGetActiveIndexFn GetActiveIndex,
		FSetActiveIndexFn SetActiveIndex);
	virtual ~CTStampPickerWidget();

	virtual void DrawImmediate(GS::EWidgetBackend backendType) override;

protected:
	FGetStampManagerFn GetStampManagerFn;
	FGetActiveIndexFn GetActiveIndexFn;
	FSetActiveIndexFn SetActiveIndexFn;

	struct StampHandle {
		TWeakPtr<FImageStamp> Stamp;
		FImGuiTextureHandle Handle;
	};
	TArray<StampHandle> CachedHandles;

	FImGuiTextureHandle GetOrRegisterHandle(int Index, const TSharedPtr<FImageStamp>& Stamp);
	void ReleaseAllHandles();
};
