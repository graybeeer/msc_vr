#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WarehouseShippingSystem.generated.h"

class AWarehousePallet;
class AWarehouseForklift;
class AWarehouseLogisticsTruck;

UENUM(BlueprintType)
enum class EWarehouseShipmentDirection : uint8 { Outbound, Inbound };
UENUM(BlueprintType)
enum class EWarehouseShipmentState : uint8 { Preparing, WaitingTruck, Transferring, ReadyToDepart, Departing, Completed, Cancelled };

USTRUCT(BlueprintType)
struct FWarehouseShippingZone
{
 GENERATED_BODY()
 UPROPERTY(EditAnywhere,BlueprintReadWrite) FString ZoneId;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) bool bInbound=false;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TObjectPtr<AActor> Anchor;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) FVector HalfSize=FVector(350,310,80);
 // Pallet base poses relative to the movable zone anchor, never fixed world coordinates.
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TArray<FTransform> Slots;
};

USTRUCT(BlueprintType)
struct FWarehouseShipmentLine
{
 GENERATED_BODY()
 UPROPERTY(BlueprintReadOnly) TObjectPtr<AWarehousePallet> Pallet;
 UPROPERTY(BlueprintReadOnly) FString PalletLabel;
 UPROPERTY(BlueprintReadOnly) TArray<TObjectPtr<AActor>> Cargo;
 UPROPERTY(BlueprintReadOnly) FString JobId;
 UPROPERTY(BlueprintReadOnly) TObjectPtr<AWarehouseForklift> Vehicle;
 UPROPERTY(BlueprintReadOnly) int32 StagingSlot=INDEX_NONE;
 UPROPERTY(BlueprintReadOnly) int32 TruckSlot=INDEX_NONE;
 UPROPERTY(BlueprintReadOnly) bool bArrived=false;
 UPROPERTY(BlueprintReadOnly) bool bLoaded=false;
 UPROPERTY(BlueprintReadOnly) bool bPrepared=false;
 UPROPERTY(BlueprintReadOnly) bool bOperatorStopped=false;
 UPROPERTY(SaveGame) double RetryDispatchAt=0;
 UPROPERTY(SaveGame) double PreparationStartedAt=-1;
 UPROPERTY(SaveGame) bool bDeliveryReported=false;
 UPROPERTY(BlueprintReadOnly) FString Status;
 UPROPERTY(SaveGame) double StableSince=-1;
};

USTRUCT(BlueprintType)
struct FWarehouseShipment
{
 GENERATED_BODY()
 UPROPERTY(BlueprintReadOnly) FString ShipmentId;
 UPROPERTY(BlueprintReadOnly) FString Name;
 UPROPERTY(BlueprintReadOnly) FString ZoneId;
 UPROPERTY(BlueprintReadOnly) EWarehouseShipmentDirection Direction=EWarehouseShipmentDirection::Outbound;
 UPROPERTY(BlueprintReadOnly) EWarehouseShipmentState State=EWarehouseShipmentState::Preparing;
 UPROPERTY(BlueprintReadOnly) TObjectPtr<AWarehouseLogisticsTruck> Truck;
 UPROPERTY(BlueprintReadOnly) FString TruckVisitId;
 UPROPERTY(BlueprintReadOnly) TArray<FWarehouseShipmentLine> Lines;
 UPROPERTY(BlueprintReadOnly) bool bCargoReady=false;
 UPROPERTY(BlueprintReadOnly) bool bTruckReady=false;
 UPROPERTY(BlueprintReadOnly) FString Status;
 UPROPERTY(BlueprintReadOnly) FString WaitReason;
 UPROPERTY(BlueprintReadOnly) double StartedAt=0;
 UPROPERTY(BlueprintReadOnly) double FinishedAt=-1;
 UPROPERTY(BlueprintReadOnly) double ElapsedSeconds=0;
 UPROPERTY(SaveGame) double NextTransferAt=0;
 UPROPERTY(SaveGame) double NextDispatchAt=0;
 UPROPERTY(SaveGame) double InboundDepartureAt=-1;
 UPROPERTY(SaveGame) bool bRecoveredInboundHandover=false;
};

USTRUCT(BlueprintType)
struct FWarehouseShippingPlan
{
 GENERATED_BODY()
 UPROPERTY(BlueprintReadOnly) int32 Id=0;
 UPROPERTY(BlueprintReadOnly) double PlannedAt=0;
 UPROPERTY(BlueprintReadOnly) FString Name;
 UPROPERTY(BlueprintReadOnly) FString ZoneId;
 UPROPERTY(BlueprintReadOnly) TObjectPtr<AWarehouseLogisticsTruck> Truck;
 UPROPERTY(BlueprintReadOnly) TArray<TObjectPtr<AWarehousePallet>> Pallets;
 UPROPERTY(BlueprintReadOnly) FString Products;
 UPROPERTY(BlueprintReadOnly) FString Status;
 UPROPERTY(BlueprintReadOnly) FString ShipmentId;
 UPROPERTY(BlueprintReadOnly) int32 InboundUnits=0;
 UPROPERTY(SaveGame) int32 ProductIndex=INDEX_NONE;
 UPROPERTY(SaveGame) bool bManifestQueued=false;
 UPROPERTY(SaveGame) TMap<FString,int32> OutboundQuantities;
};

