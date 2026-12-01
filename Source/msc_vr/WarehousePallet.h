#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WarehousePallet.generated.h"

class AWarehouseCargo;
class UPhysicsConstraintComponent;
class USplineMeshComponent;
class UMaterialInterface;
class AWarehouseInboundZone;

UENUM(BlueprintType)
enum class EWarehouseReceiptState : uint8 { Pending, Confirmed, WrapTorn };

// Business acceptance is separate from the film's physical condition.
UENUM(BlueprintType)
enum class EWarehouseReceivingState : uint8 { Awaiting, Queued, Inspecting, Quarantined, Accepted };

/** Existing Fab wooden pallet, fitted to 110 x 110 x 15 cm. */
UCLASS()
class MSC_VR_API AWarehousePallet : public AActor
{
 GENERATED_BODY()
public:
 AWarehousePallet();
 virtual void BeginPlay() override;
 virtual void Tick(float DeltaSeconds) override;
 virtual void EndPlay(const EEndPlayReason::Type Reason) override;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Transient,Category="Inbound") EWarehouseReceiptState ReceiptState=EWarehouseReceiptState::Pending;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Transient,Category="Inbound|Inspection") EWarehouseReceivingState ReceivingState=EWarehouseReceivingState::Awaiting;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Transient,Category="Inbound|Inspection") FString ReceivingStatus;
 // Zero/empty means unspecified, not an empty delivery. Counts refer to cartons, not product units inside them.
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Inbound|Inspection",meta=(ClampMin="0")) int32 ExpectedCartonCount=0;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Inbound|Inspection") TMap<FString,int32> ExpectedCargoByKind;
 // Training assumptions for one carton-to-pallet film connection, not certified film data.
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Inbound|Wrap",meta=(ClampMin="1")) float WrapBreakForceN=1500;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Inbound|Wrap",meta=(ClampMin="1")) float WrapBreakTorqueNm=250;
 UPROPERTY(EditAnywhere,Category="Inbound|Wrap") TSoftObjectPtr<UMaterialInterface> WrapMaterial;
 UPROPERTY(EditAnywhere,Category="Inbound|Wrap") TSoftObjectPtr<UMaterialInterface> WrappingHighlightMaterial;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Transient,Category="Inbound|Wrap") bool bWrapping=false;
 UFUNCTION(BlueprintPure,Category="Inbound|Wrap") float GetWrappingRemainingSeconds() const;
 bool BeginInboundWrapping(const TArray<AActor*>& Loads,AWarehouseInboundZone* Zone);
 UFUNCTION(BlueprintCallable,Category="Inbound|Wrap") void CancelInboundWrapping();
 UFUNCTION(BlueprintPure,Category="Inbound") FText GetReceiptDescription() const;
 UFUNCTION(BlueprintPure,Category="Inbound") TArray<AWarehouseCargo*> GetWrappedCargo() const;
 bool ConfirmInbound(const TArray<AActor*>& Loads,bool Refresh=true);
 // Initial rack stock only; invoked once after all actors have begun play.
 static void InitializeRackWrapping(UWorld* World);
 // External removal/damage opens the whole unit. NPC scans never silently reseal torn film.
 UFUNCTION(BlueprintCallable,Category="Inbound") void TearWrap();
 UFUNCTION(BlueprintCallable,Category="Inbound") bool RemoveTornWrap();
 static AWarehousePallet* FindTornWrap(AActor* Target);
 class UStaticMeshComponent* GetPalletBody() const { return Body; }
 UFUNCTION(BlueprintCallable, Category="Editor") static void TransformCollision(class UStaticMesh* Mesh, FTransform Transform);
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Load", meta=(ClampMin="0")) float PayloadMassKg = 0;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Load", meta=(ClampMin="1")) float PalletMassKg = 25;
 UFUNCTION(BlueprintCallable, Category="Training")
 bool CanEngage(const FTransform& ForkFrame) const;
 UFUNCTION(BlueprintPure, Category="Training") float GetSupportLiftOffset(const FTransform& ForkFrame) const;
 UFUNCTION(BlueprintCallable, Category="Training")
 static void FitCollisionBounds(class UStaticMesh* Mesh);
private:
 friend struct FWarehouseSessionState;
 bool ApplyWrap(const TArray<AWarehouseCargo*>& Cargo);
 UPROPERTY(VisibleAnywhere) TObjectPtr<class UStaticMeshComponent> Body;
 UPROPERTY(Transient) TArray<TObjectPtr<AWarehouseCargo>> WrappedCargo;
 UPROPERTY(Transient) TArray<TObjectPtr<UPhysicsConstraintComponent>> WrapJoints;
 UPROPERTY(Transient) TArray<TObjectPtr<USplineMeshComponent>> WrapFilm;
 UPROPERTY(Transient) TArray<TObjectPtr<AWarehouseCargo>> WrappingCargo;
 UPROPERTY(Transient) TArray<TObjectPtr<class UStaticMeshComponent>> WrappingParts;
 UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInterface>> WrappingPreviousOverlays;
 TArray<bool> WrappingPreviousForceDisableNanite;
 TArray<FTransform> WrappingPoses;
 TWeakObjectPtr<AWarehouseInboundZone> WrappingZone;
 double WrappingStartedSeconds=-1;
 bool GetWrappableCargo(const TArray<AActor*>& Loads,TArray<AWarehouseCargo*>& Cargo,bool Refresh=true);
 bool bWrapBreakPending=false;
 UFUNCTION() void OnWrapJointBroken(int32 ConstraintIndex);
 void BuildWrapFilm();
 void ClearWrapFilm();
};
