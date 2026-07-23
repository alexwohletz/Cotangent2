#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"

#include "ToolContextInterfaces.h"
#include "RuntimeToolsFramework/ToolsContextActor.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "GeneratedMesh.h"

#include "RuntimeToolsFramework/GSInputHandler.h"
#include "RuntimeToolsFramework/GSHotkeySubsystem.h"
#include "RuntimePlatform/GSRuntimePlatformAPI.h"
#include "Platform/GSPlatformSubsystem.h"
#include "MeshScene/GSSceneSettings.h"

#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Slate/SceneViewport.h"
#include "Slate/SGameLayerManager.h"

#include "Engine/World.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"

#include "ContextObjectStore.h"
#include "ToolTargetManager.h"
#include "InteractiveToolQueryInterfaces.h"
#include "RuntimeToolsFramework/RuntimeDynamicMeshComponentToolTarget.h"

#include "BaseGizmos/GizmoRenderingUtil.h"
#include "BaseGizmos/TransformGizmoUtil.h"
#include "BaseGizmos/GizmoViewContext.h"

#include "RuntimeToolsFramework/RuntimeModelingObjectsCreationAPI.h"
#include "MeshScene/DynamicMeshSO.h"

#include "ToolDataVisualizer.h"
#include "Drawing/MeshDebugDrawing.h"


class FRuntimeToolsContextQueriesImpl : public IToolsContextQueriesAPI
{
public:
	FRuntimeToolsContextQueriesImpl(UGSToolsContext* InContext, UWorld* InWorld)
	{
		ToolsContext = InContext;
		TargetWorld = InWorld;
	}

	virtual void SetContextActor(AToolsContextActor* ContextActorIn)
	{
		ContextActor = ContextActorIn;
	}

	void UpdateActiveViewport(FViewport* Viewport)
	{
		ActiveViewport = Viewport;
	}

	virtual UWorld* GetCurrentEditingWorld() const override
	{
		return TargetWorld;
	}

	virtual void GetCurrentSelectionState(FToolBuilderState& StateOut) const override
	{
		StateOut.ToolManager = ToolsContext->ToolManager;
		StateOut.TargetManager = ToolsContext->TargetManager;
		StateOut.GizmoManager = ToolsContext->GizmoManager;
		StateOut.World = TargetWorld;

		const TArray<UGSSceneObject*>& Selection = UGSSceneSubsystem::Get()->GetSelection();

		if (Selection.IsEmpty() == false) 
		{
			for (UGSSceneObject* SO : Selection) {
				StateOut.SelectedActors.Add(SO->GetActor());
				// todo would be ideal if we could select the mesh in grid actor...
				StateOut.SelectedComponents.Add(SO->GetActor()->GetRootComponent());
			}
		}
		else if (UGSSceneSubsystem::Get()->GetNumObjects() == 1)
		{
			UGSSceneObject* SO = UGSSceneSubsystem::Get()->GetAllObjectsRef()[0];
			StateOut.SelectedActors.Add(SO->GetActor());
			StateOut.SelectedComponents.Add(SO->GetActor()->GetRootComponent());
		}

	}

	virtual void GetCurrentViewState(FViewCameraState& StateOut) const override
	{
		if (!ContextActor)
		{
			return;
		}

		bool bHasCamera = ContextActor->HasActiveCameraComponent();

		FVector Location;
		FRotator Rotation;
		ContextActor->GetActorEyesViewPoint(Location, Rotation);

		StateOut.Position = Location;
		StateOut.Orientation = Rotation.Quaternion();
		StateOut.HorizontalFOVDegrees = 90;
		StateOut.OrthoWorldCoordinateWidth = 1;
		StateOut.AspectRatio = 1.0;
		StateOut.bIsOrthographic = false;
		StateOut.bIsVR = false;
	}

	virtual EToolContextCoordinateSystem GetCurrentCoordinateSystem() const override
	{
		return URuntimeToolsFrameworkSubsystem::Get()->GetCurrentCoordinateSystem();
	}

	virtual FToolContextSnappingConfiguration GetCurrentSnappingSettings() const override
	{
		return FToolContextSnappingConfiguration();
	}

	virtual UMaterialInterface* GetStandardMaterial(EStandardToolContextMaterials MaterialType) const override
	{
		return UMaterial::GetDefaultMaterial(MD_Surface);
	}

	virtual FViewport* GetHoveredViewport() const override
	{
		return ActiveViewport;
	}

	virtual FViewport* GetFocusedViewport() const override
	{
		return ActiveViewport;
	}

protected:
	UGSToolsContext* ToolsContext;
	UWorld* TargetWorld;
	AToolsContextActor* ContextActor = nullptr;
	FViewport* ActiveViewport = nullptr;
};




class FRuntimeToolsContextTransactionImpl : public IToolsContextTransactionsAPI
{
public:
	
	bool bInTransaction = false;

	virtual void DisplayMessage(const FText& Message, EToolMessageLevel Level) override
	{
		UE_LOG(LogTemp, Warning, TEXT("[ToolMessage] %s"), *Message.ToString());
	}

	virtual void PostInvalidation() override
	{
		// not necessary in runtime context
	}

