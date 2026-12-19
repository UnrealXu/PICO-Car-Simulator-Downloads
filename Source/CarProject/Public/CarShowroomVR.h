#pragma once

#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "CarShowroomVR.generated.h"

class UCameraComponent;
class UCarSpatialConfigurator;
class UMotionControllerComponent;
class UInputAction;

UCLASS()
class CARPROJECT_API ACarShowroomVRPawn : public APawn
{
    GENERATED_BODY()

public:
    ACarShowroomVRPawn();
    UCameraComponent* GetHeadCamera() const { return HeadCamera; }
    UMotionControllerComponent* GetControllerAim() const;
    bool IsTrackedHandVisible(bool bRightHand) const;
    void SetTrackedHandVisible(bool bRightHand, bool bTracked);
    void LogControllerState() const;
#if !UE_BUILD_SHIPPING
    void CheckControllerInteraction();
#if PLATFORM_ANDROID
    void CaptureControllerModels();
#endif
#endif
    void PositionView(const FVector& Position, double Yaw, bool bSetHeight);
    void MoveInView(FVector2D Direction, double Distance);
    void SnapTurn(double Degrees);

protected:
    void BeginPlay() override;
    void Tick(float DeltaSeconds) override;
    void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

private:
    void ControllerSelect();
    void ControllerRecall();
    void ControllerBack();

    UPROPERTY(VisibleAnywhere, Category = "VR")
    TObjectPtr<UCameraComponent> HeadCamera;

    UPROPERTY(VisibleAnywhere, Category = "VR")
    TObjectPtr<UMotionControllerComponent> RightAim;

    UPROPERTY(VisibleAnywhere, Category = "VR")
    TObjectPtr<UMotionControllerComponent> RightGrip;

    UPROPERTY(VisibleAnywhere, Category = "VR")
    TObjectPtr<UMotionControllerComponent> LeftGrip;

    UPROPERTY(Transient)
    TObjectPtr<USceneComponent> RightGripVisual;

    UPROPERTY(Transient)
    TObjectPtr<USceneComponent> LeftGripVisual;

    UPROPERTY(Transient)
    TObjectPtr<USceneComponent> LeftHandVisual;

    UPROPERTY(Transient)
    TObjectPtr<USceneComponent> RightHandVisual;

    UPROPERTY(VisibleAnywhere, Category = "VR")
    TObjectPtr<UCarSpatialConfigurator> SpatialConfigurator;

    UPROPERTY(Transient)
    TObjectPtr<const UInputAction> MoveRightAction;

    UPROPERTY(Transient)
    TObjectPtr<const UInputAction> MoveForwardAction;

    UPROPERTY(Transient)
    TObjectPtr<const UInputAction> TurnAction;

    UPROPERTY(Transient)
    TObjectPtr<const UInputAction> TriggerAction;

    double LastSelectTime = 0.0;
#if PLATFORM_ANDROID
    double NextControllerModelAttempt = 0.0;
#endif
    bool bTriggerHeld = false;
    bool bTurning = false;
    bool bMoving = false;
    bool bAimTracked = false;
};

UCLASS()
class CARPROJECT_API ACarShowroomVRGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    ACarShowroomVRGameMode();
};
