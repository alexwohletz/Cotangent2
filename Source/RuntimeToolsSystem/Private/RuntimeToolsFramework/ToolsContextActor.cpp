#include "RuntimeToolsFramework/ToolsContextActor.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "InputCoreTypes.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Components/InputComponent.h"
#include "GSToolsSystem.h"

#include "FrameTypes.h"

using namespace UE::Geometry;

// Sets default values
AToolsContextActor::AToolsContextActor()
{
 	// Set this pawn to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;
}

void AToolsContextActor::PostActorCreated()
{
}

// Called when the game starts or when spawned
void AToolsContextActor::BeginPlay()
{
	Super::BeginPlay();
	
	UGameInstance* GameInstance = GetGameInstance();
	ToolsSystem = UGameInstance::GetSubsystem<URuntimeToolsFrameworkSubsystem>(GameInstance);
	ToolsSystem->SetContextActor(this);

	FQuat Orientation = (FQuat)PlayerController->GetControlRotation();
	FVector Forward = Orientation.GetForwardVector();
	FVector CameraLocation = GetActorLocation();
	FPlane Ground(FVector::Zero(), FVector::UnitZ());
	FVector OrbitOrigin = FMath::RayPlaneIntersection(CameraLocation, Forward, Ground);
	OrbitDistance = Distance(OrbitOrigin, CameraLocation);
}

void AToolsContextActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
}


// Called every frame
void AToolsContextActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	//if (CurrentInteractionMode == EToolActorInteractionMode::AltCameraControl)
	//	DrawDebugCoordinateSystem(GetWorld(), GetOrbitPoint(), FRotator(), 5.0f, false, -1.0f, SDPG_Foreground, 0.0f);
}


