#pragma once

#include "CoreMinimal.h"
#include "WheeledVehiclePawn.h"
#include "SpeedworldVehiclePawn.generated.h"

class UCameraComponent;
class USpringArmComponent;

UCLASS()
class SPEEDWORLD_API ASpeedworldVehiclePawn : public AWheeledVehiclePawn
{
    GENERATED_BODY()

public:
    ASpeedworldVehiclePawn();

    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

    UFUNCTION(BlueprintCallable, Category = "Speedworld|Vehicle")
    void SetThrottle(float Value);

    UFUNCTION(BlueprintCallable, Category = "Speedworld|Vehicle")
    void SetSteering(float Value);

    UFUNCTION(BlueprintCallable, Category = "Speedworld|Vehicle")
    void SetBrake(float Value);

    UFUNCTION(BlueprintCallable, Category = "Speedworld|Vehicle")
    void SetHandbrake(bool bPressed);

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Speedworld|Camera")
    TObjectPtr<USpringArmComponent> CameraBoom;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Speedworld|Camera")
    TObjectPtr<UCameraComponent> FollowCamera;
};
