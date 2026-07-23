#include "RuntimeToolsFramework/ToolsContextHUD.h"
#include "Engine/Canvas.h"
#include "Engine.h"
#include "GSToolsSystem.h"

#include "RuntimeToolsFramework/ToolsContextActor.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"


class FHUDRenderImpl : public IToolsContextRenderAPI
{
public:
	UToolsContextRenderComponent* RenderComponent;
	TSharedPtr<FPrimitiveDrawInterface> PDI;
	const FSceneView* SceneView;
	FViewCameraState ViewCameraState;

	FHUDRenderImpl(UToolsContextRenderComponent* RenderComponentIn, const FSceneView* ViewIn, FViewCameraState CameraState)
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


void AToolsContextHUD::DrawHUD()
{
	float DPIScale = Canvas->Canvas->GetDPIScale();
	GS::SetCurrentDPIScale(DPIScale);

    Super::DrawHUD();

	URuntimeToolsFrameworkSubsystem* ITFSubsystem = URuntimeToolsFrameworkSubsystem::Get();
	AToolsContextActor* ContextActor = ITFSubsystem->ContextActor;

    UWorld* TargetWorld = GetWorld();

	// This block constructing the SceneView is the same as is done in URuntimeToolsFrameworkSubsystem::Tick().
	// It's not clear if it would somehow be possible to share these? 
	// Do we actually need to make new ones every frame?
	// (seems like yes as ViewLocation/Rotation will be changing...although it lists those as 'out' variables...)

    UGameViewportClient* ViewportClient = TargetWorld->GetGameViewport();
	FSceneViewport* Viewport = ViewportClient->GetGameViewport();

	FEngineShowFlags* ShowFlags = ViewportClient->GetEngineShowFlags();
	FSceneViewFamilyContext ViewFamily(FSceneViewFamily::ConstructionValues(
		ViewportClient->Viewport, TargetWorld->Scene, *ShowFlags)
		.SetRealtimeUpdate(true));

	ULocalPlayer* LocalPlayer = Cast<ULocalPlayer>(ContextActor->PlayerController->Player);
	FVector ViewLocation;
	FRotator ViewRotation;
	FSceneView* SceneView = LocalPlayer->CalcSceneView(&ViewFamily,  /*out*/ ViewLocation, /*out*/ ViewRotation, LocalPlayer->ViewportClient->Viewport);
	if (SceneView == nullptr) {
		ensure(false);
		return;		// abort abort
	}

	FHUDRenderImpl RenderAPI(ITFSubsystem->PDIRenderComponent, SceneView, ITFSubsystem->GetCurrentViewCameraState());

	ITFSubsystem->GetToolManager()->DrawHUD(Canvas->Canvas, &RenderAPI);
	ITFSubsystem->GetGizmoManager()->DrawHUD(Canvas->Canvas, &RenderAPI);

	// FSceneViewFamilyContext destructor frees the allocated SceneView
}