void AToolsContextActor::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	// do not want default player input behavior
	//Super::SetupPlayerInputComponent(PlayerInputComponent);
	
	// only allow these keys if RMB is down?
	// disabling fly input for now...seems like the BindAxis functions always fire even if the delta is zero
	// can probably implement this ourselves using key down/up events and tick...
	//UPlayerInput::AddEngineDefinedAxisMapping(FInputAxisKeyMapping("TFPawn_MoveForward", EKeys::W, 1.f));
	//UPlayerInput::AddEngineDefinedAxisMapping(FInputAxisKeyMapping("TFPawn_MoveForward", EKeys::S, -1.f));
	//UPlayerInput::AddEngineDefinedAxisMapping(FInputAxisKeyMapping("TFPawn_MoveRight", EKeys::A, -1.f));
	//UPlayerInput::AddEngineDefinedAxisMapping(FInputAxisKeyMapping("TFPawn_MoveRight", EKeys::D, 1.f));
	//UPlayerInput::AddEngineDefinedAxisMapping(FInputAxisKeyMapping("TFPawn_MoveUp", EKeys::E, 1.f));
	//UPlayerInput::AddEngineDefinedAxisMapping(FInputAxisKeyMapping("TFPawn_MoveUp", EKeys::Q, -1.f));
	//PlayerInputComponent->BindAxis("TFPawn_MoveForward", this, &AToolsContextActor::OnMoveForwardKeyAxis);
	//PlayerInputComponent->BindAxis("TFPawn_MoveRight", this, &AToolsContextActor::OnMoveRightKeyAxis);
	//PlayerInputComponent->BindAxis("TFPawn_MoveUp", this, &AToolsContextActor::OnMoveUpKeyAxis);


	UPlayerInput::AddEngineDefinedActionMapping(FInputActionKeyMapping("StandardAltButton", EKeys::LeftAlt));
	UPlayerInput::AddEngineDefinedActionMapping(FInputActionKeyMapping("StandardAltButton", EKeys::RightAlt));
	PlayerInputComponent->BindAction("StandardAltButton", IE_Pressed, this, &AToolsContextActor::OnAltKeyDown);
	PlayerInputComponent->BindAction("StandardAltButton", IE_Released, this, &AToolsContextActor::OnAltKeyUp);

	
	// [RMS] AddEngineDefinedActionMapping() does not work with EKeys::LeftMouseButton (can't figure out why...)
	// As a workaround, I have added a "LeftMouseButtonAction" mapping in the Input section of Project Settings
	//UPlayerInput::AddEngineDefinedActionMapping(FInputActionKeyMapping("StandardLeftMouseButton", EKeys::LeftMouseButton));
	//PlayerInputComponent->BindAction("StandardMouseLeftButton", IE_Pressed, this, &AToolsContextActor::OnLeftMouseDown);
	//PlayerInputComponent->BindAction("StandardMouseLeftButton", IE_Released, this, &AToolsContextActor::OnLeftMouseUp);
	PlayerInputComponent->BindAction("LeftMouseButtonAction", IE_Pressed, this, &AToolsContextActor::OnLeftMouseDown);
	PlayerInputComponent->BindAction("LeftMouseButtonAction", IE_Released, this, &AToolsContextActor::OnLeftMouseUp);


	UPlayerInput::AddEngineDefinedActionMapping(FInputActionKeyMapping("StandardMiddleMouseButton", EKeys::MiddleMouseButton));
	PlayerInputComponent->BindAction("StandardMiddleMouseButton", IE_Pressed, this, &AToolsContextActor::OnMiddleMouseDown);
	PlayerInputComponent->BindAction("StandardMiddleMouseButton", IE_Released, this, &AToolsContextActor::OnMiddleMouseUp);

	UPlayerInput::AddEngineDefinedActionMapping(FInputActionKeyMapping("StandardRightMouseButton", EKeys::RightMouseButton));
	PlayerInputComponent->BindAction("StandardRightMouseButton", IE_Pressed, this, &AToolsContextActor::OnRightMouseDown);
	PlayerInputComponent->BindAction("StandardRightMouseButton", IE_Released, this, &AToolsContextActor::OnRightMouseUp);

	InputComponent->BindAxis("MouseMovementX", this, &AToolsContextActor::OnMouseMoveX);
	InputComponent->BindAxis("MouseMovementY", this, &AToolsContextActor::OnMouseMoveY);

	// generally bound to enter
	InputComponent->BindAction("ActiveToolAccept", IE_Released, this, &AToolsContextActor::OnToolAccept);
	// generally bound to escape
	InputComponent->BindAction("ActiveToolExit", IE_Released, this, &AToolsContextActor::OnToolExit);

	// generally bound to ctrl+z
	//InputComponent->BindAction("UndoAction", IE_Released, this, &AToolsContextActor::OnUndo);
	// generally bound to ctrl+y
	//InputComponent->BindAction("RedoAction", IE_Released, this, &AToolsContextActor::OnRedo);

	// generally bound to delete
	//InputComponent->BindAction("DeleteAction", IE_Released, this, &AToolsContextActor::OnDelete);

	// generally bound to F,C
	//InputComponent->BindAction("FocusAction", IE_Released, this, &AToolsContextActor::OnFocus);
	//InputComponent->BindAction("CenterAction", IE_Released, this, &AToolsContextActor::OnCenter);
}


FTransform AToolsContextActor::GetCameraFrame() const
{
	// actor transform is wrong orientation somehow? maybe like FPS game, ie free-look? Can config in PlayerController?
	//return GetActorTransform();
	return FTransform((FQuat)Controller->GetControlRotation(), GetActorLocation());
}

void AToolsContextActor::UpdateCameraFrame(FTransform NewTransform)
{
	SetActorTransform(NewTransform, false, nullptr, ETeleportType::ResetPhysics);
	Controller->SetControlRotation((FRotator)NewTransform.GetRotation());
	// this function kinda does above, but is badly broken somehow...
	//Controller->SetInitialLocationAndRotation(NewTransform.GetLocation(), (FRotator)NewTransform.GetRotation());
}

FVector AToolsContextActor::GetOrbitPoint() const
{
	FTransform Frame = GetCameraFrame();
	return Frame.TransformPosition(FVector(OrbitDistance, 0, 0));
}


