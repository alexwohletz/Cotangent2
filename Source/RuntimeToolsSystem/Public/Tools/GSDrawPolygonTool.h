#pragma once

#include "DrawPolygonTool.h"
#include "GSDrawPolygonTool.generated.h"


/** ToolBuilder for UGSDrawPolygonTool instances */
UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSDrawPolygonToolBuilder : public UDrawPolygonToolBuilder
{
	GENERATED_BODY()

public:
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};


UENUM(BlueprintType)
enum class EGSDrawPolygonType : uint8
{
	Freehand = 0,
	Circle = 1,
	Square = 2,
	Rectangle = 3,
	RoundedRectangle = 4,
	HoleyCircle = 5
};


UCLASS(BlueprintType)
class RUNTIMETOOLSSYSTEM_API UGSDrawPolygonToolProperties : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite)
	int SelectedPolygonType;
};




/**
 * Extension of UDrawPolygonTool that overrides EmitCurrentPolygon() to work at Runtime,
 * because the base implementation calls checkNoEntry() in non-Editor builds.
 */
UCLASS(BlueprintType)
class RUNTIMETOOLSSYSTEM_API UGSDrawPolygonTool : public UDrawPolygonTool
{
	GENERATED_BODY()

public:
	virtual void Setup() override;

	UPROPERTY(BlueprintReadOnly)
	UGSDrawPolygonToolProperties* RuntimeProperties;
};