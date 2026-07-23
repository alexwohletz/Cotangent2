// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include <functional>
#include <memory>

namespace GS
{

class GRADIENTSPACEUI_API ActionSource
{
public:


	inline void Initialize(
		std::function<void(void)>&& executeActionFunc ) 
	{
		execute_action_func = std::move(executeActionFunc);
	}
	inline static std::shared_ptr<ActionSource> MakeAction(
		std::function<void(void)>&& executeActionFunc)
	{
		std::shared_ptr<ActionSource> newobj = std::make_shared<ActionSource>();
		newobj->Initialize(std::move(executeActionFunc));
		return newobj;
	}

	inline void Initialize(
		std::function<void(void)>&& executeActionFunc,
		std::function<bool()>&& canExecuteFunc )
	{
		execute_action_func = std::move(executeActionFunc);
		can_execute_func = std::move(canExecuteFunc);
	}
	inline static std::shared_ptr<ActionSource> MakeAction(
		std::function<void(void)>&& executeActionFunc,
		std::function<bool()>&& canExecuteFunc)
	{
		std::shared_ptr<ActionSource> newobj = std::make_shared<ActionSource>();
		newobj->Initialize(std::move(executeActionFunc), std::move(canExecuteFunc));
		return newobj;
	}

	inline bool CanExecute() const {
		return (can_execute_func) ? can_execute_func() : true;
	}

	inline void Execute() {
		execute_action_func();
	}

protected:
	std::function<void(void)> execute_action_func;
	std::function<bool()> can_execute_func;
};

typedef std::shared_ptr<ActionSource> ActionSourcePtr;



};