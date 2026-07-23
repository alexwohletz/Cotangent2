#pragma once

class UInputBehavior;

class IBehaviorRegistrar
{
public:
	virtual void RegisterInputBehavior(UInputBehavior* Behavior, void* Source) = 0;
};