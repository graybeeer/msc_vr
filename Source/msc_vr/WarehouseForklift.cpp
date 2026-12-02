#include "WarehouseForklift.h"
#include "HAL/IConsoleManager.h"
#include "WarehousePhysics.h"
#include "WarehousePerformance.h"
#include "WarehouseExperimentMetrics.h"
#include "WarehouseFleetCoordinator.h"
#include "WarehousePallet.h"
#include "WarehouseDamageSystem.h"
#include "WarehouseChargingStation.h"
#include "WarehouseElevator.h"
#include "WarehouseWaitingBay.h"
#include "Agv/AgvShadowSensors.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "CollisionQueryParams.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/ConstructorHelpers.h"

// Ported from the navigation branch (1 = on); switchable to bisect a regression without a rebuild.
static TAutoConsoleVariable<int32> CVarOptWheelNormal(TEXT("Warehouse.Opt.WheelNormal"),1,TEXT("1: a rolling tyre contact up to ~25 degrees off the floor normal still counts as rolling; 0: the old 11.5 degrees."));

void AWarehouseForklift::RebuildEditedMesh(UStaticMesh* Mesh)
{
#if WITH_EDITOR
 if (Mesh) { Mesh->CommitMeshDescription(0); Mesh->PostEditChange(); Mesh->MarkPackageDirty(); }
#endif
}
void AWarehouseForklift::ConfigureForkCollision(UStaticMesh* Mesh)
{
#if WITH_EDITOR
 if (!Mesh || !Mesh->GetBodySetup()) return;
 auto* Setup=Mesh->GetBodySetup();
 Setup->AggGeom.EmptyElements();
 const FBox Bounds=Mesh->GetBoundingBox();
 FKBoxElem Blade; Blade.Center=FVector(57.5,Bounds.GetCenter().Y,6.5); Blade.X=115; Blade.Y=18; Blade.Z=6;
 Setup->AggGeom.BoxElems.Add(Blade);
 FKBoxElem Heel; Heel.Center=FVector(Bounds.Min.X*.5,Bounds.GetCenter().Y,(3.5+Bounds.Max.Z)*.5);
 Heel.X=-Bounds.Min.X; Heel.Y=18; Heel.Z=Bounds.Max.Z-3.5;
 Setup->AggGeom.BoxElems.Add(Heel);
 Setup->CollisionTraceFlag=CTF_UseSimpleAndComplex;
 Setup->InvalidatePhysicsData(); Setup->CreatePhysicsMeshes(); Mesh->MarkPackageDirty();
#endif
}
AWarehouseForklift::AWarehouseForklift()
{
 PrimaryActorTick.bCanEverTick = true;
 PrimaryActorTick.TickGroup=TG_PrePhysics;
 Tags.Add(TEXT("WarehousePhysicalVehicle"));
 RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
 Carriage = CreateDefaultSubobject<USceneComponent>(TEXT("CarriagePivot"));
 Carriage->SetupAttachment(RootComponent);
 // Refined FBX geometry is baked at real size; no nonuniform chassis scaling.
 auto Part = [&](const TCHAR* Name, USceneComponent* Parent, FVector Pivot=FVector::ZeroVector)
 {
  auto* Mesh=CreateDefaultSubobject<UStaticMeshComponent>(Name);
  Mesh->SetupAttachment(Parent);
  const FString Path=FString::Printf(TEXT("/Game/Warehouse/AGV/Meshes/SM_Refined_AGV_%s"),Name);
  ConstructorHelpers::FObjectFinder<UStaticMesh> Asset(*Path);
  Mesh->SetStaticMesh(Asset.Object);
  Mesh->SetRelativeLocation(Pivot);
  Mesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
  return Mesh;
 };
 constexpr double Scale=215./282.55;
 Part(TEXT("Body"),RootComponent);
 Part(TEXT("DriveSteer"),RootComponent);
 // Seat the carrier behind the fork heels so it cannot enter the pallet's rear board.
 Part(TEXT("Carriage"),Carriage,FVector(-10,0,0));
 Part(TEXT("ForkL"),Carriage);
 Part(TEXT("ForkR"),Carriage);
 LiftStage=Part(TEXT("LiftStage"),RootComponent);
 Part(TEXT("LiftRam"),LiftStage);
 Part(TEXT("LiftPulley"),LiftStage);
 LiftChains=Part(TEXT("LiftChains"),RootComponent,FVector(0,0,3.5+15.1*Scale));
 LiftChains->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 Wheels.Add(Part(TEXT("DriveWheel"),RootComponent,FVector(-74*Scale,0,20.5*Scale)));
 // Keep the refined FBX's axle centres inside the original chassis mounts.
 Wheels.Add(Part(TEXT("LoadWheelL"),RootComponent,FVector(-7*Scale,45*Scale,10.5*Scale)));
 Wheels.Add(Part(TEXT("LoadWheelR"),RootComponent,FVector(-7*Scale,-45*Scale,10.5*Scale)));
 Beacon = CreateDefaultSubobject<UPointLightComponent>(TEXT("Beacon"));
 Beacon->SetupAttachment(RootComponent);
 Beacon->SetRelativeLocation(FVector(-25,0,213));
 Beacon->SetLightColor(FLinearColor(.03f,.35f,1.f));
 Beacon->SetIntensity(0);
 Beacon->SetAttenuationRadius(250);
 Display = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Status"));
 Display->SetupAttachment(RootComponent);
 Display->SetRelativeLocation(FVector(-86*Scale,0,158.5*Scale));
 Display->SetRelativeRotation(FRotator(0,180,0));
 Display->SetHorizontalAlignment(EHTA_Center);
 Display->SetWorldSize(.8f);
 Display->SetText(FText::FromString(Status));
}

