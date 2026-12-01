#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WarehouseFocusDirector.generated.h"

class AWarehousePallet;
class AWarehouseShippingSystem;
class AWarehouseLogisticsTruck;
class AWarehouseDamageSystem;
class AWarehouseForklift;

USTRUCT()
struct FWarehouseFocusOrder
{
 GENERATED_BODY()
 UPROPERTY() TWeakObjectPtr<AWarehousePallet> Pallet;
 UPROPERTY() bool bUserRequested=false;
};

/** Background office/NPC coordination. The existing forklift and shipping systems execute the work. */
UCLASS()
class MSC_VR_API AWarehouseFocusDirector : public AActor
{
 GENERATED_BODY()
public:
 AWarehouseFocusDirector();
 virtual void BeginPlay() override;
 virtual void Tick(float DeltaSeconds) override;
 static AWarehouseFocusDirector* Find(const UObject* Context);
 static bool IsActive(const UObject* Context);

 UFUNCTION(BlueprintCallable,Category="Operations") void SetManualOperations(bool bManual,bool bPersist=true);
 UFUNCTION(BlueprintPure,Category="Operations") bool IsManualOperations() const { return bManualOperations; }
 UFUNCTION(BlueprintCallable,Category="Operations") bool SetFleetRunning(bool bRunning);
 UFUNCTION(BlueprintCallable,Category="Operations") bool StopVehicle(AWarehouseForklift* Vehicle);
 UFUNCTION(BlueprintCallable,Category="Operations") bool StopFleet();
 UFUNCTION(BlueprintCallable,Category="Operations") bool RequestInbound(AWarehousePallet* Pallet);
 UFUNCTION(BlueprintPure,Category="Operations") bool IsInboundPending(AWarehousePallet* Pallet) const;
 UFUNCTION(BlueprintPure,Category="Operations") bool IsInboundCandidate(AWarehousePallet* Pallet) const;
 UFUNCTION(BlueprintCallable,Category="Operations") bool RequestOutbound(AWarehousePallet* Pallet);
 UFUNCTION(BlueprintPure,Category="Operations") bool IsOutboundPending(AWarehousePallet* Pallet) const;
 UFUNCTION(BlueprintPure,Category="Operations") FString GetSummary() const;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Operations") FString LastMessage;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Operations") int32 PendingOutboundCount=0;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Operations") int32 AutomaticOrderCount=0;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Operations") int32 QuarantinedCount=0;
 UPROPERTY(SaveGame, VisibleAnywhere,BlueprintReadOnly,Category="Operations") bool bWorkflowStarted=false;

private:
 friend struct FWarehouseSessionState;
 UPROPERTY(SaveGame) bool bManualOperations=false;
 FString OperationsStatus;
 FString SupplyStatus;
 FString DispatchStatus;
 using FPendingOrder=FWarehouseFocusOrder;
 UPROPERTY(SaveGame) TArray<FWarehouseFocusOrder> PendingOrders;
 UPROPERTY(SaveGame) TSet<TWeakObjectPtr<AWarehousePallet>> StoppedOutboundPallets;
 UPROPERTY(SaveGame) TMap<TWeakObjectPtr<AWarehousePallet>,double> StoredSince;
 UPROPERTY(SaveGame) TMap<TWeakObjectPtr<AWarehouseLogisticsTruck>,double> OutboundVisitWaitStartedAt;
 UPROPERTY(SaveGame) TWeakObjectPtr<AWarehouseLogisticsTruck> InboundTruck;
 UPROPERTY(SaveGame) double NextAutomaticOrderAt=0;

 bool Paused(FString& Reason) const;
 bool FleetRunning() const;
 bool Eligible(AWarehousePallet* Pallet,AWarehouseShippingSystem* Shipping,AWarehouseDamageSystem* Strength,FString& Reason) const;
 void UpdateSupply(AWarehouseShippingSystem* Shipping);
 void UpdateOutbound(AWarehouseShippingSystem* Shipping,AWarehouseDamageSystem* Strength);
 void UpdateInspection(AWarehouseDamageSystem* Strength);
 bool DispatchPending(AWarehouseShippingSystem* Shipping,AWarehouseDamageSystem* Strength);
 bool IsInboundTruck(AWarehouseLogisticsTruck* Truck,const AWarehouseShippingSystem* Shipping) const;
};