	virtual void BeginUndoTransaction(const FText& Description) override
	{
		URuntimeToolsFrameworkSubsystem::Get()->SceneHistory->BeginTransaction(Description);
		bInTransaction = true;
	}

	virtual void EndUndoTransaction() override
	{
		URuntimeToolsFrameworkSubsystem::Get()->SceneHistory->EndTransaction();
		bInTransaction = false;
	}

	virtual void AppendChange(UObject* TargetObject, TUniquePtr<FToolCommandChange> Change, const FText& Description) override
	{
		bool bCloseTransaction = false;
		if (!bInTransaction)
		{
			BeginUndoTransaction(Description);
			bCloseTransaction = true;
		}

		URuntimeToolsFrameworkSubsystem::Get()->SceneHistory->AppendChange(TargetObject, MoveTemp(Change), Description, false);

		if (bCloseTransaction)
		{
			EndUndoTransaction();
		}
	}


	virtual void AppendChangeExt(UObject* TargetObject, TUniquePtr<FToolCommandChange> Change, const FText& Description, bool bIsSceneModificationChange)
	{
		bool bCloseTransaction = false;
		if (!bInTransaction)
		{
			BeginUndoTransaction(Description);
			bCloseTransaction = true;
		}

		URuntimeToolsFrameworkSubsystem::Get()->SceneHistory->AppendChange(TargetObject, MoveTemp(Change), Description, bIsSceneModificationChange);

		if (bCloseTransaction)
		{
			EndUndoTransaction();
		}
	}


	virtual bool RequestSelectionChange(const FSelectedObjectsChangeList& SelectionChange) override
	{
		if (SelectionChange.ModificationType == ESelectedObjectsModificationType::Clear) {
			UGSSceneSubsystem::Get()->ClearSelection();
			return true;
		}

		TArray<UGSSceneObject*> Objects;
		for (AActor* Actor : SelectionChange.Actors) {
			if (UGSSceneObject* SO = UGSSceneSubsystem::Get()->FindSceneObjectByActor(Actor))
				Objects.Add(SO);
		}
		if (SelectionChange.ModificationType == ESelectedObjectsModificationType::Replace) {
			UGSSceneSubsystem::Get()->SetSelection(Objects);
			return true;
		}
		else if (SelectionChange.ModificationType == ESelectedObjectsModificationType::Add) {
			UGSSceneSubsystem::Get()->SetSelected(Objects, false, false);
			return true;
		}
		else if (SelectionChange.ModificationType == ESelectedObjectsModificationType::Remove) {
			UGSSceneSubsystem::Get()->SetSelected(Objects, true, false);
			return true;
		}

		return false;
	}
};



URuntimeToolsFrameworkSubsystem* URuntimeToolsFrameworkSubsystem::InstanceSingleton = nullptr;

void URuntimeToolsFrameworkSubsystem::InitializeSingleton(URuntimeToolsFrameworkSubsystem* Subsystem)
{
	check(InstanceSingleton == nullptr);
	InstanceSingleton = Subsystem;
}


URuntimeToolsFrameworkSubsystem* URuntimeToolsFrameworkSubsystem::Get()
{
	check(InstanceSingleton);
	return InstanceSingleton;
}


void URuntimeToolsFrameworkSubsystem::Deinitialize()
{
	ShutdownToolsContext();

	InstanceSingleton = nullptr;
}