void AToolsContextActor::OnLeftMouseDown()
{
	bIsLeftMouseDown = true;

	// if we are in right-mouse cam mode and we press left, ignore it
	if (CurrentInteractionMode == EToolActorInteractionMode::RightMouseCameraControl)
	{
		ensure(ToolsSystem->IsCapturingMouse() == false);
	}
	else if (CurrentInteractionMode == EToolActorInteractionMode::AltCameraControl)
	{
		// do orbit
		ensure(ToolsSystem->IsCapturingMouse() == false);
		return;
	}
	else
	{
		ToolsSystem->OnLeftMouseDown();
	}
}


void AToolsContextActor::OnLeftMouseUp()
{
	bIsLeftMouseDown = false;

	// if we are in right-mouse cam mode and we press left, ignore it
	if (CurrentInteractionMode == EToolActorInteractionMode::RightMouseCameraControl)
	{
		ensure(ToolsSystem->IsCapturingMouse() == false);
	}
	else if (CurrentInteractionMode == EToolActorInteractionMode::AltCameraControl)
	{
		// end orbit
		ensure(ToolsSystem->IsCapturingMouse() == false);
		return;
	}
	else
	{
		ToolsSystem->OnLeftMouseUp();
	}
}



void AToolsContextActor::OnMiddleMouseDown()
{
	bIsMiddleMouseDown = true;

	if (CurrentInteractionMode == EToolActorInteractionMode::AltCameraControl)
	{
		// want to start pan...
	}
}

void AToolsContextActor::OnMiddleMouseUp()
{
	bIsMiddleMouseDown = false;

	if (CurrentInteractionMode == EToolActorInteractionMode::AltCameraControl)
	{
		// want to end pan...
	}
}


void AToolsContextActor::OnRightMouseDown()
{
	bIsRightMouseDown = true;

	// If tool system is capturing the mouse due to another button, ignore this right-mouse
	if (ToolsSystem && ToolsSystem->IsCapturingMouse())
	{
		ensure(CurrentInteractionMode == EToolActorInteractionMode::NoInteraction);
		return;
	}

	if (CurrentInteractionMode == EToolActorInteractionMode::NoInteraction)
	{
		// give tool system a chance to capture right-mouse. If it doesn't, 
		// it will never see the mouse-up, we will send a cancel instead
		ToolsSystem->OnRightMouseDown();

		CurrentInteractionMode = EToolActorInteractionMode::PendingRightMouseCameraControl;
	}
	else if (CurrentInteractionMode == EToolActorInteractionMode::AltCameraControl)
	{
		// want to start dolly...
	}
}

void AToolsContextActor::OnRightMouseUp()
{
	bIsRightMouseDown = false;

	if (ToolsSystem && ToolsSystem->IsCapturingMouse())
	{
		// might be capturing left or right. 
		// if it's left, we never sent the right-mouse-down
		if ( bIsLeftMouseDown == false )
			ToolsSystem->OnRightMouseUp();
		CurrentInteractionMode = EToolActorInteractionMode::NoInteraction;
		return;
	}

	if (CurrentInteractionMode == EToolActorInteractionMode::RightMouseCameraControl || 
		CurrentInteractionMode == EToolActorInteractionMode::PendingRightMouseCameraControl)
	{
		CurrentInteractionMode = EToolActorInteractionMode::NoInteraction;
	}
	else if (CurrentInteractionMode == EToolActorInteractionMode::AltCameraControl)
	{
		// end dolly
	}
}




void AToolsContextActor::OnAltKeyDown()
{
	bIsAltKeyDown = true;

	// if we are in right-mouse cam mode and we press alt, ignore it
	if (CurrentInteractionMode == EToolActorInteractionMode::RightMouseCameraControl)
	{
		ensure(ToolsSystem->IsCapturingMouse() == false);
	}
	else if (ToolsSystem->IsCapturingMouse())
	{
		// if tool system is capturing, ignore alt
	}
	else
	{
		// switch to alt-camera control
		CurrentInteractionMode = EToolActorInteractionMode::AltCameraControl;
	}
}



