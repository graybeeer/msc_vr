#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WarehousePalletLift.generated.h"

class AWarehousePallet;
class UPhysicsConstraintComponent;
class UStaticMeshComponent;
class UTextRenderComponent;

UENUM(BlueprintType)
enum class EWarehousePalletLiftState : uint8
{
 Idle, ClosingDoors, Moving, OpeningDoors, AwaitUnload, Fault
};

/** One-pallet freight lift. Separate from the forklift/FMS passenger elevator. */
UCLASS(BlueprintType)
class MSC_VR_API AWarehousePalletLift : public AActor
{
 GENERATED_BODY()
public:
 AWarehousePalletLift();
 virtual void OnConstruction(const FTransform& Transform) override;
 virtual void BeginPlay() override;
 virtual void Tick(float DeltaSeconds) override;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Pallet Lift") bool bPowerAvailable=true;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Pallet Lift") bool bEStopReleased=true;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Pallet Lift") bool bDoorSensorsHealthy=true;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Pallet Lift") bool bLevelSensorHealthy=true;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Pallet Lift",meta=(ClampMin="1",ClampMax="4")) int32 FloorCount=3;
 UFUNCTION(BlueprintCallable,Category="Pallet Lift") bool SetFloorCount(int32 Count);
 // Opt-in powered roller carrier; legacy manually loaded lifts keep their original mesh/physics.
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Pallet Lift|Conveyor") bool bPoweredConveyor=false;
 UFUNCTION(BlueprintCallable,Category="Pallet Lift|Conveyor") bool SetPoweredConveyor(bool Enabled);
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift|Conveyor") TObjectPtr<AActor> ReservedConveyor;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Pallet Lift",meta=(ClampMin="1",ClampMax="2000")) float RatedMassKg=2000.f;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Pallet Lift",meta=(ClampMin="1",ClampMax="50")) float TravelSpeedCm=35.f;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") float ConveyorHeightCm=40.f;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") EWarehousePalletLiftState State=EWarehousePalletLiftState::Idle;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") FString Status=TEXT("READY / ONE PALLET / 2000 KG");
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") int32 CurrentFloor=0;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") int32 DestinationFloor=0;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") int32 CompletedTransfers=0;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") TObjectPtr<AWarehousePallet> AcceptedPallet;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") float PayloadMassKg=0.f;
 // Authoring cutout origin; runtime BeginPlay captures the installed transform.
 UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Layout") FVector InitialShaftPosition;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Layout") FVector2D OpeningSizeCm=FVector2D(180,180);
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Layout") FVector2D LandingLocalMin=FVector2D(-250,-90);
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Layout") FVector2D LandingLocalMax=FVector2D(-90,90);
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Layout") FVector ShaftClearanceHalf=FVector(80,80,560);
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Layout") FVector ShaftClearanceCenter=FVector(0,0,560);
 UFUNCTION(BlueprintPure,Category="Pallet Lift") float FloorHeight(int32 Floor) const;
 UFUNCTION(BlueprintPure,Category="Pallet Lift") bool IsIdleForLayout() const;
 UFUNCTION(BlueprintPure,Category="Pallet Lift") bool IsHandlingCargo(AActor* Cargo) const;
 UFUNCTION(BlueprintPure,Category="Pallet Lift") FText GetTypeLabel() const;
 UFUNCTION(BlueprintPure,Category="Pallet Lift") FText GetInteractionText(int32 PlayerFloor) const;
 UFUNCTION(BlueprintCallable,Category="Pallet Lift") bool RequestTransfer(AWarehousePallet* Pallet,int32 FromFloor,int32 ToFloor);
 UFUNCTION(BlueprintCallable,Category="Pallet Lift") bool CallToFloor(int32 Floor);
 UFUNCTION(BlueprintCallable,Category="Pallet Lift") bool TryInteract(int32 PlayerFloor);
 UFUNCTION(BlueprintPure,Category="Pallet Lift|Conveyor") bool IsLandingOpen(int32 Floor) const;
 // Actual deck/roller bearing, shared with the independent infeed controller.
 bool HasPlatformSupport(AWarehousePallet* Pallet) const;
 UFUNCTION(BlueprintCallable,Category="Pallet Lift|Conveyor") bool ReserveConveyor(AActor* Requester);
 UFUNCTION(BlueprintCallable,Category="Pallet Lift|Conveyor") void ReleaseConveyor(AActor* Requester);
 UFUNCTION(BlueprintCallable,Category="Pallet Lift|Conveyor") bool CallForConveyor(AActor* Requester,int32 Floor);
 UFUNCTION(BlueprintCallable,Category="Pallet Lift|Conveyor") bool RequestConveyorTransfer(AActor* Requester,AWarehousePallet* Pallet,int32 FromFloor,int32 ToFloor);
 UFUNCTION(BlueprintCallable,Category="Pallet Lift|Conveyor") bool CommandCarrierConveyor(AActor* Requester,float SpeedCm);
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") TObjectPtr<UStaticMeshComponent> Frame;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") TObjectPtr<UStaticMeshComponent> Platform;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Pallet Lift") TArray<TObjectPtr<UStaticMeshComponent>> Gates;
private:
 friend struct FWarehouseSessionState;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> Display;
 UPROPERTY(Transient) TObjectPtr<UPhysicsConstraintComponent> PlatformJoint;
 UPROPERTY(Transient) TArray<TObjectPtr<UPhysicsConstraintComponent>> GateJoints;
 UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> GuideAnchor;
 UPROPERTY(SaveGame, Transient) TArray<TObjectPtr<AActor>> Payload;
 UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> CarrierRollers;
 UPROPERTY(Transient) TArray<TObjectPtr<UPhysicsConstraintComponent>> CarrierRollerJoints;
 float CarrierCommandCm=0.f;
 float CarrierRampedCm=0.f;
 float CarrierCommandAge=1.f;
 float PlatformTopOffsetCm=5.f;
 UPROPERTY(SaveGame) float PlatformHeightCm=40.f;
 UPROPERTY(SaveGame) float PlatformTargetCm=40.f;
 UPROPERTY(SaveGame) float DoorOpeningCm=0.f;
 float SincePayloadCheck=0.f;
 float StationarySeconds=0.f;
 UPROPERTY(SaveGame) bool bLoadedTransfer=false;
 UPROPERTY(SaveGame) FString LoadInterlock;
 FString ValidateLoad(AWarehousePallet* Pallet,TArray<AActor*>& Loads,float& MassKg) const;
 bool PortalClear() const;
 bool CabinFreeOfPeopleAndVehicles() const;
 bool AllDoorsClosed() const;
 bool SetDoors(bool Open,float Dt);
 bool MovePlatform(float Dt);
 void HoldPlatform();
 void SetDeckLock(bool Locked);
 void SetState(EWarehousePalletLiftState Next,const FString& Message);
 void ShowStatus(const FString& Message);
 FString CheckInterlocks() const;
 bool AcceptTransfer(AWarehousePallet* Pallet,int32 FromFloor,int32 ToFloor);
 bool CallEmpty(int32 Floor);
 void ConfigureTower();
 void ConfigureCarrierRollers();
 void ConfigureGateGuides();
 void DriveCarrierRollers(float Dt);
 int32 ActiveGateCount() const { return FMath::Min(Gates.Num(),FloorCount*2); }
 float StrokeHalfHeight() const { return (FloorCount-1)*200.f; }
};