void URuntimeToolsFrameworkSubsystem::InitializeToolsContext(UWorld* TargetWorldIn)
{
	TargetWorld = TargetWorldIn;

	// create context as child of World because some Tools (eg MeshSelectionTool) incorrectly call GetWorld() on actors
	// they created, which will walk up the tool -> manager -> context outer-hierarchy to try to find a valid World...
	//  (todo: fix this and return it to transient package...)
	ToolsContext = NewObject<UGSToolsContext>(TargetWorldIn);
	//ToolsContext = NewObject<UGSToolsContext>();

	ToolsContext->SetCreateToolManagerFunc([](const UInteractiveToolsContext::FContextInitInfo& initInfo) {
		UGSToolManager* NewToolManager = NewObject<UGSToolManager>(initInfo.ToolsContext);
		NewToolManager->InitializeExt(initInfo.QueriesAPI, initInfo.TransactionsAPI, initInfo.InputRouter);
		return NewToolManager;
	});
	
	ContextQueriesAPI = MakeShared<FRuntimeToolsContextQueriesImpl>(ToolsContext, TargetWorld);
	if (ContextActor)
	{
		ContextQueriesAPI->SetContextActor(ContextActor);
	}

	ContextTransactionsAPI = MakeShared<FRuntimeToolsContextTransactionImpl>();

	ToolsContext->Initialize(ContextQueriesAPI.Get(), ContextTransactionsAPI.Get());

	// register event handlers
	ToolsContext->ToolManager->OnToolStarted.AddUObject(this, &URuntimeToolsFrameworkSubsystem::OnToolStarted);
	ToolsContext->ToolManager->OnToolEnded.AddUObject(this, &URuntimeToolsFrameworkSubsystem::OnToolEnded);

	// create input handler
	InputHandler = NewObject<UGSInputHandler>(this);
	InputHandler->Initialize();

	// create scene history
	SceneHistory = NewObject<USceneHistoryManager>(this);
	SceneHistory->OnHistoryStateChange.AddUObject(this, &URuntimeToolsFrameworkSubsystem::OnSceneHistoryStateChange);


	// register selection interaction
	SelectionInteraction = NewObject<USceneObjectSelectionInteraction>();
	SelectionInteraction->Initialize([this]() 
	{
		return HaveActiveTool() == false;
	});
	ToolsContext->InputRouter->RegisterSource(SelectionInteraction);


	// create transform interaction
	TransformInteraction = NewObject<USceneObjectTransformInteraction>();
	TransformInteraction->Initialize([this]()
	{
		return HaveActiveTool() == false;
	});


	// create PDI rendering bridge Component
	FActorSpawnParameters SpawnInfo;
	PDIRenderActor = TargetWorld->SpawnActor<AActor>(FVector::ZeroVector, FRotator(0,0,0), SpawnInfo);
	PDIRenderComponent = NewObject<UToolsContextRenderComponent>(PDIRenderActor);
	PDIRenderActor->SetRootComponent(PDIRenderComponent);
	PDIRenderComponent->RegisterComponent();


	// have to disable this for current tools framework handling of property defaults.
	GShouldVerifyGCAssumptions = false;

	//// make sure we have registered FPrimitiveComponentTarget factories
	//FSimpleDynamicMeshComponentTargetFactory::RegisterFactory();

	// register target factory for dynamic mesh components
	//ToolsContext->TargetManager->AddTargetFactory(NewObject<URuntimeDynamicMeshComponentToolTargetFactory>(ToolsContext->ToolManager));
	ToolsContext->TargetManager->AddTargetFactory( NewObject<URuntimeDynamicMeshComponentToolTargetFactory>(this) );

	// register transform gizmo util helper
	UE::TransformGizmoUtil::RegisterTransformGizmoContextObject(ToolsContext);

	// register object creation API
	URuntimeModelingObjectsCreationAPI* ModelCreationAPI = URuntimeModelingObjectsCreationAPI::Register(ToolsContext);

	// create runtime platform API and push onto API stack (must pop later in case we are running in PIE)
	TSharedPtr<GS::RuntimePlatformAPI> RuntimePlatformAPI = MakeShared<GS::RuntimePlatformAPI>();
	UGSPlatformSubsystem::PushPlatformAPI(RuntimePlatformAPI);

	// read state from settings/etc
	UpdateGizmoRelatedState();
}


void URuntimeToolsFrameworkSubsystem::ShutdownToolsContext()
{
	bIsShuttingDown = true;

	// pop Runtime API in case we are in PIE and want to go back to Editor API
	UGSPlatformSubsystem::PopPlatformAPI();

	if (ToolsContext != nullptr)
	{
		CancelOrCompleteActiveTool();

		TransformInteraction->Shutdown();

		// unregister transform gizmo helper
		UE::TransformGizmoUtil::DeregisterTransformGizmoContextObject(ToolsContext);

		// unregister objection creation helper
		URuntimeModelingObjectsCreationAPI::Deregister(ToolsContext);

		ToolsContext->Shutdown();
	}

	// get rid of the PDI rendering helper Actor
	if (PDIRenderActor)
	{
		PDIRenderActor->Destroy();
		PDIRenderActor = nullptr;
		PDIRenderComponent = nullptr;
	}

	InputHandler->Shutdown();
	InputHandler = nullptr;

	TargetWorld = nullptr;
	ToolsContext = nullptr;
	ContextActor = nullptr;

	ContextQueriesAPI = nullptr;
	ContextTransactionsAPI = nullptr;

	SelectionInteraction = nullptr;
	TransformInteraction = nullptr;

	bIsShuttingDown = false;
}



void URuntimeToolsFrameworkSubsystem::OnToolStarted(UInteractiveToolManager* Manager, UInteractiveTool* Tool)
{
	AddAllPropertySetKeepalives(Tool);

	TransformInteraction->ForceUpdateGizmoState();

	UGSHotkeySubsystem::Get()->RegisterToolHotkeys(Tool);

	OnToolStartedEvent.Broadcast(GetToolManager(), Tool);
}

void URuntimeToolsFrameworkSubsystem::OnToolEnded(UInteractiveToolManager* Manager, UInteractiveTool* Tool)
{
	if (!bIsShuttingDown)
	{
		AddAllPropertySetKeepalives(Tool);

		UGSHotkeySubsystem::Get()->UnregisterToolHotkeys(Tool);

		TransformInteraction->ForceUpdateGizmoState();

		OnToolEndedEvent.Broadcast(GetToolManager(), Tool);

		// A tool ending often expires Changes that referenced now-deleted preview
		// objects; drop fully-expired Transactions so the history stays compact.
		if (GetSceneHistory())
			GetSceneHistory()->CompactHistory();
	}
}

void URuntimeToolsFrameworkSubsystem::OnSceneHistoryStateChange()
{
	if (!bIsShuttingDown)
	{
		TransformInteraction->ForceUpdateGizmoState();
	}
}


