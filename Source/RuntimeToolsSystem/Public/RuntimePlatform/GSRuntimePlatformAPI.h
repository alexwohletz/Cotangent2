// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once 

#include "Platform/GSUEPlatformAPI.h"

namespace GS
{

class RuntimePlatformAPI : public GS::UEPlatformAPI
{
public:
	virtual bool ShowModalOpenFilesDialog(
		const FString& DialogTitle, const FString& DefaultPath, const FString& DefaultFile,
		const FString& FileTypesFilters, TArray<FString>& FilenamesOut, int32& SelectedFilterIndexOut, bool bAllowMultipleFiles) override;

	virtual bool ShowModalSaveFileDialog(
		const FString& DialogTitle, const FString& DefaultPath, const FString& DefaultFile, const FString& FileTypeFilters, FString& FilenameOut) override;

	virtual bool ShowModalSelectFolderDialog(
		const FString& DialogTitle, const FString& DefaultPath, FString& FolderNameOut) override;

};


}