void AToolsContextActor::OnAltKeyUp()
{
	bIsAltKeyDown = false;

	// if we are in right-mouse cam mode and we release alt, ignore it
	if (CurrentInteractionMode == EToolActorInteractionMode::RightMouseCameraControl)
	{
		ensure(ToolsSystem->IsCapturingMouse() == false);
	}
	else if (ToolsSystem->IsCapturingMouse())
	{
		// if tool system is capturing, ignore alt
	}
	else if (CurrentInteractionMode == EToolActorInteractionMode::AltCameraControl)
	{
		// switch out of alt-camera control
		CurrentInteractionMode = EToolActorInteractionMode::NoInteraction;
	}
}



bool AToolsContextActor::ProcessPendingRightCameraControl()
{
	// When right mouse was pressed, we sent the right-down to ToolsSystem and set the Pending state.
	// At this point either the ToolSystem has started capturing, and we will stay out of camera mode,
	// or it has not, and we will enter camera mode.
	//
	// Except! This function is called from OnMouseMoveX()/Y(), which are not part of Tick processing.
	// So we can get a mouse-move after the call to ToolsSystem->OnRightMouseDown() but before ToolsSystem::Tick()!
	// Currently handling this by deferring switch to rightcam-control until ToolsSystem->HasPendingMouseStateChange() returns false
	// 
	if (CurrentInteractionMode == EToolActorInteractionMode::PendingRightMouseCameraControl)
	{
		if (ToolsSystem->IsCapturingMouse())
		{
			CurrentInteractionMode = EToolActorInteractionMode::NoInteraction;
			return true;
		}

		if (ToolsSystem->HasPendingMouseStateChange())
			return true;

		// if we are entering camera mode we need to tell the ToolSystem to disregard the mouse-down we sent
		ToolsSystem->OnRightMouseCapturedExternally();
		CurrentInteractionMode = EToolActorInteractionMode::RightMouseCameraControl;
	}
	return false;
}



static float RotateSpeed = 3.0f;
static float PanSpeed = 15.0f;
static float ZoomSpeed = 15.0f;
static float FlySpeed = 3.0f;


void AToolsContextActor::OnMouseMoveX(float MoveX)
{
	if (MoveX == 0)
		return;

	if (ProcessPendingRightCameraControl())
		return;

	MoveX *= GS::GetCurrentDPIScale();

	if (CurrentInteractionMode == EToolActorInteractionMode::RightMouseCameraControl)
	{
		ADefaultPawn::AddControllerYawInput(MoveX);
	}
	else if (CurrentInteractionMode == EToolActorInteractionMode::AltCameraControl)
	{
		if (bIsLeftMouseDown)
		{
			FFrame3d CurCamFrame = (FFrame3d)GetCameraFrame();
			FVector OrbitOrigin = GetOrbitPoint();

			double Dist = Distance(CurCamFrame.Origin, OrbitOrigin);
			FVector3d VecToEye = -CurCamFrame.X();		// FQuat.GetForwardVector;
			
			FQuaterniond Rotation(FVector3d::UnitZ(), RotateSpeed*MoveX, true);
			FVector3d RotatedEyeVec = Normalized(Rotation * VecToEye);
			FVector3d NewCamPos = OrbitOrigin + Dist * RotatedEyeVec;
			FFrame3d NewCamFrame(NewCamPos, CurCamFrame.Rotation);
			NewCamFrame.Rotate(Rotation);		// can we accumulate drift here?

			UpdateCameraFrame(NewCamFrame.ToFTransform());
		}
		else if (bIsMiddleMouseDown)
		{
			FFrame3d CamFrame = (FFrame3d)GetCameraFrame();
			CamFrame.Origin += PanSpeed * -MoveX * CamFrame.Y();
			UpdateCameraFrame(CamFrame.ToFTransform());
			//ADefaultPawn::MoveRight(-PanSpeed * MoveX);
		}
		else if (bIsRightMouseDown)
		{
			FFrame3d CurCamFrame = (FFrame3d)GetCameraFrame();
			FVector3d OrbitOrigin = GetOrbitPoint();
			FVector3d ForwardVec = CurCamFrame.X();

			FVector3d NewCamPos = CurCamFrame.Origin + ZoomSpeed * MoveX * CurCamFrame.X();
			double dirDot = (OrbitOrigin - NewCamPos).Dot(ForwardVec);
			if (dirDot < 0)
				return;

			FFrame3d NewCamFrame(NewCamPos, CurCamFrame.Rotation);
			UpdateCameraFrame(NewCamFrame.ToFTransform());

			double NewDist = Distance(NewCamPos, OrbitOrigin);
			OrbitDistance = NewDist;
		}
	}
	else
	{
	}
}