void URuntimeToolsFrameworkSubsystem::AppendChange(UObject* TargetObject, TUniquePtr<FToolCommandChange> Change, const FText& Description, bool bIsSceneModificationChange)
{
	IToolsContextTransactionsAPI* TransactionAPI = GetTransactionsAPI();
	FRuntimeToolsContextTransactionImpl* RealTransactionAPI = (FRuntimeToolsContextTransactionImpl*)TransactionAPI;
	RealTransactionAPI->AppendChangeExt(TargetObject, MoveTemp(Change), Description, bIsSceneModificationChange);
}


bool URuntimeToolsFrameworkSubsystem::IsCapturingMouse() const
{
	return ToolsContext && ToolsContext->InputRouter->HasActiveMouseCapture();
}




class FRuntimeToolsFrameworkRenderImpl : public IToolsContextRenderAPI
{
public:
	UToolsContextRenderComponent* RenderComponent;
	TSharedPtr<FPrimitiveDrawInterface> PDI;
	const FSceneView* SceneView;
	FViewCameraState ViewCameraState;

	FRuntimeToolsFrameworkRenderImpl(UToolsContextRenderComponent* RenderComponentIn, const FSceneView* ViewIn, FViewCameraState CameraState)
		: RenderComponent(RenderComponentIn), SceneView(ViewIn), ViewCameraState(CameraState)
	{
		PDI = RenderComponentIn->GetPDIForView(ViewIn);
	}

	virtual FPrimitiveDrawInterface* GetPrimitiveDrawInterface() override
	{
		return PDI.Get();
	}

	virtual const FSceneView* GetSceneView() override
	{
		return SceneView;
	}

	virtual FViewCameraState GetCameraState() override
	{
		return ViewCameraState;
	}

	virtual EViewInteractionState GetViewInteractionState() override
	{
		return EViewInteractionState::Focused;
	}
};




