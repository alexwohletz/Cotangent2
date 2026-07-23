#pragma once

//#include "CoreMinimal.h"
#include "Delegates/DelegateCombinations.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "RuntimeToolsFramework/GSToolsContext.h"
#include "RuntimeToolsFramework/GSToolManager.h"

#include "ToolsContextRenderComponent.h"
#include "MeshScene/SceneHistoryManager.h"
#include "Interaction/SceneObjectSelectionInteraction.h"
#include "Interaction/SceneObjectTransformInteraction.h"

#include "Utility/CameraUtils.h"

#include "RuntimeToolsFrameworkSubsystem.generated.h"


class FRuntimeToolsContextQueriesImpl;
class FRuntimeToolsContextTransactionImpl;
class FRuntimeToolsContextAssetImpl;
class AToolsContextActor;
class UGSInputHandler;

/**
 * 
 */
UCLASS()
class RUNTIMETOOLSSYSTEM_API URuntimeToolsFrameworkSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
	
	//
	// Small hack to workaround the fact that you generally need the UGameInstance pointer to
	// look up a GameInstance subsystem. We store the pointer and then allow ::Get() to return it (ie actually a Singleton)
	//
public:
	static void InitializeSingleton(URuntimeToolsFrameworkSubsystem* Subsystem);
	static URuntimeToolsFrameworkSubsystem* Get();
protected:
	static URuntimeToolsFrameworkSubsystem* InstanceSingleton;


	//
	// UGameInstanceSubsystem API implementation
	//
public:
	virtual void Deinitialize() override;


	//
	// Functions to setup/shutdown/operate the RuntimeToolsFramework
	//
public:
	void InitializeToolsContext(UWorld* TargetWorld);
	void ShutdownToolsContext();
	void SetContextActor(AToolsContextActor* ActorIn);
	virtual void Tick(float DeltaTime);


	//
	// Access to various data structures created/tracked by the Subsystem
	//

	IToolsContextTransactionsAPI* GetTransactionsAPI();

	TArray<UObject*> GetActiveToolPropertySets();

	UGSToolManager* GetToolManager() { return Cast<UGSToolManager>(ToolsContext->ToolManager); }
	UInteractiveGizmoManager* GetGizmoManager() { return Cast<UInteractiveGizmoManager>(ToolsContext->GizmoManager); }

	const GS::FViewProjectionInfo& GetCurrentViewInfo() const { return CurrentViewProjectionInfo; }
	const FViewCameraState& GetCurrentViewCameraState() const { return CurrentViewCameraState; }
	FRay3d GetCurrentCursorRay() const;

	//
	// Tool creation/management BP API
	//

	UFUNCTION(BlueprintCallable)
	bool CanActivateToolByName(FString Name);

	UFUNCTION(BlueprintCallable)
	UInteractiveTool* BeginToolByName(FString Name);

	UFUNCTION(BlueprintCallable)
	bool HaveActiveTool();

	UFUNCTION(BlueprintCallable)
	UInteractiveTool* GetActiveTool();

	UFUNCTION(BlueprintCallable)
	bool IsActiveToolAcceptCancelType();

	UFUNCTION(BlueprintCallable)
	bool CanAcceptActiveTool();

	UFUNCTION(BlueprintCallable)
	bool AcceptActiveTool();

	UFUNCTION(BlueprintCallable)
	bool CancelOrCompleteActiveTool(bool bForceShutdown = false);


	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnToolStarted, UGSToolManager*, UInteractiveTool*);
	FOnToolStarted OnToolStartedEvent;

	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnToolEnded, UGSToolManager*, UInteractiveTool*);
	FOnToolEnded OnToolEndedEvent;


	//
	// Change handling
	//

	UFUNCTION(BlueprintCallable)
	USceneHistoryManager* GetSceneHistory() { return SceneHistory; }

	void AppendChange(UObject* TargetObject, TUniquePtr<FToolCommandChange> Change, const FText& Description, bool bIsSceneModificationChange);


	//
	// Support for tracking World/Local coordinate system global state
	//

	UPROPERTY()
	EToolContextCoordinateSystem CurrentCoordinateSystem = EToolContextCoordinateSystem::World;

	//UFUNCTION(BlueprintCallable)		// unsupported because EToolContextCoordinateSystem is not a uint8
	EToolContextCoordinateSystem GetCurrentCoordinateSystem() const { return CurrentCoordinateSystem; }

	//UFUNCTION(BlueprintCallable)		// unsupported because EToolContextCoordinateSystem is not a uint8
	void SetCurrentCoordinateSystem(EToolContextCoordinateSystem CoordSystem);

	UFUNCTION(BlueprintCallable)
	void CycleCurrentCoordinateSystem();

	UFUNCTION(BlueprintCallable)
	bool IsWorldCoordinateSystem() { return CurrentCoordinateSystem == EToolContextCoordinateSystem::World; }


	void UpdateGizmoRelatedState();



	//
	// random utility BP functions
	//

	UFUNCTION(BlueprintCallable)
	UDynamicMeshSO* ImportMeshSceneObject(const FString Path, bool bFlipOrientation);

	UFUNCTION(BlueprintCallable)
	void CaptureScreenshot();

	//
	// Scene Queries
	//
	UFUNCTION(BlueprintCallable)
	bool GetActiveToolWorldFocusBox(FBox& BoxOut);

	UFUNCTION(BlueprintCallable)
	bool GetActiveToolWorldFocusPoint(const FRay& WorldRay, FVector& PointOut);



	//
	// mouse state queries/functions
	//

