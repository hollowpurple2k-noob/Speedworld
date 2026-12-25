#include "SpeedworldVehiclePawn.h"

#include "Camera/CameraComponent.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/InputComponent.h"
#include "GameFramework/SpringArmComponent.h"

ASpeedworldVehiclePawn::ASpeedworldVehiclePawn()
{
    PrimaryActorTick.bCanEverTick = false;

    CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
    CameraBoom->SetupAttachment(GetRootComponent());
    CameraBoom->TargetArmLength = 650.0f;
    CameraBoom->SetRelativeLocation(FVector(0.0f, 0.0f, 140.0f));
    CameraBoom->bEnableCameraLag = true;
    CameraBoom->CameraLagSpeed = 8.0f;
    CameraBoom->bUsePawnControlRotation = false;

    FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
    FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
    FollowCamera->bUsePawnControlRotation = false;

    bUseControllerRotationYaw = false;
}

void ASpeedworldVehiclePawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);

    check(PlayerInputComponent);

    PlayerInputComponent->BindAxis(TEXT("Throttle"), this, &ASpeedworldVehiclePawn::SetThrottle);
    PlayerInputComponent->BindAxis(TEXT("Steering"), this, &ASpeedworldVehiclePawn::SetSteering);
    PlayerInputComponent->BindAxis(TEXT("Brake"), this, &ASpeedworldVehiclePawn::SetBrake);
    PlayerInputComponent->BindAction(TEXT("Handbrake"), IE_Pressed, this, &ASpeedworldVehiclePawn::SetHandbrake, true);
    PlayerInputComponent->BindAction(TEXT("Handbrake"), IE_Released, this, &ASpeedworldVehiclePawn::SetHandbrake, false);
}

void ASpeedworldVehiclePawn::SetThrottle(float Value)
{
    if (UChaosWheeledVehicleMovementComponent* Movement =
        Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovementComponent()))
    {
        Movement->SetThrottleInput(FMath::Clamp(Value, -1.0f, 1.0f));
    }
}

void ASpeedworldVehiclePawn::SetSteering(float Value)
{
    if (UChaosWheeledVehicleMovementComponent* Movement =
        Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovementComponent()))
    {
        Movement->SetSteeringInput(FMath::Clamp(Value, -1.0f, 1.0f));
    }
}

void ASpeedworldVehiclePawn::SetBrake(float Value)
{
    if (UChaosWheeledVehicleMovementComponent* Movement =
        Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovementComponent()))
    {
        Movement->SetBrakeInput(FMath::Clamp(Value, 0.0f, 1.0f));
    }
}

void ASpeedworldVehiclePawn::SetHandbrake(bool bPressed)
{
    if (UChaosWheeledVehicleMovementComponent* Movement =
        Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovementComponent()))
    {
        Movement->SetHandbrakeInput(bPressed);
    }
}