//UE_DISABLE_OPTIMIZATION
void URuntimeToolsFrameworkSubsystem::Tick(float DeltaTime)
{
	if (ensure(ContextActor) == false) return;

	// no longer exists...
	//GizmoRenderingUtil::SetGlobalFocusedEditorSceneView(nullptr);

	FInputDeviceState InputState = CurrentMouseState;
	InputState.InputDevice = EInputDevices::Mouse;

	FVector2D MousePosition = FSlateApplication::Get().GetCursorPos();
	FVector2D LastMousePosition = FSlateApplication::Get().GetLastCursorPos();
	FModifierKeysState ModifierState = FSlateApplication::Get().GetModifierKeys();

	UGameViewportClient* ViewportClient = TargetWorld->GetGameViewport();
	TSharedPtr<IGameLayerManager> LayerManager = ViewportClient->GetGameLayerManager();
	FGeometry ViewportGeometry;
	if (ensure(LayerManager.IsValid()))
	{
		ViewportGeometry = LayerManager->GetViewportWidgetHostGeometry();
	}
	// why do we need this scale here? what is it for?
	FVector2D ViewportMousePos = ViewportGeometry.Scale * ViewportGeometry.AbsoluteToLocal(MousePosition);

	// update modifier keys
	InputState.SetModifierKeyStates(
		ModifierState.IsLeftShiftDown(),
		ModifierState.IsAltDown(),
		ModifierState.IsControlDown(),
		ModifierState.IsCommandDown());

	if (ViewportClient)
	{
		FSceneViewport* Viewport = ViewportClient->GetGameViewport();

		FEngineShowFlags* ShowFlags = ViewportClient->GetEngineShowFlags();
		FSceneViewFamilyContext ViewFamily(FSceneViewFamily::ConstructionValues(
			ViewportClient->Viewport,
			TargetWorld->Scene,
			*ShowFlags)
			.SetRealtimeUpdate(true));

		ULocalPlayer* LocalPlayer = Cast<ULocalPlayer>(ContextActor->PlayerController->Player);
		FVector ViewLocation;
		FRotator ViewRotation;
		FSceneView* SceneView = LocalPlayer->CalcSceneView(&ViewFamily,  /*out*/ ViewLocation, /*out*/ ViewRotation, LocalPlayer->ViewportClient->Viewport);
		if (SceneView == nullptr)
		{ 
			return;		// abort abort
		}

		UGizmoViewContext* GizmoViewContext = ToolsContext->ContextObjectStore->FindContext<UGizmoViewContext>();
		if (GizmoViewContext)
		{
			GizmoViewContext->ResetFromSceneView(*SceneView);
		}

		ContextQueriesAPI->UpdateActiveViewport(Viewport);

		CurrentViewCameraState.Position = ViewLocation;
		CurrentViewCameraState.Orientation = ViewRotation.Quaternion();
		CurrentViewCameraState.HorizontalFOVDegrees = SceneView->FOV;
		CurrentViewCameraState.AspectRatio = Viewport->GetDesiredAspectRatio(); //ViewportClient->AspectRatio;
		CurrentViewCameraState.bIsOrthographic = false;
		CurrentViewCameraState.bIsVR = false;
		CurrentViewCameraState.OrthoWorldCoordinateWidth = 1;

		CurrentViewProjectionInfo.Initialize(SceneView);

		FVector4 ScreenPos = SceneView->PixelToScreen(ViewportMousePos.X, ViewportMousePos.Y, 0);

		const FMatrix InvViewMatrix = SceneView->ViewMatrices.GetInvViewMatrix();
		const FMatrix InvProjMatrix = SceneView->ViewMatrices.GetInvProjectionMatrix();

		const float ScreenX = ScreenPos.X;
		const float ScreenY = ScreenPos.Y;

		FVector Origin;
		FVector Direction;
		if (! ViewportClient->IsOrtho())
		{
			Origin = SceneView->ViewMatrices.GetViewOrigin();
			Direction = InvViewMatrix.TransformVector(FVector(InvProjMatrix.TransformFVector4(FVector4(ScreenX * GNearClippingPlane, ScreenY * GNearClippingPlane, 0.0f, GNearClippingPlane)))).GetSafeNormal();
		}
		else
		{
			Origin = InvViewMatrix.TransformFVector4(InvProjMatrix.TransformFVector4(FVector4(ScreenX, ScreenY, 0.5f, 1.0f)));
			Direction = InvViewMatrix.TransformVector(FVector(0, 0, 1)).GetSafeNormal();
		}

		// fudge factor so we don't hit actor...
		Origin += 1.0 * Direction;

		InputState.Mouse.Position2D = ViewportMousePos;
		InputState.Mouse.Delta2D = CurrentMouseState.Mouse.Position2D - PrevMousePosition;
		PrevMousePosition = InputState.Mouse.Position2D;
		InputState.Mouse.WorldRay = FRay(Origin, Direction);


		// if we are in camera control we don't send any events
		bool bInCameraControl = ContextActor->InCameraInteraction();
		if (bInCameraControl)
		{
			if (bPendingMouseStateChange)
				UE_LOG(LogTemp, Warning, TEXT("bPendingMouseStateChange=true in bCameraControl loop in URuntimeToolsFrameworkSubsystem::Tick()"));
			//ensure(bPendingMouseStateChange == false);
			ensure(ToolsContext->InputRouter->HasActiveMouseCapture() == false);
			//ToolsContext->InputRouter->PostHoverInputEvent(InputState);
		}
		else if (bPendingMouseStateChange || ToolsContext->InputRouter->HasActiveMouseCapture())
		{
			ToolsContext->InputRouter->PostInputEvent(InputState);
		}
		else
		{
			ToolsContext->InputRouter->PostHoverInputEvent(InputState);
		}

		// clear down or up flags now that we have sent event
		if (bPendingMouseStateChange)
		{
			if (CurrentMouseState.Mouse.Left.bDown)
			{
				CurrentMouseState.Mouse.Left.SetStates(false, true, false);
			}
			else
			{
				CurrentMouseState.Mouse.Left.SetStates(false, false, false);
			}

			if (CurrentMouseState.Mouse.Right.bDown)
			{
				CurrentMouseState.Mouse.Right.SetStates(false, true, false);
			}
			else
			{
				CurrentMouseState.Mouse.Right.SetStates(false, false, false);
			}

			bPendingMouseStateChange = false;
		}


		// tick things
		ToolsContext->ToolManager->Tick(DeltaTime);
		ToolsContext->GizmoManager->Tick(DeltaTime);

		// render things
		FRuntimeToolsFrameworkRenderImpl RenderAPI(PDIRenderComponent, SceneView, CurrentViewCameraState);

		if (UGSSceneSettings::GetShowGrid())
			DrawGrid(&RenderAPI);

		ToolsContext->ToolManager->Render(&RenderAPI);
		ToolsContext->GizmoManager->Render(&RenderAPI);

		UGSSceneSubsystem::Get()->RunEndOfFrameSceneActions();

		// force rendering flush so that PDI lines get drawn
		FlushRenderingCommands();
	}
}
//UE_ENABLE_OPTIMIZATION

void URuntimeToolsFrameworkSubsystem::SetContextActor(AToolsContextActor* ActorIn)
{
	ContextActor = ActorIn;
	if (ContextQueriesAPI)
	{
		ContextQueriesAPI->SetContextActor(ContextActor);
	}

}


IToolsContextTransactionsAPI* URuntimeToolsFrameworkSubsystem::GetTransactionsAPI() 
{ 
	return ContextTransactionsAPI.Get(); 
}

FRay3d URuntimeToolsFrameworkSubsystem::GetCurrentCursorRay() const
{
	return CurrentViewProjectionInfo.GetRayAtPixel(PrevMousePosition);
}










void URuntimeToolsFrameworkSubsystem::OnLeftMouseDown()
{
	CurrentMouseState.Mouse.Left.SetStates(true, false, false);
	bPendingMouseStateChange = true;
}

void URuntimeToolsFrameworkSubsystem::OnLeftMouseUp()
{
	CurrentMouseState.Mouse.Left.SetStates(false, false, true);
	bPendingMouseStateChange = true;
}

void URuntimeToolsFrameworkSubsystem::OnRightMouseDown()
{
	CurrentMouseState.Mouse.Right.SetStates(true, false, false);
	bPendingMouseStateChange = true;
}