void AToolsContextActor::OnMouseMoveY(float MoveY)
{
	if (MoveY == 0)
		return;

	if (ProcessPendingRightCameraControl())
		return;

	MoveY *= GS::GetCurrentDPIScale();

	if (CurrentInteractionMode == EToolActorInteractionMode::RightMouseCameraControl)
	{
		ADefaultPawn::AddControllerPitchInput(-MoveY);
	}
	else if (CurrentInteractionMode == EToolActorInteractionMode::AltCameraControl)
	{
		if (bIsLeftMouseDown)
		{
			FFrame3d CurCamFrame = (FFrame3d)GetCameraFrame();
			FVector OrbitOrigin = GetOrbitPoint();

			double Dist = Distance(CurCamFrame.Origin, OrbitOrigin);
			FVector3d VecToEye = -CurCamFrame.X();		// FQuat.GetForwardVector;

			FQuaterniond Rotation(CurCamFrame.Y(), -RotateSpeed*MoveY, true);
			FVector3d RotatedEyeVec = Normalized(Rotation * VecToEye);

			FVector3d PlaneLookVec(VecToEye.X, VecToEye.Y, 0);
			PlaneLookVec.Normalize();
			double NewAngle = UE::Geometry::AngleD(PlaneLookVec, RotatedEyeVec);
			if (fabs(NewAngle) > 89)
				return;		// clamp vertical rotation			

			FVector3d NewCamPos = OrbitOrigin + Dist * RotatedEyeVec;
			FFrame3d NewCamFrame(NewCamPos, CurCamFrame.Rotation);
			NewCamFrame.Rotate(Rotation);		// can we accumulate drift here?

			UpdateCameraFrame(NewCamFrame.ToFTransform());
		}
		else if (bIsMiddleMouseDown)
		{
			FFrame3d CamFrame = (FFrame3d)GetCameraFrame();
			CamFrame.Origin += PanSpeed * -MoveY * CamFrame.Z();
			UpdateCameraFrame(CamFrame.ToFTransform());
			//ADefaultPawn::MoveUp_World(-PanSpeed * MoveY);
		}
		else if (bIsRightMouseDown)
		{
			FFrame3d CurCamFrame = (FFrame3d)GetCameraFrame();
			FVector3d OrbitOrigin = GetOrbitPoint();
			FVector3d ForwardVec = CurCamFrame.X();

			FVector3d NewCamPos = CurCamFrame.Origin - ZoomSpeed*MoveY * CurCamFrame.X();
			double dirDot = (OrbitOrigin - NewCamPos).Dot(ForwardVec);
			if (dirDot < 0)
				return;

			FFrame3d NewCamFrame(NewCamPos, CurCamFrame.Rotation);
			UpdateCameraFrame(NewCamFrame.ToFTransform());

			double NewDist = Distance(NewCamPos, OrbitOrigin);
			OrbitDistance = NewDist;
		}

	}
	else
	{
	}
}




