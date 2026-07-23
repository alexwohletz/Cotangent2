// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include <functional>
#include <memory>
#include <string>

namespace GS
{

// make UIText struct that contains string, has const-char-* auto-cast
// rename this to UITextSource


class GRADIENTSPACEUI_API TextAccessor
{
public:

	void InitializeLocal(const std::string& initialValue) {
		LocalValue = initialValue;
		bUseLocalValue = true;
	}

	void Initialize(
		std::function<const std::string& (void)>&& getValueFunc)
	{
		get_text_func = std::move(getValueFunc);
		LocalValue = get_text_func();
		bUseLocalValue = false;
	}

	const std::string& GetText() const {
		return (bUseLocalValue) ? LocalValue : get_text_func();
	}

protected:
	std::string LocalValue;
	bool bUseLocalValue = true;

	std::function<const std::string&(void)> get_text_func;
};

typedef std::shared_ptr<TextAccessor> TextPtr;

}