void URuntimeToolsFrameworkSubsystem::OnRightMouseUp()
{
	CurrentMouseState.Mouse.Right.SetStates(false, false, true);
	bPendingMouseStateChange = true;
}

void URuntimeToolsFrameworkSubsystem::OnRightMouseCapturedExternally()
{
	CurrentMouseState.Mouse.Right.SetStates(false, false, false);
	bPendingMouseStateChange = false;
}

bool URuntimeToolsFrameworkSubsystem::CanActivateToolByName(FString Name)
{
	return true;
}


UInteractiveTool* URuntimeToolsFrameworkSubsystem::BeginToolByName(FString Name)
{
	if (ToolsContext && ToolsContext->ToolManager)
	{
		bool bFound = ToolsContext->ToolManager->SelectActiveToolType(EToolSide::Mouse, Name);
		if (bFound)
		{
			bool bActivated = ToolsContext->ToolManager->ActivateTool(EToolSide::Mouse);
			if (bActivated)
			{
				UInteractiveTool* NewTool = ToolsContext->ToolManager->GetActiveTool(EToolSide::Mouse);
				return NewTool;
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("URuntimeToolsFrameworkSubsystem::BeginToolByName - Failed to Activate Tool of type %s!"), *Name);
			}
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("URuntimeToolsFrameworkSubsystem::BeginToolByName - Tool Type %s Not Registered!"), *Name);
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("URuntimeToolsFrameworkSubsystem::BeginToolByName - Tools Context is not initialized!"));
	}
	return nullptr;
}


bool URuntimeToolsFrameworkSubsystem::HaveActiveTool()
{
	return (ToolsContext != nullptr)
		&& (ToolsContext->ToolManager != nullptr)
		&& ToolsContext->ToolManager->HasActiveTool(EToolSide::Mouse);
}


UInteractiveTool* URuntimeToolsFrameworkSubsystem::GetActiveTool()
{
	return HaveActiveTool() ? ToolsContext->ToolManager->GetActiveTool(EToolSide::Mouse) : nullptr;
}


bool URuntimeToolsFrameworkSubsystem::IsActiveToolAcceptCancelType()
{
	return (ToolsContext != nullptr)
		&& (ToolsContext->ToolManager != nullptr)
		&& ToolsContext->ToolManager->HasActiveTool(EToolSide::Mouse)
		&& ToolsContext->ToolManager->GetActiveTool(EToolSide::Mouse)->HasAccept();
}

bool URuntimeToolsFrameworkSubsystem::CanAcceptActiveTool()
{
	return (ToolsContext != nullptr)
		&& (ToolsContext->ToolManager != nullptr)
		&& ToolsContext->ToolManager->CanAcceptActiveTool(EToolSide::Mouse);
}

bool URuntimeToolsFrameworkSubsystem::AcceptActiveTool()
{
	if (ToolsContext && ToolsContext->ToolManager)
	{
		bool bActive = ToolsContext->ToolManager->HasActiveTool(EToolSide::Mouse);
		if (bActive)
		{
			bool bCanAccept = ToolsContext->ToolManager->CanAcceptActiveTool(EToolSide::Mouse);
			if (bCanAccept)
			{
				ToolsContext->ToolManager->DeactivateTool(EToolSide::Mouse, EToolShutdownType::Accept);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("URuntimeToolsFrameworkSubsystem::AcceptActiveTool - Cannot Accept Active Tool!"));
			}
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("URuntimeToolsFrameworkSubsystem::AcceptActiveTool - No Active Tool!"));
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("URuntimeToolsFrameworkSubsystem::AcceptActiveTool - Tools Context is not initialized!"));
	}

	InternalConsistencyChecks();
	return false;
}


bool URuntimeToolsFrameworkSubsystem::CancelOrCompleteActiveTool(bool bForceShutdown)
{
	if (ToolsContext && ToolsContext->ToolManager)
	{
		bool bActive = ToolsContext->ToolManager->HasActiveTool(EToolSide::Mouse);
		if (bActive)
		{
			// Give the active tool a chance to consume the cancel via the nested-accept-cancel
			// interface (e.g. a paint tool requiring multiple Escape presses to exit).
			if (!bForceShutdown)
			{
				UInteractiveTool* ActiveTool = ToolsContext->ToolManager->GetActiveTool(EToolSide::Mouse);
				if (IInteractiveToolNestedAcceptCancelAPI* NestedAPI = Cast<IInteractiveToolNestedAcceptCancelAPI>(ActiveTool))
				{
					if (NestedAPI->SupportsNestedCancelCommand() && NestedAPI->CanCurrentlyNestedCancel())
					{
						if (NestedAPI->ExecuteNestedCancelCommand())
							return true;
					}
				}
			}

			EToolShutdownType ShutdownType = ToolsContext->ToolManager->CanCancelActiveTool(EToolSide::Mouse) ?
				EToolShutdownType::Cancel : EToolShutdownType::Completed;
			ToolsContext->ToolManager->DeactivateTool(EToolSide::Mouse, ShutdownType);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("URuntimeToolsFrameworkSubsystem::CancelOrCompleteActiveTool - No Active Tool!"));
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("URuntimeToolsFrameworkSubsystem::CancelOrCompleteActiveTool - Tools Context is not initialized!"));
	}

	InternalConsistencyChecks();
	return false;
}