/** Manifest and handover control. Only truck handling is a cinematic shortcut. */
UCLASS()
class MSC_VR_API AWarehouseShippingSystem : public AActor
{
 GENERATED_BODY()
public:
 AWarehouseShippingSystem();
 virtual void Tick(float Dt) override;
 static AWarehouseShippingSystem* Find(const AActor* Context);
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Shipping") TArray<FWarehouseShippingZone> Zones;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Shipping") TArray<TObjectPtr<AWarehouseLogisticsTruck>> Trucks;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Shipping") TArray<FWarehouseShipment> Shipments;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Transient,Category="Shipping") TArray<FWarehouseShippingPlan> ShippingPlans;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Shipping") FString LastMessage;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Operations",meta=(ClampMin="0.1")) float OutboundPreparationSeconds=4;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Operations",meta=(ClampMin="1")) int32 OutboundPreparationStations=1;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Operations",meta=(ClampMin="5")) float VisitIntervalSeconds=45;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Operations",meta=(ClampMin="1",ClampMax="1000")) int32 MaxGeneratedUnits=24;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Operations") int32 ScenarioSeed=20261029;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Operations") TObjectPtr<AWarehouseLogisticsTruck> RepeatingInboundTruck;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Transient,Category="Operations") bool bContinuousOperations=false;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Transient,Category="Operations") int32 GeneratedUnits=0;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Transient,Category="Operations") FString OperationsStatus;
 UFUNCTION(BlueprintCallable,Category="Operations") bool SetContinuousOperations(bool Enabled);
 UFUNCTION(BlueprintPure,Category="Operations") float GetTruckVisitInterval(bool bInbound) const;
 UFUNCTION(BlueprintPure,Category="Operations") FString GetOperationsSummary() const;
 UFUNCTION(BlueprintCallable,Category="Shipping") bool CreateOutbound(const FString& Name,const TArray<AWarehousePallet*>& Pallets,const FString& ZoneId,AWarehouseLogisticsTruck* Truck);
 UFUNCTION(BlueprintCallable,Category="Shipping") bool StartInbound(AWarehouseLogisticsTruck* Truck,const FString& ZoneId);
 UFUNCTION(BlueprintPure,Category="Shipping") bool CanPlanShipping() const;
 UFUNCTION(BlueprintCallable,Category="Shipping") bool ScheduleShipping(const FString& Name,const FString& ZoneId,AWarehouseLogisticsTruck* Truck,
  int32 DelaySeconds,const TArray<AWarehousePallet*>& Pallets,int32 InboundUnits,int32 ProductIndex,const FString& ProductName);
 UFUNCTION(BlueprintCallable,Category="Shipping") bool CancelShippingPlan(int32 Id);
 UFUNCTION(BlueprintCallable,Category="Shipping") bool CancelShipment(const FString& ShipmentId);
 UFUNCTION(BlueprintPure,Category="Shipping") FString GetPalletShipment(AWarehousePallet* Pallet) const;
 UFUNCTION(BlueprintPure,Category="Shipping") FString LocatePallet(AWarehousePallet* Pallet) const;
 UFUNCTION(BlueprintCallable,Category="Shipping") void RefreshShipping();
 // Call only after a committed edit, never while Advance holds a reference to Zones.
 UFUNCTION(BlueprintCallable,Category="Shipping") void RefreshLayoutCatalog();
private:
 UPROPERTY(SaveGame) int32 NextShipment=1;
 UPROPERTY(SaveGame) int32 NextShippingPlan=1;
 UPROPERTY(SaveGame) double NextShippingPlanCheck=0;
 UPROPERTY(SaveGame) double NextOperationsAt=0;
 UPROPERTY(SaveGame) double InboundVisitWaitStartedAt=-1;
 UPROPERTY(SaveGame) int32 WaitingInboundVisit=0;
 UPROPERTY(SaveGame) TWeakObjectPtr<AWarehouseLogisticsTruck> ActiveInboundTruck;
 void AdvanceOperations();
 void AdvanceShippingPlans();
 bool GenerateArrival(AWarehouseLogisticsTruck* Truck,int32 Units=1,int32 ProductIndex=INDEX_NONE,int32 PlanId=0,const FString& ProductName=FString());
 bool Create(const FString& Name,const TArray<AWarehousePallet*>& Pallets,const FString& ZoneId,AWarehouseLogisticsTruck* Truck,EWarehouseShipmentDirection Direction,int32 ShippingPlanId=0);
 bool HasHandover(const FWarehouseShipmentLine& Line,const FWarehouseShippingZone& Zone,FString& Reason) const;
 bool ZonePlacementClear(const FWarehouseShippingZone& Zone,int32 Slot,AWarehousePallet* Pallet,FString& Reason) const;
 void Advance(FWarehouseShipment& Shipment,const FWarehouseShippingZone& Zone);
};
