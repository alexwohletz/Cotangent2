// Copyright Gradientspace Corp. All Rights Reserved.
#include "AppUI/CTCSharpErrorDialog.h"
#include "WidgetModel/GSUIControlPanel.h"

#include "ImGuiModule.h"
#include "imgui.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformMisc.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"


UCTCSharpErrorDialog::UCTCSharpErrorDialog() = default;


void UCTCSharpErrorDialog::Initialize()
{
	ControlPanel = std::make_shared<GS::ControlPanel>("C# Runtime Error");
	// Fixed-centered dialog, no collapse arrow, close button visible so the user can dismiss
	// without the OK button. Title-bar menu hidden - the OK button is the only action.
	ControlPanel->SetAllowCollapse(false);
	ControlPanel->SetShowCloseButton(true);
	ControlPanel->SetEnableTitleBarMenu(false);

	InnerWidget = std::make_shared<CTCSharpErrorDialogWidget>(TWeakObjectPtr<UCTCSharpErrorDialog>(this));
	ControlPanel->AddWidget(InnerWidget);
}


std::shared_ptr<GS::Widget> UCTCSharpErrorDialog::GetWidget() const
{
	return ControlPanel;
}


void UCTCSharpErrorDialog::Show(const FString& Message)
{
	MessageText = Message;
	DetectNet8Runtime();
	if (ControlPanel)
		ControlPanel->SetIsVisible(true);
}


void UCTCSharpErrorDialog::DetectNet8Runtime()
{
	bNet8RuntimeInstalled = false;
	HighestNet8Version.Reset();

	// Resolve the dotnet install root: DOTNET_ROOT wins if set, else the default
	// %ProgramFiles%\dotnet (the x64 root, matching an x64 build).
	FString DotNetRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("DOTNET_ROOT"));
	if (DotNetRoot.IsEmpty())
	{
		const FString ProgramFiles = FPlatformMisc::GetEnvironmentVariable(TEXT("ProgramFiles"));
		if (!ProgramFiles.IsEmpty())
			DotNetRoot = FPaths::Combine(ProgramFiles, TEXT("dotnet"));
	}
	if (DotNetRoot.IsEmpty())
		return;

	// The base runtime (what our Download button installs) lives in per-version folders:
	//   <root>/shared/Microsoft.NETCore.App/8.0.21/ ...
	const FString SharedDir = FPaths::Combine(DotNetRoot, TEXT("shared"), TEXT("Microsoft.NETCore.App"));

	TArray<FString> VersionDirs;
	IFileManager::Get().FindFiles(VersionDirs, *(SharedDir / TEXT("8.*")), /*Files=*/false, /*Directories=*/true);

	// Parse only the leading integer of each dotted component so e.g. "8.0.0-preview.1" still
	// compares as 8.0.0. Keep the highest 8.x found (and display its raw folder name).
	auto LeadingInt = [](const FString& S) -> int32
	{
		int32 Value = 0; bool bAny = false;
		for (const TCHAR C : S)
		{
			if (C >= TEXT('0') && C <= TEXT('9')) { Value = Value * 10 + (C - TEXT('0')); bAny = true; }
			else break;
		}
		return bAny ? Value : -1;
	};

	int32 BestMinor = -1, BestPatch = -1;
	for (const FString& Dir : VersionDirs)
	{
		TArray<FString> Parts;
		Dir.ParseIntoArray(Parts, TEXT("."), true);
		const int32 Major = Parts.Num() > 0 ? LeadingInt(Parts[0]) : -1;
		if (Major != 8)
			continue;
		const int32 Minor = Parts.Num() > 1 ? FMath::Max(0, LeadingInt(Parts[1])) : 0;
		const int32 Patch = Parts.Num() > 2 ? FMath::Max(0, LeadingInt(Parts[2])) : 0;

		if (Minor > BestMinor || (Minor == BestMinor && Patch > BestPatch))
		{
			BestMinor = Minor;
			BestPatch = Patch;
			HighestNet8Version = Dir;
			bNet8RuntimeInstalled = true;
		}
	}
}