void URuntimeToolsFrameworkSubsystem::InternalConsistencyChecks()
{
	if (GetSceneHistory())
	{
		if (!ensure(GetSceneHistory()->IsBuildingTransaction() == false))
		{
			UE_LOG(LogTemp, Warning, TEXT("[URuntimeToolsFrameworkSubsystem::InternalConsistencyChecks] still Building Transaction! Likely forgot to EndTransaction() somewhere!!"));
		}
	}
}



TArray<UObject*> URuntimeToolsFrameworkSubsystem::GetActiveToolPropertySets()
{
	TArray<UObject*> Result;
	if (HaveActiveTool())
	{
		Result = ToolsContext->ToolManager->GetActiveTool(EToolSide::Mouse)->GetToolProperties();
	}
	return Result;
}



UDynamicMeshSO* URuntimeToolsFrameworkSubsystem::ImportMeshSceneObject(const FString ImportPath, bool bFlipOrientation)
{
	FString UsePath = ImportPath;
	if (FPaths::FileExists(UsePath) == false && FPaths::IsRelative(UsePath))
	{
		UsePath = FPaths::ProjectContentDir() + ImportPath;
	}

	UGeneratedMesh* ImportMesh = NewObject<UGeneratedMesh>();
	if (ImportMesh->ReadMeshFromFile(UsePath, bFlipOrientation) == false)
	{
		ImportMesh->AppendSphere(200, 8, 8);
	}

	UDynamicMeshSO* SceneObject = UGSSceneSubsystem::Get()->CreateNewMeshSceneObject(
		[&](UDynamicMeshSO& NewMeshSO) {
			NewMeshSO.Initialize(TargetWorld, ImportMesh->GetMesh().Get());
		});

	return SceneObject;
}

void URuntimeToolsFrameworkSubsystem::CaptureScreenshot()
{
	UGameViewportClient* ViewportClient = TargetWorld->GetGameViewport();
	ViewportClient->GetGameViewport()->TakeHighResScreenShot();
}


bool URuntimeToolsFrameworkSubsystem::GetActiveToolWorldFocusBox(FBox& BoxOut)
{
	if (UInteractiveTool* Tool = GetActiveTool()) {
		if (IInteractiveToolCameraFocusAPI* FocusAPI = Cast<IInteractiveToolCameraFocusAPI>(Tool)) {
			if (FocusAPI->SupportsWorldSpaceFocusBox()) {
				BoxOut = FocusAPI->GetWorldSpaceFocusBox();
				return true;
			}
		}
	}
	return false;
}

bool URuntimeToolsFrameworkSubsystem::GetActiveToolWorldFocusPoint(const FRay& WorldRay, FVector& PointOut)
{
	if (UInteractiveTool* Tool = GetActiveTool()) {
		if (IInteractiveToolCameraFocusAPI* FocusAPI = Cast<IInteractiveToolCameraFocusAPI>(Tool)) {
			if (FocusAPI->SupportsWorldSpaceFocusPoint()) {
				if ( FocusAPI->GetWorldSpaceFocusPoint(WorldRay,PointOut) )
					return true;
			}
		}
	}
	return false;
}



void URuntimeToolsFrameworkSubsystem::SetCurrentCoordinateSystem(EToolContextCoordinateSystem CoordSystem) 
{ 
	UGSSceneSettings::SetActiveGizmoCoordSystem(CoordSystem);
	CurrentCoordinateSystem = UGSSceneSettings::GetActiveGizmoCoordSystem();
}

void URuntimeToolsFrameworkSubsystem::CycleCurrentCoordinateSystem() 
{ 
	int32 CurCoordSystem = (int)CurrentCoordinateSystem;
	int32 NewCoordSystem = (CurCoordSystem + 1) % 2;
	SetCurrentCoordinateSystem( (EToolContextCoordinateSystem)(NewCoordSystem) );
}

void URuntimeToolsFrameworkSubsystem::UpdateGizmoRelatedState()
{
	TransformInteraction->SetSelectedGizmoEnabled(UGSSceneSettings::GetShowSelectedObjectsGizmo());
	CurrentCoordinateSystem = UGSSceneSettings::GetActiveGizmoCoordSystem();
}


void URuntimeToolsFrameworkSubsystem::AddAllPropertySetKeepalives(UInteractiveTool* Tool)
{
	TArray<UObject*> PropertySets = Tool->GetToolProperties(false);
	for (UObject* PropSetObj : PropertySets)
	{
		if (UInteractiveToolPropertySet* PropertySet = Cast<UInteractiveToolPropertySet>(PropSetObj))
		{
			AddPropertySetKeepalive(PropertySet);
		}
	}
}