public:
	UFUNCTION(BlueprintCallable)
	bool IsCapturingMouse() const;

	bool HasPendingMouseStateChange() const { return bPendingMouseStateChange; }

protected:
	void OnLeftMouseDown();
	void OnLeftMouseUp();

	void OnRightMouseDown();
	void OnRightMouseUp();
	void OnRightMouseCapturedExternally();


public:
	UPROPERTY()
	UWorld* TargetWorld;

	UPROPERTY()
	UGSToolsContext* ToolsContext;

	UPROPERTY()
	AToolsContextActor* ContextActor;

	UPROPERTY()
	AActor* PDIRenderActor;

	UPROPERTY()
	UToolsContextRenderComponent* PDIRenderComponent;

	UPROPERTY()
	USceneObjectSelectionInteraction* SelectionInteraction;

	UPROPERTY()
	USceneObjectTransformInteraction* TransformInteraction;

	UPROPERTY()
	USceneHistoryManager* SceneHistory;

	UPROPERTY()
	UGSInputHandler* InputHandler;

protected:
	TSharedPtr<FRuntimeToolsContextQueriesImpl> ContextQueriesAPI;
	TSharedPtr<FRuntimeToolsContextTransactionImpl> ContextTransactionsAPI;

	void InternalConsistencyChecks();
	bool bIsShuttingDown = false;

	void OnToolStarted(UInteractiveToolManager* Manager, UInteractiveTool* Tool);
	void OnToolEnded(UInteractiveToolManager* Manager, UInteractiveTool* Tool);

	void OnSceneHistoryStateChange();


	void DrawGrid(IToolsContextRenderAPI* RenderAPI) const;

	// mouse things

	friend class AToolsContextActor;

	FVector2D PrevMousePosition = FVector2D::ZeroVector;

	FInputDeviceState CurrentMouseState;
	bool bPendingMouseStateChange = false;

	FViewCameraState CurrentViewCameraState;
	GS::FViewProjectionInfo CurrentViewProjectionInfo;

	// property set keepalive hack

	void AddPropertySetKeepalive(UInteractiveToolPropertySet* PropertySet);
	void AddAllPropertySetKeepalives(UInteractiveTool* Tool);

	UPROPERTY()
	TArray<UObject*> PropertySetKeepAlives;

};