void UCTCSharpErrorDialog::Hide()
{
	if (ControlPanel)
		ControlPanel->SetIsVisible(false);
}


bool UCTCSharpErrorDialog::IsVisible() const
{
	return ControlPanel && ControlPanel->GetIsVisible();
}


// === Inner widget ===

CTCSharpErrorDialogWidget::CTCSharpErrorDialogWidget(TWeakObjectPtr<UCTCSharpErrorDialog> Owner)
	: GS::CustomWidget(CustomWidgetType)
	, OwnerWeak(Owner)
{
}


void CTCSharpErrorDialogWidget::DrawImmediate(GS::EWidgetBackend backendType)
{
	if (backendType != GS::EWidgetBackend::ImGui)
		return;

	UCTCSharpErrorDialog* Owner = OwnerWeak.Get();
	if (!Owner) return;

	ImGui::PushID("CTCSharpErrorDialog");

	// Wrap the (potentially multi-line) message at the window's right edge.
	ImGui::PushTextWrapPos(0.0f);
	ImGui::TextUnformatted(TCHAR_TO_UTF8(*Owner->GetMessage()));
	ImGui::PopTextWrapPos();

	// Speculative .NET 8 status hint (filesystem probe, see UCTCSharpErrorDialog::DetectNet8Runtime).
	ImGui::Spacing();
	ImGui::TextUnformatted(".NET 8 Runtime appears to be:");
	ImGui::SameLine();
	if (Owner->IsNet8RuntimeInstalled())
	{
		const FString Status = FString::Printf(TEXT("Installed (Version %s)"), *Owner->GetHighestNet8Version());
		ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.0f), "%s", TCHAR_TO_UTF8(*Status));
	}
	else
	{
		ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.35f, 1.0f), "Not Installed");
	}

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	// Buttons row: ............ [ Download .NET 8 Runtime ] [ OK ]
	// The most common cause of C# init failure is a missing .NET 8 runtime, so offer a direct
	// link to the installer to the left of OK. Both are right-aligned, OK in the corner.
	static const TCHAR* DotNetRuntimeURL =
		TEXT("https://builds.dotnet.microsoft.com/dotnet/Runtime/8.0.21/dotnet-runtime-8.0.21-win-x64.exe");
	const char* DownloadLabel = "Download .NET 8 Runtime";

	const ImGuiStyle& Style = ImGui::GetStyle();
	const float OkW = 96.0f;
	const float Gap = Style.ItemSpacing.x;
	const float DownloadW = ImGui::CalcTextSize(DownloadLabel).x + Style.FramePadding.x * 2.0f;
	const float ButtonsWidth = DownloadW + Gap + OkW;

	const float AvailX = ImGui::GetContentRegionAvail().x;
	if (AvailX > ButtonsWidth)
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (AvailX - ButtonsWidth));

	if (ImGui::Button(DownloadLabel, ImVec2(DownloadW, 0.0f)))
		FPlatformProcess::LaunchURL(DotNetRuntimeURL, nullptr, nullptr);
	ImGui::SetItemTooltip("Download the .NET 8 Runtime installer from Microsoft (opens in your browser).");

	ImGui::SameLine();
	if (ImGui::Button("OK", ImVec2(OkW, 0.0f)))
		Owner->Hide();

	ImGui::PopID();
}


bool CTCSharpErrorDialogWidget::WantsHandleEscape() const
{
	UCTCSharpErrorDialog* Owner = OwnerWeak.Get();
	return Owner && Owner->IsVisible();
}


void CTCSharpErrorDialogWidget::HandleEscape()
{
	if (UCTCSharpErrorDialog* Owner = OwnerWeak.Get())
		Owner->Hide();
}