void URuntimeToolsFrameworkSubsystem::AddPropertySetKeepalive(UInteractiveToolPropertySet* PropertySet)
{
	if (ensure(PropertySet != nullptr))
	{
		bool bCached = false;
		
		UInteractiveToolPropertySet* CDO = GetMutableDefault<UInteractiveToolPropertySet>(PropertySet->GetClass());

		// In UE4 ITF, There was a simple uproperty UObject* UInteractiveToolPropertySet::CachedProperties we had to keep alive
		// In UE5 ITF, this was changed to a TMap<FString, TObjectPtr<UInteractiveToolPropertySet>>
		// Parsing out the UObjects inside the Map is much more complicated...
		// Code here is based on what I learned from engine file CustomizableObjectEditor.cpp
		// The critical difference is figuring out the correct pointer to pass to ContainerPtrToValuePtr()
		// For top-level properties it is the CDO but for a Map it is...not
		for (TFieldIterator<FProperty> It(PropertySet->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FString Name = It->GetName();
			if (Name == TEXT("CachedPropertiesMap"))
			{
				const FProperty* Property = *It;
				const uint8* PropertyValuePtr = Property->ContainerPtrToValuePtr<uint8>(CDO, 0);

				// if it's a map property...
				if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
				{
					// iterate through map values...
					FScriptMapHelper MapHelper(MapProperty, PropertyValuePtr);
					for (FScriptMapHelper::FIterator MapIt = MapHelper.CreateIterator(); MapIt; ++MapIt)
					{
						// pretty sure ValueProp->ArrayDim is always 1?
						const uint8* MapValuePtr = MapHelper.GetPairPtr(MapIt);
						for (int32 Index = 0; Index < MapProperty->ValueProp->ArrayDim; ++Index)
						{
							// now make sure it's an object property
							const uint8* InternalValuePtr = MapProperty->ValueProp->ContainerPtrToValuePtr<uint8>(MapValuePtr, Index);
							if (const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(MapProperty->ValueProp))
							{
								// find the uobject
								if (UObject* ObjectValue = ObjectProperty->GetObjectPropertyValue(InternalValuePtr))
								{
									PropertySetKeepAlives.AddUnique(ObjectValue);
									//UE_LOG(LogTemp, Warning, TEXT("ADDING %s to Root Set (path %s)"), *ObjectValue->GetName(), *ObjectValue->GetPathName());
									ObjectValue->AddToRoot();
									bCached = true;
								}
							}
						}

					}

				}
			}
		}

		if (bCached == false)
		{
			FString PropSetName;
			PropertySet->GetClass()->GetName(PropSetName);
			UE_LOG(LogTemp, Warning, TEXT("Failed to find PropertySet Keepalive for %s!"), *PropSetName);
		}
	}
}




void URuntimeToolsFrameworkSubsystem::DrawGrid(IToolsContextRenderAPI* RenderAPI) const
{
	FPrimitiveDrawInterface* PDI = RenderAPI->GetPrimitiveDrawInterface();

	const FViewCameraState CameraState = RenderAPI->GetCameraState();
	const float PDIScale = CameraState.GetPDIScalingFactor();

	// both frame and transform are used ?!?
	const UE::Geometry::FFrame3d DrawFrame = UE::Geometry::FFrame3d();
	const FTransform DrawTransform = FTransform::Identity;

	//const float GridThickness = 1.5f * PDIScale;
	const float GridThickness = 2.0f;
	//constexpr FColor GridColor(128, 128, 128, 32);
	constexpr FColor GridColor(112, 112, 112, 32);// 
	//constexpr FColor GridColor(96, 96, 96, 32);
	static constexpr bool bDepthTested = true;

	FVector GroundPoint(CameraState.Position.X, CameraState.Position.Y, 0);
	double CameraHeight = UE::Geometry::Distance(CameraState.Position, GroundPoint);
	double CameraHitDist = 0;
	FVector GroundHitPoint;
	if (DrawFrame.RayPlaneIntersection(CameraState.Position, CameraState.Forward(), 2, GroundHitPoint))
		CameraHitDist = UE::Geometry::Distance(CameraState.Position, GroundHitPoint);
	CameraHitDist = std::clamp(CameraHitDist, 1.0, 5000.0);

	// TODO should include scene size here?
	double GridRadius = std::max(1000.0, (CameraHitDist + CameraHeight)*0.5 );
	//double GridRadius = 1000.0;
	FVector GridExtent(GridRadius, GridRadius, 0);

	// actual location here doesn't seem to have any effect? only extents are used? grid is always centered in DrawFrame...
	FVector WorldMaxBounds = GroundPoint + GridExtent;
	FVector WorldMinBounds = GroundPoint - GridExtent;

	// wtf does this do...
	double ZoomFactor = std::min(CameraHeight, CameraHitDist);

	constexpr int32 Levels = 3;

	TArray<FColor> Colors;
	Colors.Add(GridColor);

	const double Scale = 50.0; // Settings->GridScale;
	constexpr int32 MaxLevelDensity = 100;
	constexpr int32 Subdivision = 2;

	MeshDebugDraw::DrawHierarchicalGrid(Scale, ZoomFactor / Scale, MaxLevelDensity, WorldMaxBounds, WorldMinBounds, Levels, Subdivision, Colors, DrawFrame, GridThickness, bDepthTested, PDI, DrawTransform);
}