void AWarehouseForklift::SetStatus(const FString& Message)
{
 Status = Message;
 RefreshDisplay();
 Beacon->SetIntensity(bPowered ? 1800 : 0);
}
void AWarehouseForklift::StopFor(const FString& Reason)
{
 if (IsRemoteControlled())
 {
  RemoteForward=RemoteSteering=RemoteLift=0; BrakeDrive();
  SetStatus(TEXT("REMOTE STOP: ")+Reason); return;
 }
 if (bTrafficYielding)
 {
  // The central ticket owns this temporary movement and its timeout. Keep
  // the work state intact instead of reporting WaitingObstacle every tick.
  BrakeDrive();SetStatus(TEXT("관제 양보 이동: ")+Reason);return;
 }
 if (bAutonomousMode)
 {
  if (IsRecovering() && (Reason.Contains(TEXT("OBSTACLE")) || Reason.Contains(TEXT("PERSON"))))
  { BrakeDrive(); SetStatus(TEXT("RECOVERY BLOCKED: ")+Reason); return; }
  if (Reason.Contains(TEXT("OBSTACLE")) || Reason.Contains(TEXT("PERSON")))
  {
   WaitResumeAI=AIState;
   WaitObstacleReason=Reason;
   TransitionAI(EWarehouseAIState::WaitingObstacle,Reason);
  }
  else if (Reason==TEXT("ROUTE MISALIGNED")) BeginRecovery(AIState,Reason);
  else FaultAI(Reason);
  return;
 }
 bPowered=false;
 BrakeDrive();
 if (IsValid(ChargingStation)) ChargingStation->ShowCharge(BatteryPercent,false);
 SetStatus(Reason + TEXT("\nE : RETRY / RESUME"));
}
void AWarehouseForklift::SetMechanicalFailure()
{
 bMechanicalFailure=true;
 bChargePending=false;
 if (IsValid(ChargingStation)) ChargingStation->Release(this);
 if (IsValid(WaitingBay)) WaitingBay->Release(this);
 StopFor(TEXT("MECHANICAL FAILURE - REPAIR REQUIRED"));
 SetStatus(TEXT("상태:고장, E:수리 후 재배치"));
 Beacon->SetLightColor(FLinearColor::Red);
 Beacon->SetIntensity(1800);
}
void AWarehouseForklift::TogglePower()
{
 if (IsRemoteControlled()) return;
 if (bReplanAfterRemote)
 {
  if (bClearingForksForWork || ((bSupportingPallet || HasRetainedForkContact()) &&
      (ActiveJob.JobId.IsEmpty() || TargetPallet!=ActiveJob.Pallet)))
  {
   if (!ActiveJob.JobId.IsEmpty()) PendingJobs.Insert(ActiveJob,0);
   ActiveJob=FWarehouseWorkOrder();bClearingForksForWork=false;bWorkStopNeedsRecovery=true;
   NextForkClearanceCheck=-1;ResumeAI=EWarehouseAIState::Ready;
  }
  else if (!ActiveJob.JobId.IsEmpty())
  {
   TargetPallet=ActiveJob.Pallet;
   ResumeAI=bSupportingPallet ? EWarehouseAIState::PlanDelivery : EWarehouseAIState::PlanPickup;
   PlannedRoute.Reset(); bRouteStarted=false; bPalletReleased=false;
  }
  else ResumeAI=EWarehouseAIState::Ready;
  AIState=EWarehouseAIState::Paused; bReplanAfterRemote=false;
 }
 if (bAutonomousMode) { ToggleAutonomy(); return; }
 if (bMechanicalFailure) { SetMechanicalFailure(); return; }
 if (bPowered) { StopFor(TEXT("PAUSED")); return; }
 if (BatteryPercent<=0 && !(State==EWarehouseCycle::Charging && IsValid(ChargingStation) && ChargingStation->IsDocked(this))) { StopFor(TEXT("BATTERY EMPTY - RECOVERY REQUIRED")); return; }
 if ((State==EWarehouseCycle::Idle || State==EWarehouseCycle::Complete) && (BatteryPercent<=FMath::Clamp(ChargeBelowPercent,0.f,70.f) || bChargePending)) { BeginChargeTrip(); return; }
 if (!IsValid(TargetPallet) && State<=EWarehouseCycle::Complete) { StopFor(TEXT("NO TARGET PALLET")); return; }
 if (State==EWarehouseCycle::Complete) { SetStatus(TEXT("JOB COMPLETE - ASSIGN NEXT PALLET")); return; }
 if (State == EWarehouseCycle::Idle) { StartLocation=GetActorLocation(); State=EWarehouseCycle::Approach; }
 bPowered=true;
 SetStatus(TEXT("RUNNING - KEEP CLEAR\nE : PAUSE"));
}
void AWarehouseForklift::RefreshDisplay()
{
 LastDisplayedBattery=BatteryPercent;
 Display->SetText(FText::FromString(FString::Printf(TEXT("%s\nBAT %.1f%%  |  %.0f / 1400 kg%s"),*Status,BatteryPercent,GetLoadMassKg(),bChargePending ? TEXT("\nCHARGE QUEUED") : TEXT(""))));
}
float AWarehouseForklift::GetBatteryEnergyWh() const
{
 return FMath::Max(1.f,BatteryVoltage)*FMath::Max(1.f,BatteryCapacityAh)*FMath::Clamp(BatteryPercent,0.f,100.f)/100.f;
}
float AWarehouseForklift::GetLoadMassKg() const
{
 if (!IsValid(TargetPallet)) return 0.f;
 float Payload=FMath::Max(0.f,TargetPallet->PayloadMassKg);
 if (auto* Strength=AWarehouseDamageSystem::Find(this)) Payload=FMath::Max(Payload,Strength->GetSupportedMass(TargetPallet));
 return Payload+FMath::Max(0.f,TargetPallet->PalletMassKg);
}
TArray<AActor*> AWarehouseForklift::GetPhysicalLoads() const
{
 TArray<AActor*> Loads;
 if (!bSupportingPallet || !IsValid(TargetPallet)) return Loads;
 Loads.Add(TargetPallet);
 for (AActor* Cargo : CarriedCargo) if (IsValid(Cargo)) Loads.Add(Cargo);
 return Loads;
}
bool AWarehouseForklift::PalletOnForks() const
{
 if (!IsValid(TargetPallet)) return false;
 const FVector Local=Carriage->GetComponentTransform().InverseTransformPosition(TargetPallet->GetActorLocation());
 return Local.X>=35 && Local.X<=85 && FMath::Abs(Local.Y)<=25 &&
  FMath::Abs(Local.Z+PalletContactLiftCm)<=5 &&
  FVector::DotProduct(GetActorUpVector(),TargetPallet->GetActorUpVector())>.94f &&
  FMath::Max(FMath::Abs(FVector::DotProduct(GetActorForwardVector(),TargetPallet->GetActorForwardVector())),
   FMath::Abs(FVector::DotProduct(GetActorForwardVector(),TargetPallet->GetActorRightVector())))>.94f;
}
void AWarehouseForklift::ConsumeEnergy(float Wh)
{
 Wh=FMath::Max(0.f,Wh)*FMath::Clamp(BatteryTimeScale,1.f,3600.f);
 EnergyConsumedWh+=FMath::Min(Wh,GetBatteryEnergyWh());
 BatteryPercent=FMath::Clamp(BatteryPercent-100.f*Wh/(FMath::Max(1.f,BatteryVoltage)*FMath::Max(1.f,BatteryCapacityAh)),0.f,100.f);
 if (BatteryPercent<=FMath::Clamp(ChargeBelowPercent,0.f,70.f)) bChargePending=true;
}
void AWarehouseForklift::EndPlay(const EEndPlayReason::Type Reason)
{
 if (FleetCoordinator) FleetCoordinator->Release(this);
 if (IsRemoteControlled()) EndRemoteControl(RemoteOperator);
 if (IsValid(ChargingStation)) ChargingStation->Release(this);
 if (IsValid(WaitingBay)) WaitingBay->Release(this);
 Super::EndPlay(Reason);
}
void AWarehouseForklift::RequestCharging(bool ToFull)
{
 bChargePending=true;
 bChargeToFull=ToFull;
 if (IsRemoteControlled()) { RefreshDisplay(); return; }
 if (bAutonomousMode)
 {
  if (AIState==EWarehouseAIState::Off) ToggleAutonomy();
  RefreshDisplay(); return;
 }
 if (State==EWarehouseCycle::Idle || State==EWarehouseCycle::Complete) BeginChargeTrip();
 else RefreshDisplay();
}
bool AWarehouseForklift::BeginChargeTrip()
{
 if (bMechanicalFailure) { SetMechanicalFailure(); return false; }
 if (!IsValid(ChargingStation)) { StopFor(TEXT("NO CHARGING STATION")); return false; }
 if (bSupportingPallet || LiftOffset>.01f) { StopFor(TEXT("UNLOAD BEFORE CHARGING")); return false; }
 // ponytail: reserved straight charging aisle; use a route planner for other layouts.
 const FVector Offset=ChargingStation->GetActorLocation()-GetActorLocation();
 if (FMath::Abs(FVector::DotProduct(Offset,GetActorRightVector()))>1.f || FMath::Abs(Offset.Z)>1.f ||
     FVector::DotProduct(GetActorForwardVector(),ChargingStation->GetActorForwardVector())<.99996f)
 { StopFor(TEXT("CHARGER ROUTE MISALIGNED")); return false; }
 if (!ChargingStation->TryReserve(this)) { StopFor(TEXT("CHARGER BUSY / OFFLINE")); return false; }
 ReturnLocation=GetActorLocation();
 ResumeState=State;
 State=ChargingStation->IsDocked(this) ? EWarehouseCycle::Charging : EWarehouseCycle::ToCharger;
 bPowered=true;
 BrakeDrive();
 SetStatus(TEXT("TO CHARGER"));
 return true;
}
void AWarehouseForklift::Tick(float DeltaSeconds)
{
 CSV_SCOPED_TIMING_STAT(Warehouse,ForkliftTick);
 Super::Tick(DeltaSeconds);
 if (bEmergencyBlocked && IsRemoteControlled() && FVector::Dist2D(GetActorLocation(),EmergencyLocation)>50.f && CheckSystems(false).IsEmpty())
 { bEmergencyBlocked=false; EmergencyReason.Reset(); }
 if (bPhysicsReady)
 {
  CurrentSpeedCm=FVector::DotProduct(ChassisBody->GetPhysicsLinearVelocity(),GetActorForwardVector());
  LiftOffset=GetActorTransform().InverseTransformPosition(Carriage->GetComponentLocation()).Z;
 }
 BrakeDrive();
 bExperimentSensorWaiting=false;
 UpdateSensorSnapshot();
 AdvanceSimulation(DeltaSeconds);
 UpdatePhysicalRig(FMath::Clamp(DeltaSeconds,0.f,.133333f));
 FWarehouseExperimentMetrics::NotifyVehicleTick(this);
}
bool AWarehouseForklift::RefreshObstacleChecks()
{
 if (IsRemoteControlled()) return false;
 if (!GetWorld()->IsGameWorld()) return true;
 if (ObstacleCheckFrame==GFrameCounter) return true;
 const double Now=GetWorld()->GetTimeSeconds();
 if (LastObstacleCheckSeconds>=0 && Now-LastObstacleCheckSeconds<1.-KINDA_SMALL_NUMBER) return false;
 LastObstacleCheckSeconds=Now;
 ObstacleCheckFrame=GFrameCounter;
 ++ObstacleCheckCount;
 return true;
}
bool AWarehouseForklift::ClearToMove(FVector Delta, bool LiftOnly)
{
 // Manual operation commands the real actuators; Chaos resolves contact.
 // Do not reuse the autonomous scanner's cached prediction as a manual brake.
 if (IsRemoteControlled()) return true;
 if (SensorMode==EWarehouseSensorMode::Autonomous && !AutonomousSensorsReady())
 { BrakeDrive();SetStatus(TEXT("SENSOR WAIT - FRESH SCAN REQUIRED"));return false; }
 bool& CachedClear=LiftOnly ? bLiftObstacleClear : bMovementObstacleClear;
 FString& CachedReason=LiftOnly ? LiftObstacleReason : MovementObstacleReason;
 int32& ConsumedSnapshot=LiftOnly ? LiftObstacleSnapshot : MovementObstacleSnapshot;
 if (SensorMode==EWarehouseSensorMode::Autonomous)
 {
  FVector& LastDirection=LiftOnly ? LastLiftScanDirection : LastMovementScanDirection;
  const FVector Direction=Delta.GetSafeNormal();
  if (Direction.IsNearlyZero()!=LastDirection.IsNearlyZero() || FVector::DotProduct(Direction,LastDirection)<0)
   ConsumedSnapshot=INDEX_NONE;
  LastDirection=Direction;
 }
 if (!ConsumeObstacleSnapshot(ConsumedSnapshot))
 {
  if (!CachedClear) StopFor(CachedReason);
  return CachedClear;
 }
 CachedClear=true; CachedReason.Reset();
 auto Blocked=[&](const TCHAR* Reason)
 {
  CachedClear=false; CachedReason=Reason; StopFor(CachedReason); return false;
 };
 // Safety envelope includes both the chassis and exposed forks. Pawn includes players and human NPCs.
 FHitResult PersonHit;
 FCollisionObjectQueryParams People(ECC_Pawn); People.AddObjectTypesToQuery(ECC_PhysicsBody);
 FCollisionQueryParams SafetyParams(SCENE_QUERY_STAT(PersonSafety),false,this);
 const FVector SafetyCenter=GetActorLocation()+GetActorForwardVector()*30+FVector(0,0,110);
 const float ReactionSeconds=SensorMode==EWarehouseSensorMode::Autonomous ? 1.1f : .2f;
 const float LookAhead=FMath::Max(100.f,CurrentSpeedCm*CurrentSpeedCm/100.f+FMath::Abs(CurrentSpeedCm)*ReactionSeconds+20.f);
 const FVector SafetyEnd=SafetyCenter+(LiftOnly ? FVector::ZeroVector : Delta+Delta.GetSafeNormal()*LookAhead);
 TArray<AActor*> SafetyIgnored=GetPhysicalLoads();
 // A stationary co-rider beside the truck must not veto an otherwise clear
 // exit through the broad human zone. Only a PLC-authorized straight exit gets
 // this exception; the per-part sensed/native sweeps below still include them.
 if (!LiftOnly && bFloorTransfer && AIState==EWarehouseAIState::ElevatorExit && IsValid(Elevator) &&
     FVector::DotProduct(Delta,Elevator->GetActorForwardVector())<0.f)
  SafetyIgnored.Append(Elevator->GetExitPassengers(this));
 SafetyParams.AddIgnoredActors(SafetyIgnored);
 TArray<FHitResult> PeopleHits;
 const bool SensorDriven=SensorMode==EWarehouseSensorMode::Autonomous;
 if (!SensorDriven) GetWorld()->SweepMultiByObjectType(PeopleHits,SafetyCenter,SafetyEnd,GetActorQuat(),People,FCollisionShape::MakeBox(FVector(110,75,110)),SafetyParams);
 if (SensorDriven)
 {
  const FBox SafetyBox(FVector(-110,-75,-110),FVector(110,75,110));
  const int32 Samples=FMath::Max(1,FMath::CeilToInt(FVector::Dist(SafetyCenter,SafetyEnd)/20.f));
  for (int32 I=0;I<=Samples;++I)
   if (!PerceivedBoxClear(FTransform(GetActorQuat(),FMath::Lerp(SafetyCenter,SafetyEnd,float(I)/Samples)),SafetyBox,SafetyIgnored,true))
    return Blocked(TEXT("PERSON IN SAFETY ZONE"));
 }
 else if (PeopleHits.ContainsByPredicate([](const FHitResult& Hit) { return WarehousePhysics::IsPhysicalContact(Hit.GetComponent()) && Hit.GetActor() && (Hit.GetActor()->ActorHasTag(TEXT("WarehousePhysicalHuman")) || Hit.GetComponent()->GetCollisionObjectType()==ECC_Pawn); }))
 {
  return Blocked(TEXT("PERSON IN SAFETY ZONE"));
 }
 TArray<UStaticMeshComponent*> Parts;
 GetComponents(Parts);
 // A dynamic load settles against the floor independently of the actuator.
 // Sweeping it as a rigid extension of the lift falsely blocks normal lowering.
 if (!LiftOnly && bSupportingPallet && IsValid(TargetPallet))
 {
  TArray<UStaticMeshComponent*> LoadParts;
  TargetPallet->GetComponents(LoadParts);
  Parts.Append(LoadParts);
 }
 for (AActor* Load : CarriedCargo) if (!LiftOnly && bSupportingPallet && IsValid(Load))
 {
  TArray<UStaticMeshComponent*> LoadParts; Load->GetComponents(LoadParts); Parts.Append(LoadParts);
 }
 FComponentQueryParams Params(SCENE_QUERY_STAT(ForkliftSweep),this);
 for (AActor* Load : CarriedCargo) if (bSupportingPallet && IsValid(Load)) Params.AddIgnoredActor(Load);
 if (bSupportingPallet) Params.AddIgnoredActor(TargetPallet);
 for (auto* Part : Parts)
 {
  if (!WarehousePhysics::IsPhysicalContact(Part)) continue;
  FVector PartDelta=Delta;
  if (LiftOnly && Part->GetOwner()==this)
  {
   if (Part==LiftStage || Part->IsAttachedTo(LiftStage)) PartDelta*=.5f;
   else if (Part!=CarriageBody && !Part->IsAttachedTo(CarriageBody)) continue;
  }
  const bool TargetContact=IsValid(TargetPallet) && Part->GetOwner()==this &&
   (Part==CarriageBody || Part->GetName().StartsWith(TEXT("Fork"))) && (AIState==EWarehouseAIState::InsertFork ||
   AIState==EWarehouseAIState::CorrectFork || AIState==EWarehouseAIState::VerifyInsertion ||
   AIState==EWarehouseAIState::WithdrawFork ||
   // Empty tines sliding back out of a load left in place (no slot headroom to lift it) touch only that pallet.
   (AIState==EWarehouseAIState::DepartPickup && bAbandonPickup) ||
   // A grounded handoff clears bSupportingPallet before the tines finish
   // lowering. Their intended target contact is still mechanical; cached
   // pallet surfaces must not be mistaken for a new obstacle during release.
   // A servo settled below its release setpoint may correct upwards within
   // the existing 2mm mechanical contact tolerance. Native contacts remain active.
   (AIState==EWarehouseAIState::LowerLoad && LiftOnly && bPalletReleased && Delta.Z<=.2f) ||
   AIState==EWarehouseAIState::RecoverLower || AIState==EWarehouseAIState::RecoverWithdraw);
  if (SensorDriven)
  {
   TArray<AActor*> Ignored=GetPhysicalLoads();
   if (TargetContact) Ignored.Add(TargetPallet);
   FVector ForecastDelta=PartDelta;
   if (!LiftOnly && !bRouteSensorForecast && !PartDelta.IsNearlyZero())
   {
    // Direct precision travel has no route polyline. Keep the same one-second
    // reaction/braking allowance along this short commanded line.
    const float Speed=FMath::Max(FMath::Abs(CurrentSpeedCm),float(PartDelta.Size()/FMath::Max(.008f,GetWorld()->GetDeltaSeconds())));
    const float Ahead=FMath::Min(Speed*1.1f+Speed*Speed/100.f+2.f,SensorPrecisionDistanceCm);
    ForecastDelta=PartDelta.GetSafeNormal()*FMath::Max(float(PartDelta.Size()),Ahead);
   }
   const bool LoadedRetreat=!LiftOnly && AIState==EWarehouseAIState::RecoverWithdraw &&
    FVector::DotProduct(PartDelta,GetActorForwardVector())<0;
   if (!PerceivedMotionClear(Part,ForecastDelta,Ignored,LoadedRetreat)) return Blocked(TEXT("OBSTACLE / SENSOR OBSERVATION"));
  }
  // A welded child still contributes its own known geometry to point-cloud
  // prediction. Its parent's native Chaos sweep already contains the child;
  // repeating that combined shape from the child origin invents an obstacle.
  if (Part->BodyInstance.WeldParent) continue;
  TArray<FHitResult> Hits;
  GetWorld()->ComponentSweepMulti(Hits,Part,Part->GetComponentLocation(),Part->GetComponentLocation()+PartDelta,Part->GetComponentQuat(),Params);
  for (const FHitResult& Hit : Hits)
  {
   // Autonomous prediction uses only the published building map and saved
   // sensor surfaces. Only already-touching fork/target contact (2mm native
   // contact tolerance), not an unseen future target pose, is mechanical data.
   const bool MechanicalTargetContact=TargetContact && Hit.GetActor()==TargetPallet &&
    (Hit.bStartPenetrating || Hit.Distance<=.2f);
   if (SensorDriven && !SensorKit->IsKnownComponent(Hit.GetComponent()) &&
       !MechanicalTargetContact) continue;
   // A PLC-certified lift gap produces a sloped tyre/edge normal and a small
   // physical sag. It must be tested before the flat-ground normal filter;
   // this narrow check still requires two actual aligned bearing surfaces.
   if (!LiftOnly && Wheels.Contains(Part) && PartDelta.Z>=-.001f && IsValid(Elevator))
   {
    // A tyre already resting across the 6 cm gap starts the sweep 0.1 mm inside the slab edge, and Chaos then
    // returns a depenetration normal (s2 L3 boarding, 2026-12-02: Z 0.483 vs geometric 0.92), so the certified
    // seam was braked as an obstacle for 30 s. A cylinder touches an edge along the line from that edge to its
    // axle, so use that rolling-plane normal; every other certified-seam condition is unchanged.
    FHitResult Seam=Hit;
    if (Hit.bStartPenetrating)
    {
     const FVector Axle=GetActorRightVector();
     FVector Normal=Part->GetComponentLocation()-Hit.ImpactPoint;
     Normal-=Axle*FVector::DotProduct(Normal,Axle);
     if (Normal.Normalize()) Seam.Normal=Seam.ImpactNormal=Normal;
    }
    if (Elevator->IsCertifiedLandingSeam(this,Part,Seam)) continue;
   }
   // A rolling tyre's convex sweep can return a slightly tilted wheel normal
   // against a flat floor. Confirm its actual bearing surface instead of
   // treating that ordinary rolling contact as an inward obstacle.
   // Observed on the warehouse map: tyre sweeps against flat floor returned normal Z 0.925-0.957 and were reported as
   // OBSTACLE / CONTACT, sending the forklift into a ~30s withdraw-and-replan. The bearing checks below still require
   // a flat supporting surface under the wheel.
   if (!LiftOnly && Wheels.Contains(Part) && Hit.Normal.Z>(CVarOptWheelNormal.GetValueOnGameThread()!=0 ? .9f : .98f) &&
       Hit.PenetrationDepth<.5f && PartDelta.Z>=-.001f)
   {
    FCollisionQueryParams Bearing(SCENE_QUERY_STAT(RollingTyreSupport),false,this);
    Bearing.AddIgnoredActors(GetPhysicalLoads());
    FHitResult Ground;
    const float Radius=Part->GetStaticMesh()->GetBoundingBox().GetExtent().Z*Part->GetComponentScale().GetAbs().Z;
    const FVector RayStart=Part->GetComponentLocation(),RayEnd=RayStart-FVector(0,0,Radius+5.f);
    auto* Surface=Hit.GetComponent();
    // Coplanar floor pieces can trade the first world trace hit. Verify the
    // swept component's own native bearing surface, retaining the channel rule.
    const bool BearingHit=Surface && Surface->IsQueryCollisionEnabled() &&
     Surface->GetCollisionResponseToChannel(ECC_Visibility)==ECR_Block &&
     Surface->LineTraceComponent(Ground,RayStart,RayEnd,Bearing);
    if (BearingHit && Ground.ImpactNormal.Z>.98f) continue;
    // At a slab seam the tyre reaches the next slab before its centre does.
    // Require a non-simulating flat bearing below the centre and the same
    // upward plane on the swept component at its real contact point. Editor
    // mobility alone does not tell whether a bearing is a dynamic rigid body.
    FHitResult BelowWheel,AtSeam;
    const bool WorldBearingHit=!BearingHit && Surface && !Surface->IsSimulatingPhysics() &&
     Surface->IsQueryCollisionEnabled() && Surface->GetCollisionResponseToChannel(ECC_Visibility)==ECR_Block &&
     (SensorDriven ? PerceivedFloorSupport(FVector(RayStart.X,RayStart.Y,GetActorLocation().Z),&BelowWheel) :
      GetWorld()->LineTraceSingleByChannel(BelowWheel,RayStart,RayEnd,ECC_Visibility,Bearing)) &&
     BelowWheel.GetComponent() && !BelowWheel.GetComponent()->IsSimulatingPhysics() && BelowWheel.ImpactNormal.Z>.98f;
    FVector SeamRayPoint=Hit.ImpactPoint;
    bool SeamBearingHit=WorldBearingHit && Surface->LineTraceComponent(AtSeam,
     SeamRayPoint+FVector(0,0,2),SeamRayPoint-FVector(0,0,2),Bearing);
    bool SeamInsetAttempted=false;
    if (WorldBearingHit && !SeamBearingHit)
    {
     // A convex contact can lie just beyond a shared triangle/box edge.
     // Inset across the actual slab edge, even if its centre is hundreds
     // of centimetres away along that edge. Still require native support.
     SeamInsetAttempted=true;
     const FBox Interior=Surface->Bounds.GetBox().ExpandBy(FVector(-.1f,-.1f,0));
     SeamRayPoint=Interior.GetClosestPointTo(Hit.ImpactPoint);
     SeamRayPoint.Z=Hit.ImpactPoint.Z;
     SeamBearingHit=FVector::DistSquared2D(SeamRayPoint,Hit.ImpactPoint)<=FMath::Square(.5f) && Surface->LineTraceComponent(AtSeam,
      SeamRayPoint+FVector(0,0,2),SeamRayPoint-FVector(0,0,2),Bearing);
    }
    if (SeamBearingHit && AtSeam.ImpactNormal.Z>.98f &&
        FMath::Abs(AtSeam.ImpactPoint.Z-BelowWheel.ImpactPoint.Z)<.5f) continue;
    if (FParse::Param(FCommandLine::Get(),TEXT("DriveDiagnostics")))
     UE_LOG(LogTemp,Log,TEXT("AGV_BEARING_REJECT %s wheel=%s surface=%s/%s surfaceMobility=%d surfaceSimulating=%d ray=%s -> %s nativeHit=%d point=%s normal=%s sweepPoint=%s sweepNormal=%s penetration=%.4f worldBearing=%d worldSurface=%s/%s worldMobility=%d worldSimulating=%d worldPoint=%s worldNormal=%s seamInset=%d seamRayPoint=%s seamBearing=%d seamPoint=%s seamNormal=%s"),
      *VehicleName,*Part->GetName(),*GetNameSafe(Hit.GetActor()),*GetNameSafe(Surface),
      Surface ? int32(Surface->Mobility) : -1,Surface && Surface->IsSimulatingPhysics(),*RayStart.ToString(),*RayEnd.ToString(),
      BearingHit,*Ground.ImpactPoint.ToString(),*Ground.ImpactNormal.ToString(),*Hit.ImpactPoint.ToString(),*Hit.Normal.ToString(),Hit.PenetrationDepth,
      WorldBearingHit,*GetNameSafe(BelowWheel.GetActor()),*GetNameSafe(BelowWheel.GetComponent()),
      BelowWheel.GetComponent() ? int32(BelowWheel.GetComponent()->Mobility) : -1,
      BelowWheel.GetComponent() && BelowWheel.GetComponent()->IsSimulatingPhysics(),
      *BelowWheel.ImpactPoint.ToString(),*BelowWheel.ImpactNormal.ToString(),SeamInsetAttempted,*SeamRayPoint.ToString(),
      SeamBearingHit,*AtSeam.ImpactPoint.ToString(),*AtSeam.ImpactNormal.ToString());
   }
   // A tyre rolling over the seam between two coplanar floor slabs can touch the next slab's side face
   // (normal Z 0.44-0.69 at WH_InboundFloor, 2026-11-10) and was braked as an obstacle. Treat it as a seam
   // only when the floor under the wheel is a different static slab whose top is level (0.5 cm) with the
   // touched slab's top and the contact lies within 2 cm below that top: a real kerb stands higher.
   if (!LiftOnly && Wheels.Contains(Part) && PartDelta.Z>=-.001f && Hit.Normal.Z<=.9f && Hit.GetComponent() &&
       !Hit.GetComponent()->IsSimulatingPhysics())
   {
    const UPrimitiveComponent* Surface=Hit.GetComponent();
    const float Top=Surface->Bounds.Origin.Z+Surface->Bounds.BoxExtent.Z;
    FCollisionQueryParams Under(SCENE_QUERY_STAT(SlabSeamEdge),false,this);
    Under.AddIgnoredActors(GetPhysicalLoads());
    const float Radius=Part->GetStaticMesh()->GetBoundingBox().GetExtent().Z*Part->GetComponentScale().GetAbs().Z;
    const FVector Centre=Part->GetComponentLocation();
    FHitResult Below;
    if (GetWorld()->LineTraceSingleByChannel(Below,Centre,Centre-FVector(0,0,Radius+5.f),ECC_Visibility,Under) &&
        Below.GetComponent() && Below.GetComponent()!=Surface && !Below.GetComponent()->IsSimulatingPhysics() &&
        Below.ImpactNormal.Z>.98f && FMath::Abs(Below.ImpactPoint.Z-Top)<.5f && Top-Hit.ImpactPoint.Z<2.f && Hit.ImpactPoint.Z<=Top+.5f)
     continue;
   }
   // An existing contact must allow separating or sliding motion, including withdrawing
   // a jammed tine. Inward motion still brakes; native contact is never disabled.
   const float Into=FVector::DotProduct(PartDelta,Hit.Normal);
   if (Hit.bBlockingHit && (Into<-.001f || (Hit.bStartPenetrating && Hit.PenetrationDepth>.2f && PartDelta.IsNearlyZero(.001f))))
   {
    UE_LOG(LogTemp,Log,TEXT("AGV_CONTACT %s %s -> %s, lift %.3f, support %.3f, penetration %.3f, normal %s"),*VehicleName,*Part->GetName(),*GetNameSafe(Hit.GetActor()),LiftOffset,PalletContactLiftCm,Hit.PenetrationDepth,*Hit.Normal.ToString());
    // Prediction only commands a brake. Damage is generated by actual Chaos contact impulses.
    return Blocked(TEXT("OBSTACLE / CONTACT"));
   }
  }
 }
 return true;
}
bool AWarehouseForklift::MoveVehicle(FVector Delta)
{
 return CommandDrive(FVector::DotProduct(Delta,GetActorForwardVector())/FMath::Max(.008f,GetWorld()->GetDeltaSeconds()),0,GetWorld()->GetDeltaSeconds());
}
bool AWarehouseForklift::MoveLift(float Height)
{
 if (Height<0 || Height>FMath::Clamp(MaxForkHeightCm,10.f,160.f)-9.5f+.001f) { StopFor(TEXT("LIFT HEIGHT LIMIT")); return false; }
 if (!ClearToMove(FVector(0,0,Height-LiftOffset),true)) return false;
 DesiredLift=Height;
 return true;
}
bool AWarehouseForklift::MoveToLine(FVector Destination,float Speed,float Dt,float ArrivalTolerance)
{
 const FVector Offset=Destination-GetActorLocation();
 const bool ElevatorLine=IsValid(Elevator) && (AIState==EWarehouseAIState::ElevatorCall || AIState==EWarehouseAIState::ElevatorBoard || AIState==EWarehouseAIState::ElevatorExit);
 const bool PalletLine=AIState==EWarehouseAIState::AlignVehicle || AIState==EWarehouseAIState::InsertFork;
 const FTransform PalletFrame=FTransform(FRotator(0,PickupEntryQuarterTurns*90.f,0))*ObservedPallet;
 const float LateralLimit=AIState==EWarehouseAIState::DockCharge ? ChargingDockLateralLimitCm : AIState==EWarehouseAIState::AlignUnload ? 15.f :
  PalletLine ? 7.f : 5.f;
 // A long straight boarding line magnifies a small heading error. Measure
 // corridor departure against the shaft, then steer onto that same line.
 // Heading error over a long insertion line is not a lateral miss of the holes.
 const FVector LateralAxis=ElevatorLine ? Elevator->GetActorRightVector() : PalletLine ? PalletFrame.GetUnitAxis(EAxis::Y) : GetActorRightVector();
 if (FMath::Abs(FVector::DotProduct(Offset,LateralAxis))>LateralLimit || FMath::Abs(Offset.Z)>3)
 { StopFor(TEXT("ROUTE MISALIGNED")); return false; }
 const FVector TravelAxis=ElevatorLine ? Elevator->GetActorForwardVector() : GetActorForwardVector();
 const float Distance=FVector::DotProduct(Offset,TravelAxis);
 if (FMath::Abs(Distance)<ArrivalTolerance) { BrakeDrive(); return FMath::Abs(CurrentSpeedCm)<1.f; }
 if (bAutonomousMode && FleetCoordinator && !bTrafficEscape)
 {
  const FTransform Goal(GetActorQuat(),Destination);
  if (!FleetCoordinator->Permit(this,&Goal)) return false;
 }
 Speed=FMath::Min(Speed,bSupportingPallet ? FMath::Min(100.f,LoadedTravelSpeedCm) : FMath::Min(180.f,EmptyTravelSpeedCm));
 const float TargetSpeed=FMath::Sign(Distance)*FMath::Min(Speed,FMath::Sqrt(240.f*FMath::Abs(Distance)));
 const float Lateral=FVector::DotProduct(Offset,GetActorRightVector());
 float Curvature=FMath::Clamp(2.f*Lateral/FMath::Max(1600.f,Offset.SizeSquared2D()),-1.f/117.3f,1.f/117.3f);
 const AActor* LineGuide=ElevatorLine ? static_cast<AActor*>(Elevator.Get()) :
  AIState==EWarehouseAIState::DockCharge && IsValid(ChargingStation) ? static_cast<AActor*>(ChargingStation.Get()) : nullptr;
 if (LineGuide && Wheels[1] && Wheels[2])
 {
  // Follow the dock's straight axle line, rather than chasing a point at the
  // actor origin. A shrinking point lookahead turned the vehicle as it reached
  // the contact, then the final pivot displaced that same contact sideways.
  const FVector Axle=(Wheels[1]->GetComponentLocation()+Wheels[2]->GetComponentLocation())*.5f;
  const FVector LocalAxle=GetActorTransform().InverseTransformPosition(Axle);
  const FVector TargetAxle=FTransform(LineGuide->GetActorQuat(),Destination).TransformPosition(LocalAxle);
  const float Cross=FVector::DotProduct(TargetAxle-Axle,LineGuide->GetActorRightVector());
  const float LookAhead=ElevatorLine ? 30.f : FMath::Max(10.f,ChargingLineLookaheadCm);
  const float Heading=LineGuide->GetActorRotation().Yaw+FMath::RadiansToDegrees(FMath::Atan(FMath::Sign(Distance)*Cross/LookAhead));
  const float Error=FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw,Heading));
  Curvature=FMath::Sign(Distance)*FMath::Clamp(Error/LookAhead,-1.f/117.3f,1.f/117.3f);
 }
 if (AIState==EWarehouseAIState::InsertFork)
 {
  const float HeadingError=FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw,PalletFrame.Rotator().Yaw));
  // Keep both long tines parallel to the sensed holes. Chasing a centimetre
  // lateral point error at the end otherwise turns the fork out of alignment.
  Curvature=FMath::Sign(Distance)*FMath::Clamp(HeadingError/25.f,-1.f/117.3f,1.f/117.3f);
 }
 TGuardValue<float> PrecisionStop(SensorPrecisionDistanceCm,FMath::Abs(Distance));
 CommandDrive(FMath::Sign(Distance)*FMath::Min(FMath::Abs(TargetSpeed),FMath::Abs(Distance)*2.f),Curvature,Dt);
 return false;
}
void AWarehouseForklift::AdvanceSimulation(float DeltaSeconds)
{
 if (FMath::Abs(BatteryPercent-LastDisplayedBattery)>=.1f) RefreshDisplay();
 if (RemoteOperator)
 {
  if (!IsValid(RemoteOperator)) { RemoteOperator=nullptr; bPowered=false; BrakeDrive(); }
  else { AdvanceRemote(FMath::Clamp(DeltaSeconds,0.f,.133333f)); return; }
 }
 if (bAutonomousMode) { AdvanceAutonomy(FMath::Clamp(DeltaSeconds,0.f,.133333f)); return; }
 if (bMechanicalFailure || !bPowered) return;
 const float Dt=FMath::Clamp(DeltaSeconds,0.f,.133333f);
 if (Dt<=0) return;
 if (State==EWarehouseCycle::Charging)
 {
  if (!IsValid(ChargingStation) || !ChargingStation->bMainsPower || ChargingStation->PowerKw<=0 || ChargingStation->Efficiency<=0 || ChargingStation->Occupant!=this || !ChargingStation->IsDocked(this))
  { StopFor(TEXT("CHARGING CONTACT / POWER LOST")); return; }
  if (!ClearToMove(FVector::ZeroVector,true)) return;
  const float Target=bChargeToFull ? 100.f : FMath::Clamp(ResumeAtPercent,75.f,100.f);
  BatteryPercent=FMath::Min(Target,BatteryPercent+100.f*FMath::Max(0.f,ChargingStation->PowerKw)*1000.f*FMath::Clamp(ChargingStation->Efficiency,0.f,1.f)*Dt*FMath::Clamp(BatteryTimeScale,1.f,3600.f)/(3600.f*FMath::Max(1.f,BatteryVoltage)*FMath::Max(1.f,BatteryCapacityAh)));
  ChargingStation->ShowCharge(BatteryPercent,true);
  if (BatteryPercent>=Target) { bChargePending=false; bChargeToFull=false; State=EWarehouseCycle::Returning; SetStatus(TEXT("CHARGE COMPLETE - RETURNING")); ChargingStation->ShowCharge(BatteryPercent,false); }
  return;
 }
 if (BatteryPercent<=0) { StopFor(TEXT("BATTERY EMPTY - RECOVERY REQUIRED")); return; }
 ConsumeEnergy(100.f*Dt/3600.f);
 if (BatteryPercent<=0) { StopFor(TEXT("BATTERY EMPTY - RECOVERY REQUIRED")); return; }
 if (State==EWarehouseCycle::ToCharger || State==EWarehouseCycle::Docking || State==EWarehouseCycle::Returning)
 {
  if (!IsValid(ChargingStation)) { StopFor(TEXT("CHARGER LOST")); return; }
  if (State!=EWarehouseCycle::Returning && (!ChargingStation->bMainsPower || ChargingStation->Occupant!=this)) { StopFor(TEXT("CHARGER BUSY / OFFLINE")); return; }
  const FVector Dock=ChargingStation->GetActorLocation();
  const FVector Approach=Dock+ChargingStation->GetActorForwardVector()*120.f;
  if (State==EWarehouseCycle::ToCharger && MoveToLine(Approach,EmptyTravelSpeedCm,Dt)) { State=EWarehouseCycle::Docking; SetStatus(TEXT("DOCKING")); }
  else if (State==EWarehouseCycle::Docking && MoveToLine(Dock,10.f,Dt))
  {
   if (!ChargingStation->IsDocked(this)) { StopFor(TEXT("DOCK ALIGNMENT FAILED")); return; }
   State=EWarehouseCycle::Charging; SetStatus(TEXT("CHARGING"));
  }
  else if (State==EWarehouseCycle::Returning && MoveToLine(ReturnLocation,ForkLeadingSpeedCm,Dt))
  {
   ChargingStation->Release(this);
   State=ResumeState;
   if (State==EWarehouseCycle::Idle) { StartLocation=GetActorLocation(); State=EWarehouseCycle::Approach; SetStatus(TEXT("WORK RESUMED")); }
   else { bPowered=false; SetStatus(TEXT("JOB COMPLETE - READY")); }
  }
  return;
 }
 if (!IsValid(TargetPallet)) { StopFor(TEXT("TARGET LOST")); return; }
 if (auto* Strength=AWarehouseDamageSystem::Find(this); Strength && Strength->HasFailed(TargetPallet)) { StopFor(TEXT("PALLET DAMAGED - REPLACE")); return; }
 if (GetLoadMassKg()>FMath::Min(1400.f,RatedLoadKg)) { StopFor(TEXT("OVERLOAD - REMOVE LOAD")); return; }
 if (TaskForkHeightCm<12 || TaskForkHeightCm>FMath::Min(160.f,MaxForkHeightCm)) { StopFor(TEXT("TASK EXCEEDS LIFT LIMIT")); return; }
 const FVector Forward=GetActorForwardVector();
 switch(State)
 {
 case EWarehouseCycle::Approach:
 {
  const FVector Offset=TargetPallet->GetActorLocation()-GetActorLocation();
  if (FMath::Abs(FVector::DotProduct(Offset,GetActorRightVector()))>5 ||
      FVector::DotProduct(Forward,TargetPallet->GetActorForwardVector())<FMath::Cos(FMath::DegreesToRadians(2.f)))
  { StopFor(TEXT("ALIGN PALLET")); break; }
  const float Remaining=FVector::DotProduct(Offset,Forward)-65;
  if (Remaining < -1) { StopFor(TEXT("TARGET TOO CLOSE")); break; }
  if (Remaining>.5f) { MoveToLine(TargetPallet->GetActorLocation()-Forward*65,ForkLeadingSpeedCm,Dt); break; }
  BrakeDrive();
  if (!TargetPallet->CanEngage(Carriage->GetComponentTransform())) { StopFor(TEXT("FORK INSERTION FAILED")); break; }
  PalletContactLiftCm=TargetPallet->GetSupportLiftOffset(Carriage->GetComponentTransform());
  if (PalletContactLiftCm<0) { StopFor(TEXT("NO PALLET SUPPORT")); break; }
  State=EWarehouseCycle::Lift;
  SetStatus(TEXT("LIFTING"));
  break;
 }
 case EWarehouseCycle::Lift:
  if (!bSupportingPallet)
  {
   // Both tines must be fully inserted before the underside contact is accepted.
   if (!TargetPallet->CanEngage(Carriage->GetComponentTransform())) { StopFor(TEXT("FORK INSERTION FAILED")); break; }
   TrackCargo(); bSupportingPallet=true;
  }
  if (MoveLift(TaskForkHeightCm-9.5f) && FMath::Abs(LiftOffset-(TaskForkHeightCm-9.5f))<.4f) { State=EWarehouseCycle::TravelLower; SetStatus(TEXT("LOWERING TO TRAVEL HEIGHT")); }
  break;
 case EWarehouseCycle::TravelLower:
  if (MoveLift(FMath::Min(TaskForkHeightCm,20.f)-9.5f) && LiftOffset<=10.9f) { State=EWarehouseCycle::Reverse; SetStatus(TEXT("REVERSING")); }
  break;
 case EWarehouseCycle::Reverse:
 {
  if (MoveToLine(StartLocation,LoadedTravelSpeedCm,Dt)) { State=EWarehouseCycle::Lower; SetStatus(TEXT("LOWERING")); }
  break;
 }
 case EWarehouseCycle::Lower:
  if (bSupportingPallet)
  {
   if (!MoveLift(PalletContactLiftCm)) break;
   if (LiftOffset<=PalletContactLiftCm+.4f) { bSupportingPallet=false; }
  }
  else if (MoveLift(0.f) && FMath::Abs(LiftOffset)<.4f)
  { State=EWarehouseCycle::Withdraw; WithdrawStart=GetActorLocation(); SetStatus(TEXT("WITHDRAWING")); }
  break;
 case EWarehouseCycle::Withdraw:
 {
  if (MoveToLine(WithdrawStart-Forward*130,30.f,Dt))
  {
   State=EWarehouseCycle::Complete;
   if (bChargePending) BeginChargeTrip();
   else { bPowered=false; SetStatus(TEXT("CYCLE COMPLETE")); }
  }
  break;
 }
 default: break;
 }
}