void AToolsContextActor::OnMoveForwardKeyAxis(float MoveDelta)
{
	if (MoveDelta == 0) 
		return;
	if (ProcessPendingRightCameraControl())
		return;

	if (CurrentInteractionMode == EToolActorInteractionMode::RightMouseCameraControl)
	{
		ADefaultPawn::MoveForward(FlySpeed*MoveDelta);
	}
}
void AToolsContextActor::OnMoveRightKeyAxis(float MoveDelta)
{
	if (MoveDelta == 0) 
		return;
	if (ProcessPendingRightCameraControl())
		return;

	if (CurrentInteractionMode == EToolActorInteractionMode::RightMouseCameraControl)
	{
		ADefaultPawn::MoveRight(FlySpeed*MoveDelta);
	}
}
void AToolsContextActor::OnMoveUpKeyAxis(float MoveDelta)
{
	if (MoveDelta == 0)
		return;
	if (ProcessPendingRightCameraControl())
		return;

	if (CurrentInteractionMode == EToolActorInteractionMode::RightMouseCameraControl)
	{
		ADefaultPawn::MoveUp_World(FlySpeed*MoveDelta);
	}
}




void AToolsContextActor::OnToolAccept()
{
	ToolsSystem->AcceptActiveTool();
}

void AToolsContextActor::OnToolExit()
{
	ToolsSystem->CancelOrCompleteActiveTool();
}

void AToolsContextActor::OnUndo()
{
	ToolsSystem->GetSceneHistory()->Undo();
}

void AToolsContextActor::OnRedo()
{
	ToolsSystem->GetSceneHistory()->Redo();
}

void AToolsContextActor::OnDelete()
{
	if (ToolsSystem->HaveActiveTool() == false)
	{
		UGSSceneSubsystem::Get()->DeleteSelectedSceneObjects();
	}
}

void AToolsContextActor::OnFocus()
{
	FBox FocusBounds;
	if ( URuntimeToolsFrameworkSubsystem::Get()->GetActiveToolWorldFocusBox(FocusBounds) == false ) {
		FocusBounds = UGSSceneSubsystem::Get()->GetActiveSelectionBounds();
	}

	double CamDist = 3.0 * FocusBounds.GetExtent().Length();
	FVector Center = FocusBounds.GetCenter();

	FQuat Orientation = (FQuat)Controller->GetControlRotation();
	FVector Forward = Orientation.GetForwardVector();
	FVector NewCamPos = Center - CamDist * Forward;

	SetActorLocation(NewCamPos, false, nullptr, ETeleportType::ResetPhysics);

	OrbitDistance = Distance(NewCamPos, Center);
}

void AToolsContextActor::OnCenter()
{
	FRay3d CursorRay = URuntimeToolsFrameworkSubsystem::Get()->GetCurrentCursorRay();
	
	TArray<FVector3d, TInlineAllocator<2>> FocusPoints;
	FVector3d Tmp = FVector3d::Zero();

	if (URuntimeToolsFrameworkSubsystem::Get()->GetActiveToolWorldFocusPoint(CursorRay, Tmp))
		FocusPoints.Add(Tmp);

	FGSHitResult HitResult;
	if (UGSSceneSubsystem::Get()->FindNearestHitObject(CursorRay, HitResult))
		FocusPoints.Add(HitResult.HitPoint);

	if (FocusPoints.Num() == 0)
		return;

	Algo::Sort(FocusPoints, [&](const FVector3d& A, const FVector3d& B) {
		return CursorRay.GetParameter(A) < CursorRay.GetParameter(B);
	});
	FVector3d FocusPoint = FocusPoints[0];


	FTransform CurFrame = GetCameraFrame();
	FFrame3d HitPlane(FocusPoint, CurFrame.GetRotation().GetForwardVector());
	FVector CurViewVecPlanePos; 
	if (HitPlane.RayPlaneIntersection(CurFrame.GetLocation(), CurFrame.GetRotation().GetForwardVector(), 2, CurViewVecPlanePos))
	{
		FVector Delta = FocusPoint - CurViewVecPlanePos;
		CurFrame.AddToTranslation(Delta);
		UpdateCameraFrame(CurFrame);
		OrbitDistance = Distance(FocusPoint, CurFrame.GetLocation());
	}
}



void AToolsContextActor::PossessedBy(AController* inController)
{
	this->PlayerController = Cast<APlayerController>(inController);
	//if (ensure(this->PlayerController))
	//{
	//	UE_LOG(LogTemp, Warning, TEXT("Got Player Controller!"));
	//}
}