#pragma once

#include "UObject/Object.h"
#include <memory>

#include "GSAcceptCancelPanel.generated.h"

namespace GS { class Toolbar; }
namespace GS { class Widget; }

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAcceptCancelPanel : public UObject
{
	GENERATED_BODY()
public:
	void Initialize();
	void Update();

	std::shared_ptr<GS::Widget> GetWidget() const;

protected:
	enum class EState {
		NoActiveTool,
		AcceptCancelTool,
		CompleteTool
	};

	std::shared_ptr<GS::Toolbar> Toolbar;
	EState CurToolbarState = EState::NoActiveTool;
};