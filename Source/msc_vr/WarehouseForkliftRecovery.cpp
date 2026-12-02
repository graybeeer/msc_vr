#include "WarehouseForklift.h"
#include "WarehousePallet.h"
#include "WarehouseChargingStation.h"
#include "WarehouseElevator.h"
#include "WarehouseFleetCoordinator.h"
#include "WarehousePhysics.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"

bool AWarehouseForklift::IsRecovering() const
{
 return AIState==EWarehouseAIState::RecoverLower || AIState==EWarehouseAIState::RecoverWithdraw || AIState==EWarehouseAIState::RecoverReplan;
}

bool AWarehouseForklift::CanRecoverBeforeElevatorBoarding(EWarehouseAIState From) const
{
 return bFloorTransfer && (From==EWarehouseAIState::ElevatorApproach || From==EWarehouseAIState::ElevatorCall) &&
  IsValid(Elevator) && Elevator->ReservedVehicle!=this && TransferFromFloor!=INDEX_NONE &&
  FMath::Abs(GetActorLocation().Z-Elevator->FloorHeight(TransferFromFloor))<=3.f;
}

void AWarehouseForklift::RecoveryFault(const TCHAR* Reason,const TCHAR* PlayerMessage)
{
 if (TryDeferCurrentWork(Reason,PlayerMessage)) return;
 bEmergencyBlocked=true; EmergencyReason=PlayerMessage; EmergencyLocation=GetActorLocation();
 ReportJob(TEXT("EMERGENCY"),Reason);
 FaultAI(Reason);
}

bool AWarehouseForklift::TryHybridReplanHere(EWarehouseAIState From)
{
 if (!bRouteFromHybrid || (From!=EWarehouseAIState::NavigatePickup && From!=EWarehouseAIState::NavigateDelivery && From!=EWarehouseAIState::NavigateParking)) return false;
 if (HybridRouteReplans==0 || FVector::Dist2D(GetActorLocation(),HybridReplanProgress)>=100.f)
 { HybridRouteReplans=0;HybridReplanProgress=GetActorLocation(); }
 if (HybridRouteReplans>=3 || (From==EWarehouseAIState::NavigatePickup && !IsValid(TargetPallet))) return false;
 if (From==EWarehouseAIState::NavigatePickup && !RackApproachClear(TaskSourcePose(),true)) return false;
 const FTransform Goal=From==EWarehouseAIState::NavigatePickup ? PalletApproach(TaskSourcePose(),PickupApproachDistanceCm,true) :
  From==EWarehouseAIState::NavigateDelivery ? PalletApproach(ActiveJob.Destination,220) : IdlePose;
 const bool Found=From==EWarehouseAIState::NavigatePickup ? PlanPickupTravelTo(Goal,false) :
  From==EWarehouseAIState::NavigateDelivery && ActiveJob.SourceSystem==TEXT("FMS-COMPUTER") ? PlanDeliveryApproach() : PlanAutonomousRoute(Goal);
 if (!Found) return false;
 ++HybridRouteReplans;++DetourCount;
 ReportJob(TEXT("REPLANNED"),TEXT("SENSED OBSTACLE - NEW ROUTE FROM HERE"));
 ProgressLocation=GetActorLocation();StalledSeconds=0;WaitSeconds=0;
 TransitionAI(From,TEXT("SENSED OBSTACLE - NEW ROUTE FROM HERE"));
 bRouteStarted=true;
 return true;
}

bool AWarehouseForklift::BeginRecovery(EWarehouseAIState From,const FString& Reason)
{
 BrakeDrive();
 if (IsRemoteControlled() || IsRecovering()) return false;
 bObservedPickupEscape=false;
 const bool BeforeBoarding=CanRecoverBeforeElevatorBoarding(From);
 if ((bFloorTransfer && !BeforeBoarding) || (bSupportingPallet && LiftOffset>20.f))
 {
  UE_LOG(LogTemp,Log,TEXT("AGV_RECOVERY_REFUSED_RAISED %s reason=%s from=%d lift=%.1f pose=%s route=%d/%d"),
   *VehicleName,*Reason,int32(From),LiftOffset,*GetActorTransform().ToString(),RouteIndex,PlannedRoute.Num());
  RecoveryFault(TEXT("RECOVERY REQUIRES SAFE FLOOR / LOW LOAD - OPERATOR REQUIRED"),TEXT("승강기 또는 높은 적재 상태에서 자동 탈출할 수 없습니다."));
  return false;
 }
 // A hybrid route is not tied to the lanes and can meet something the sensors could not see when it was planned.
 // Route around it from where the vehicle stands: backing away blindly once ended up against a pallet behind it (2026-10-30).
 const bool RouteBlocked=Reason==TEXT("OBSTACLE ON ROUTE") || Reason==TEXT("OBSTACLE / TURN CLEARANCE");
 const bool PickupDepartureBlocked=RouteBlocked && From==EWarehouseAIState::NavigatePickup &&
  SensorMode==EWarehouseSensorMode::Autonomous && !bSupportingPallet && (HybridRouteReplans>0 || ObservedRouteReplans>0) &&
  !PlannedRoute.IsEmpty() && PlannedRoute[0].EscapeOrigin.IsSet() &&
  FVector::DistSquared2D(GetActorLocation(),PlannedRoute[0].EscapeOrigin.GetValue())<FMath::Square(FWarehouseRoutePoint::EscapeRadiusCm);
 if (RouteBlocked && !PickupDepartureBlocked && TryHybridReplanHere(From)) return true;
 bool AlignmentRetry=false;
 const bool RaisedRackAlignment=From==EWarehouseAIState::AlignVehicle && IsValid(TargetPallet) &&
  bObservedTargetValid && ObservedPallet.GetLocation().Z-FloorBase(ObservedPallet.GetLocation().Z)>5.f;
 if (From==EWarehouseAIState::AlignVehicle && IsValid(TargetPallet))
 {
  const FTransform Reference=SensorMode==EWarehouseSensorMode::Autonomous ? ObservedPallet : TargetPallet->GetActorTransform();
  const FVector Offset=Reference.GetLocation()-GetActorLocation();
  const float Ahead=FVector::DotProduct(Offset,GetActorForwardVector());
  AlignmentRetry=Ahead>0 && Ahead<=PalletDetectionRangeCm &&
   FMath::Abs(FVector::DotProduct(Offset,GetActorRightVector()))<=50.f &&
   FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw,PalletApproach(Reference,185.f,true).Rotator().Yaw))<=15.f &&
   FMath::Abs(FloorBase(Reference.GetLocation().Z)-FloorBase(GetActorLocation().Z))<1.f;
 }
 bRetryInsertion=!bSupportingPallet && !bPalletReleased && IsValid(TargetPallet) &&
  (From==EWarehouseAIState::CorrectFork ||
   From==EWarehouseAIState::InsertFork || From==EWarehouseAIState::VerifyInsertion || (AlignmentRetry && !RaisedRackAlignment));
 const bool BlockedPickupEntry=bRetryInsertion && Reason.StartsWith(TEXT("OBSTACLE"));
 if (BlockedPickupEntry || RaisedRackAlignment) BlockedPickupFaces|=1u<<PickupEntryQuarterTurns;
 const bool FailedDeliveryRoute=From==EWarehouseAIState::PlanDelivery && Reason==TEXT("OBSTACLE / NO DELIVERY ROUTE");
 const bool FailedPickupRoute=From==EWarehouseAIState::PlanPickup && Reason==TEXT("OBSTACLE / NO PICKUP ROUTE");
 const bool FloorAlignmentRetry=From==EWarehouseAIState::AlignUnload && Reason==TEXT("FLOOR LOAD ALIGNMENT OUTSIDE SLOT");
 const bool ObservedPickupBlocked=SensorMode==EWarehouseSensorMode::Autonomous && !bSupportingPallet && IsValid(TargetPallet) &&
  ((From==EWarehouseAIState::NavigatePickup && (Reason==TEXT("OBSTACLE ON ROUTE") ||
    Reason==TEXT("OBSTACLE / NO CLEAR ROUTE TO OBSERVED PALLET"))) || FailedPickupRoute);
 if (ObservedPickupBlocked && !PickupDepartureBlocked)
 {
  // Sensor route updates have their own bounded budget. They must not spend
  // the retries reserved for actual contact and fork insertion recovery.
  if (ObservedRouteReplans==0 || FVector::Dist2D(GetActorLocation(),ObservedRouteProgress)>=100.f)
  { ObservedRouteReplans=0;ObservedRouteProgress=GetActorLocation(); }
  if (ObservedRouteReplans>=3)
  {
   UE_LOG(LogTemp,Warning,TEXT("AGV_OBSERVED_REPLAN_LIMIT %s observed=%d mechanical=%d progress_cm=%.2f"),
    *VehicleName,ObservedRouteReplans,RecoveryAttempts,FVector::Dist2D(GetActorLocation(),ObservedRouteProgress));
   RecoveryFault(TEXT("OBSERVED PICKUP REPLAN LIMIT - NO PHYSICAL PROGRESS"),TEXT("관측한 장애물로 경로를 3회 다시 계획했지만 충분히 이동하지 못했습니다. 접근 공간을 확인해 주세요."));
   return false;
  }
  // A newly observed future obstacle is not proof that the current truck is
  // physically jammed. Reuse the existing bounded planner before reversing
  // blindly towards the source. A catalog/envelope-only start overlap gets at
  // most 60cm of exact own-part checks from this fixed starting position.
  RecoveryStart=GetActorLocation();
  bObservedPickupEscape=bHasRecognizedTargetPose && FVector::Dist2D(RecoveryStart,TaskSourcePose().GetLocation())<=260.f;
  const bool CurrentFaceClear=!FailedPickupRoute && RackApproachClear(TaskSourcePose(),true);
  if (!FailedPickupRoute && !CurrentFaceClear) BlockedPickupFaces|=1u<<PickupEntryQuarterTurns;
  const bool Found=CurrentFaceClear ? PlanPickupTravelTo(PalletApproach(TaskSourcePose(),PickupApproachDistanceCm,true),true) : PlanPickupApproach();
  if (Found)
  {
   ++RecoveryCount;++ObservedRouteReplans;
   UE_LOG(LogTemp,Log,TEXT("AGV_OBSERVED_REPLAN %s observed=%d/3 mechanical=%d/3 insertion=%d/3 progress_cm=%.2f"),
    *VehicleName,ObservedRouteReplans,RecoveryAttempts,ForkInsertionRetries,FVector::Dist2D(GetActorLocation(),ObservedRouteProgress));
   ProgressLocation=GetActorLocation();StalledSeconds=0;WaitSeconds=0;
   TransitionAI(EWarehouseAIState::NavigatePickup,TEXT("OBSERVED PICKUP OBSTACLE - REPLAN BEFORE WITHDRAWAL"));
   bRouteStarted=true;
   return true;
  }
  bObservedPickupEscape=false;
 }
 if (RecoveryAttempts>=3 || (bRetryInsertion && ForkInsertionRetries>=3))
 { RecoveryFault(TEXT("RECOVERY LIMIT - CHECK PALLET / CLEAR SPACE"),FloorAlignmentRetry ?
   TEXT("하역 칸에 화물을 맞추지 못했습니다. 하역 칸 주변 공간과 팔레트 방향을 확인해 주세요.") :
   TEXT("복구를 3회 시도했지만 이동·포크 삽입에 실패했습니다.")); return false; }
 if ((FailedDeliveryRoute || (FailedPickupRoute && IsValid(TargetPallet) && !ObservedPickupBlocked)) &&
     PlanRecoveryDetour(PalletApproach(FailedPickupRoute ? TaskSourcePose() : ActiveJob.Destination,220,FailedPickupRoute)))
 {
  ++RecoveryCount; ++RecoveryAttempts;
  ProgressLocation=GetActorLocation();StalledSeconds=0;WaitSeconds=0;
  TransitionAI(FailedPickupRoute ? EWarehouseAIState::NavigatePickup : EWarehouseAIState::NavigateDelivery,
   FailedPickupRoute ? TEXT("CLEARANCE ROUTE FOUND - RESUME PICKUP") : TEXT("CLEARANCE ROUTE FOUND - RESUME DELIVERY"));
  bRouteStarted=true;
  return true;
 }
 bRecoveryNeedsRoute=true;
 bFloorAlignmentRecovery=FloorAlignmentRetry;
 RecoveryResume=From;
 if (bRetryInsertion)
 {
  ++ForkInsertionRetries;
  RecoveryResume=BlockedPickupEntry ? EWarehouseAIState::PlanPickup : EWarehouseAIState::DetectPallet;
  bRecoveryNeedsRoute=false;
 }
 else switch (From)
 {
 case EWarehouseAIState::PlanPickup:
 case EWarehouseAIState::NavigatePickup:
 case EWarehouseAIState::AlignVehicle:
  if (!IsValid(TargetPallet)) { FaultAI(TEXT("TARGET LOST")); return false; }
  RecoveryResume=EWarehouseAIState::PlanPickup; bRecoveryNeedsRoute=false; break;
 case EWarehouseAIState::DepartPickup:
  // Empty tines leaving a load that could not be lifted: finish backing out, then lower and hand the job back.
  if (bAbandonPickup) { RecoveryResume=EWarehouseAIState::TravelHeight; bRecoveryNeedsRoute=false; break; }
  [[fallthrough]];
 case EWarehouseAIState::PlanDelivery:
 case EWarehouseAIState::NavigateDelivery:
 case EWarehouseAIState::AlignUnload:
  RecoveryGoal=PalletApproach(ActiveJob.Destination,220);
  RecoveryResume=EWarehouseAIState::NavigateDelivery; break;
 case EWarehouseAIState::PlanCharge:
 case EWarehouseAIState::NavigateCharge:
 case EWarehouseAIState::DockCharge:
  RecoveryGoal=ChargeExitPose; RecoveryResume=EWarehouseAIState::NavigateCharge; break;
 case EWarehouseAIState::PlanParking:
 case EWarehouseAIState::NavigateParking:
 case EWarehouseAIState::AlignParking:
  RecoveryGoal=IdlePose;RecoveryResume=EWarehouseAIState::NavigateParking;break;
 case EWarehouseAIState::ElevatorApproach:
 case EWarehouseAIState::ElevatorCall:
  if (!BeforeBoarding) { FaultAI(TEXT("ELEVATOR APPROACH NO LONGER VALID")); return false; }
  RecoveryGoal=ElevatorQueuePose.IsSet() ? ElevatorQueuePose.GetValue() : Elevator->WaitingPose(TransferFromFloor);
  RecoveryResume=EWarehouseAIState::ElevatorApproach; break;
 case EWarehouseAIState::WithdrawFork:
  RecoveryResume=EWarehouseAIState::VerifyUnload; bRecoveryNeedsRoute=false; break;
 case EWarehouseAIState::LeaveCharger:
  RecoveryResume=EWarehouseAIState::LeaveCharger; bRecoveryNeedsRoute=false; break;
 default:
  RecoveryFault(TEXT("CONTACT RECOVERY NEEDS OPERATOR"),TEXT("현재 작업 단계에서 자동으로 접촉을 해제할 수 없습니다.")); return false;
 }
 bool ChargerForwardRecovery=false;
 if (FailedPickupRoute && !bSupportingPallet && IsValid(ChargingStation) && ChargingStation->AssignedVehicle==this)
 {
  const FVector Local=ChargingStation->GetActorTransform().InverseTransformPosition(GetActorLocation());
  if (Local.X>=0 && Local.X<=250 && FMath::Abs(Local.Y)<=10 && FMath::Abs(Local.Z)<=5 &&
      FVector::DotProduct(GetActorForwardVector(),ChargingStation->GetActorForwardVector())>=FMath::Cos(FMath::DegreesToRadians(5.f)))
  {
   const FTransform Forward(FRotator(0,GetActorRotation().Yaw,0),GetActorLocation()+GetActorForwardVector().GetSafeNormal2D()*150.f);
   TArray<FWarehouseRoutePoint> Path;float Cost;
   TGuardValue<bool> Planning(bPlanningRoute,true);
   if (!ConnectPoses(GetActorTransform(),Forward,Path,Cost) || Path.IsEmpty() ||
       Path.ContainsByPredicate([](const FWarehouseRoutePoint& P){return P.bReverse || P.bPivot;}) ||
       (FleetCoordinator && !FleetCoordinator->Permit(this,&Forward)))
   { RecoveryFault(TEXT("NO SAFE CHARGER DEPARTURE - OPERATOR REQUIRED"),TEXT("충전기 앞에서 안전한 출차 경로를 확보하지 못했습니다."));return false; }
   ChargerForwardRecovery=true;
   UE_LOG(LogTemp,Log,TEXT("AGV_CHARGER_DEPARTURE_RECOVERY %s from=%s to=%s"),*VehicleName,*GetActorLocation().ToString(),*Forward.GetLocation().ToString());
  }
 }
 // A clear vehicle with an unreachable destination is not physically jammed.
 // Blindly reversing cannot fix a blocked rack face or a disconnected aisle.
 if ((FailedPickupRoute || FailedDeliveryRoute) && !ChargerForwardRecovery && NavigationClear(GetActorTransform()))
 {
  TGuardValue<bool> Planning(bPlanningRoute,true);
  const FTransform Goal=PalletApproach(FailedPickupRoute ? TaskSourcePose() : ActiveJob.Destination,
   FailedPickupRoute ? PickupApproachDistanceCm : 220.f,FailedPickupRoute);
  // A clear candidate on another face can still fail to connect. Report the
  // disconnected approach instead of blaming the pillar at the default face.
  const bool GoalClear=(FailedPickupRoute && bPickupHadClearApproach) || NavigationClear(Goal);
  const FString Detail=GoalClear ? TEXT("현재 배치에서 연결 가능한 경로를 찾지 못했습니다. 통로 폭과 랙 배치를 확인한 뒤 E로 재시도하세요.") :
   FString(TEXT("팔레트 접근 공간이 막혀 있습니다. "))+NavigationBlockDetail+TEXT(". 랙 앞 작업 공간과 팔레트 방향을 확인한 뒤 E로 재시도하세요.");
  if (!GoalClear) UE_LOG(LogTemp,Warning,TEXT("AGV_PICKUP_GOAL_BLOCKED %s goal=%s blocker=%s"),
   *VehicleName,*Goal.ToString(),*NavigationBlockDetail);
  RecoveryFault(GoalClear ? TEXT("NO CONNECTED ROUTE AFTER LAYOUT CHANGE") : TEXT("PALLET APPROACH SPACE BLOCKED"),
   *Detail);
  return false;
 }
 ++RecoveryCount; ++RecoveryAttempts;
 StalledSeconds=0;
 RecoveryStart=GetActorLocation();
 // A missing delivery route after rack withdrawal is not an inward contact.
 // Keep clearing the source rack instead of undoing the last reverse into it.
 RecoveryDirection=bRetryInsertion || RaisedRackAlignment || From==EWarehouseAIState::WithdrawFork || FailedDeliveryRoute ||
  FloorAlignmentRetry || PickupDepartureBlocked ? -1.f : -LastDriveDirection;
 if (ChargerForwardRecovery) RecoveryDirection=1.f;
 RecoveryDistance=PickupDepartureBlocked ? 120.f : bSupportingPallet ? 150.f : 200.f;
 // "Away from where it was driving" is not always away from what stopped it: a vehicle reversing past a pallet with its forks
 // beside it pushed that pallet round while backing off forward (2026-10-31). Take the way that is actually free of what was sensed.
 if (SensorMode==EWarehouseSensorMode::Autonomous && !bRetryInsertion && !RaisedRackAlignment && !ChargerForwardRecovery && !FloorAlignmentRetry && From!=EWarehouseAIState::WithdrawFork)
 {
  const FBox Body=NavigationEnvelope();
  const TArray<AActor*> Loads=GetPhysicalLoads();
  auto WayFree=[&](float Direction)
  {
   for (float Along : {RecoveryDistance*.25f,RecoveryDistance*.5f,RecoveryDistance*.75f,RecoveryDistance})
   {
    FTransform Pose=GetActorTransform();
    Pose.AddToTranslation(GetActorForwardVector().GetSafeNormal2D()*Direction*Along);
    if (!PerceivedBoxClear(Pose,Body,Loads)) return false;
    if (FleetCoordinator)
    {
     const FBox World=Body.TransformBy(Pose.ToMatrixWithScale());
     for (const auto& Pair : FleetCoordinator->SeenObstacles)
      if (Pair.Key.IsValid() && GetWorld()->GetTimeSeconds()-Pair.Value.Seen<=90.f &&
          !Loads.Contains(Pair.Key.Get()) && Pair.Value.Bounds.Intersect(World)) return false;
    }
   }
   return true;
  };
  if (!WayFree(RecoveryDirection))
  {
   bool bSwap=WayFree(-RecoveryDirection);
   if (!bSwap)
   {
    // An envelope can overlap on both sides. Sweep the actual moving parts
    // against the measured points and check the candidate's published structure.
    TArray<UStaticMeshComponent*> Parts;
    GetComponents(Parts);
    for (AActor* Load : Loads)
    {
     TArray<UStaticMeshComponent*> LoadParts;
     Load->GetComponents(LoadParts);
     Parts.Append(LoadParts);
    }
    auto CanSeparate=[&](float Direction)
    {
     const FVector Delta=GetActorForwardVector().GetSafeNormal2D()*Direction*40.f;
     FTransform Pose=GetActorTransform();Pose.AddToTranslation(Delta);
     if (!PhysicalPoseClear(Pose,true) || (FleetCoordinator && !FleetCoordinator->PlanningClear(this,Body.TransformBy(Pose.ToMatrixWithScale())))) return false;
     for (auto* Part : Parts)
      if (WarehousePhysics::IsPhysicalContact(Part) && !PerceivedMotionClear(Part,Delta,Loads,Direction<0)) return false;
     return true;
    };
    bSwap=!CanSeparate(RecoveryDirection) && CanSeparate(-RecoveryDirection);
   }
   if (bSwap)
   {
    UE_LOG(LogTemp,Log,TEXT("AGV_RECOVERY_DIRECTION_SWAPPED %s to %.0f"),*VehicleName,-RecoveryDirection);
    RecoveryDirection=-RecoveryDirection;
   }
  }
 }
 if (bRetryInsertion)
 {
  // Leave enough steering distance for a new alignment after real contact drift.
  const FVector ClearPose=PalletApproach(SensorMode==EWarehouseSensorMode::Autonomous ? ObservedPallet : TargetPallet->GetActorTransform(),320,true).GetLocation();
  RecoveryDistance=FMath::Clamp(FVector::DotProduct(GetActorLocation()-ClearPose,GetActorForwardVector())+10.f,0.f,300.f);
  // Do not back an already-clear pallet out of its configured sensor range.
  const FVector Offset=(SensorMode==EWarehouseSensorMode::Autonomous ? ObservedPallet.GetLocation() : TargetPallet->GetActorLocation())-GetActorLocation();
  const float Along=FVector::DotProduct(Offset,GetActorForwardVector().GetSafeNormal2D());
  const float SideSquared=FMath::Max(0.f,float(Offset.SizeSquared())-Along*Along);
  const float SensorRadius=FMath::Max(0.f,PalletDetectionRangeCm-20.f);
  const float RemainingSquared=SensorRadius*SensorRadius-SideSquared;
  const float VisibleRetreat=RemainingSquared>0 ? FMath::Max(0.f,FMath::Sqrt(RemainingSquared)-Along) : 0.f;
  RecoveryDistance=FMath::Min(RecoveryDistance,VisibleRetreat);
 }
 if (SensorMode==EWarehouseSensorMode::Autonomous && !bRetryInsertion && !RaisedRackAlignment &&
     !ChargerForwardRecovery && !bPalletReleased && From!=EWarehouseAIState::WithdrawFork && !Reason.Contains(TEXT("CONTACT")))
 {
  const FTransform Start(FRotator(0,GetActorRotation().Yaw,0),GetActorLocation());
  const FVector Away=Start.GetUnitAxis(EAxis::X)*RecoveryDirection;
  const FBox Envelope=NavigationEnvelope();
  float Free=0.f;
  while (Free<RecoveryDistance)
  {
   const float Next=FMath::Min(RecoveryDistance,Free+10.f);
   FTransform Pose=Start;Pose.AddToTranslation(Away*Next);
   const bool Clear=FloorAlignmentRetry || PickupDepartureBlocked ? PhysicalPoseClear(Pose,true) :
    NavigationClear(Pose) || PhysicalPoseClear(Pose,true);
   if (!Clear ||
       (FleetCoordinator && !FleetCoordinator->PlanningClear(this,Envelope.TransformBy(Pose.ToMatrixWithScale())))) break;
   Free=Next;
  }
  if (Free<RecoveryDistance)
  {
   UE_LOG(LogTemp,Log,TEXT("AGV_RECOVERY_RETREAT_CAPPED %s %.0f -> %.0f cm"),*VehicleName,RecoveryDistance,Free);
   RecoveryDistance=Free;
  }
  if (RecoveryDistance<=0.f)
  {
   RecoveryFault(TEXT("NO SAFE RECOVERY START - OPERATOR REQUIRED"),TEXT("후퇴를 시작할 공간이 확보되지 않았습니다. 차량 주변과 바닥을 확인해 주세요."));
   return false;
  }
 }
 if (PickupDepartureBlocked)
  UE_LOG(LogTemp,Log,TEXT("AGV_PICKUP_DEPARTURE_WITHDRAW %s direction=%.0f distance=%.0f"),*VehicleName,RecoveryDirection,RecoveryDistance);
 if (BeforeBoarding)
  UE_LOG(LogTemp,Log,TEXT("AGV_ELEVATOR_PREBOARD_RECOVERY %s floor=%d wait=%.1f distance=%.0f reason=%s"),
   *VehicleName,TransferFromFloor+1,WaitSeconds,RecoveryDistance,*Reason);
 TransitionAI(bRetryInsertion ? EWarehouseAIState::RecoverLower : EWarehouseAIState::RecoverWithdraw,
  FString::Printf(TEXT("RECOVERY %d/3: %s - WITHDRAW / REALIGN"),RecoveryAttempts,*Reason));
 ReportJob(TEXT("RECOVERY"),Reason);
 return true;
}

bool AWarehouseForklift::PlanRecoveryDetour(const FTransform& Goal)
{
 TGuardValue<bool> CurrentRackWaypoints(bUseCurrentRackWaypoints,true);
 // Reuse the swept pose graph; temporary side lanes do not change saved anchors.
 const TArray<FTransform> SavedAnchors=NavigationAnchors;
 const FTransform From=GetActorTransform();
 const FVector Delta=Goal.GetLocation()-From.GetLocation();
 const FVector Across=FVector::CrossProduct(FVector::UpVector,Delta.GetSafeNormal2D());
 const float Distance=Delta.Size2D();
 TArray<FTransform> Candidates;
 if (bTrafficEscape || bObservedPickupEscape)
  for (float DistanceCm : {-120.f,-60.f,60.f,120.f})
   Candidates.Add(FTransform(From.GetRotation(),From.GetLocation()+From.GetUnitAxis(EAxis::X)*DistanceCm));
 // ponytail: two local side lanes; this is bounded recovery, not a global free-space planner.
 if (Distance>150.f) for (float Side : {-160.f,160.f,-220.f,220.f,-330.f,330.f})
 {
  if (Distance>350.f && FMath::Abs(Side)<200.f) continue;
  const float Fraction=FMath::Clamp(300.f/Distance,.25f,.4f);
  Candidates.Add(FTransform(FRotator(0,From.Rotator().Yaw,0),From.GetLocation()+Delta*Fraction+Across*Side));
  Candidates.Add(FTransform(FRotator(0,Goal.Rotator().Yaw,0),From.GetLocation()+Delta*(1.f-Fraction)+Across*Side));
 }
 // Finish a loaded standby pose by reversing from its front when nearby racks
 // leave no swept turning space at the goal. The normal graph checks clearance.
 if (bSupportingPallet && !bTrafficEscape && FMath::Abs(Goal.GetLocation().Z-From.GetLocation().Z)<=1.f)
 {
  const FVector Lead=Goal.GetLocation()+Goal.GetUnitAxis(EAxis::X)*180.f;
  Candidates.Add(FTransform(Goal.GetRotation(),Lead));
  // Reach that lead from either side without requiring a pivot in the slot.
  for (float Side : {-350.f,350.f})
   Candidates.Add(FTransform(Goal.GetRotation(),Lead+Goal.GetUnitAxis(EAxis::Y)*Side));
 }
 Candidates.Append(SavedAnchors);
 NavigationAnchors=MoveTemp(Candidates);
 const bool Found=PlanAutonomousRoute(Goal);
 NavigationAnchors=SavedAnchors;
 if (Found)
 {
  // The new swept plan supersedes the blocked preview from the old pose.
  bRouteObstacleClear=true;
  ++DetourCount; ReportJob(TEXT("REPLANNED"),TEXT("SWEPT LOCAL / EXISTING LANE ROUTE"));
 }
 return Found;
}

void AWarehouseForklift::AdvanceRecovery(float Dt)
{
 if (AIState==EWarehouseAIState::RecoverLower)
 {
  // Retry the last actual model observation; a hidden pallet may have moved.
  const float SourceZ=SensorMode==EWarehouseSensorMode::Autonomous ? ObservedPallet.GetLocation().Z : TargetPallet->GetActorLocation().Z;
  const float Height=FMath::Max(0.f,float(SourceZ-GetActorLocation().Z));
  if (MoveLift(Height) && FMath::Abs(LiftOffset-Height)<.5f &&
      FMath::Abs(CarriageBody->GetPhysicsLinearVelocity().Z)<1.f)
  {
   RecoveryStart=GetActorLocation();
   TransitionAI(EWarehouseAIState::RecoverWithdraw,TEXT("LOWERED - WITHDRAW JAMMED FORKS"));
  }
  else if (AIElapsed>8.f) RecoveryFault(TEXT("RECOVERY LOWER BLOCKED - OPERATOR REQUIRED"),TEXT("포크가 걸려 내려가지 않습니다."));
  return;
 }
 if (AIState==EWarehouseAIState::RecoverWithdraw)
 {
  // Wait for finite braking before reversing. Native contacts decide actual travel.
  if (AIElapsed<.5f || (AIElapsed<2.f && FMath::Abs(CurrentSpeedCm)>5.f)) return;
  const float Travel=FVector::DotProduct(GetActorLocation()-RecoveryStart,GetActorForwardVector())*RecoveryDirection;
  const float Remaining=RecoveryDistance-Travel;
  if (Remaining>1.f && AIElapsed<14.f)
  {
   const FVector Forward=GetActorForwardVector().GetSafeNormal2D();
   FHitResult Ground;
   const FVector Preview=GetActorLocation()+Forward*RecoveryDirection*35.f*Dt;
   FCollisionQueryParams Params(SCENE_QUERY_STAT(RecoveryFloor),false,this);
   const bool Supported=SensorMode==EWarehouseSensorMode::Autonomous ? PerceivedFloorSupport(Preview) :
    GetWorld()->LineTraceSingleByChannel(Ground,Preview+FVector(0,0,3),Preview-FVector(0,0,5),ECC_Visibility,Params) && Ground.ImpactNormal.Z>.98f;
   if (!Supported)
   { RecoveryFault(TEXT("RECOVERY FLOOR UNSUPPORTED"),TEXT("탈출 방향에 안전한 바닥이 없습니다.")); return; }
   if (CommandDrive(RecoveryDirection*FMath::Min(35.f,Remaining*2.f),0,Dt) && Status.StartsWith(TEXT("RECOVERY BLOCKED:")))
    SetStatus(TEXT("RECOVERY - LOW SPEED WITHDRAWAL"));
   return;
  }
  BrakeDrive();
  if (FMath::Abs(CurrentSpeedCm)>1.f && AIElapsed<16.f) return;
  if (Remaining>1.f && (bRetryInsertion || !NavigationClear(FTransform(FRotator(0,GetActorRotation().Yaw,0),GetActorLocation()))))
  { RecoveryFault(TEXT("RECOVERY WITHDRAW BLOCKED - OPERATOR REQUIRED"),TEXT("주변 물체에 막혀 포크를 빼거나 후진할 수 없습니다.")); return; }
  TransitionAI(EWarehouseAIState::RecoverReplan,TEXT("WITHDRAW COMPLETE - RESENSE / REPLAN"));
  return;
 }
 if (AIState==EWarehouseAIState::RecoverReplan)
 {
  if (bFloorTransfer && RecoveryResume==EWarehouseAIState::ElevatorApproach && IsValid(Elevator) && !ElevatorQueuePose.IsSet() &&
      IsValid(Elevator->ReservedVehicle) && Elevator->ReservedVehicle!=this)
  {
   WaitSeconds=0;
   TransitionAI(EWarehouseAIState::ElevatorCall,TEXT("ELEVATOR IN USE - KEEP LANDING CLEAR"));
   return;
  }
  if (bRetryInsertion)
  {
   if (RecoveryResume==EWarehouseAIState::PlanPickup && FMath::Abs(LiftOffset)>.5f)
   {
    MoveLift(0.f);
    if (AIElapsed>25.f) RecoveryFault(TEXT("RECOVERY LOWER BLOCKED - OPERATOR REQUIRED"),TEXT("다른 방향으로 접근하기 전에 포크를 주행 높이로 내릴 수 없습니다."));
    return;
   }
   // Read the pallet again, including configured perception errors. Never move
   // the pallet or waive engagement checks to manufacture a successful retry.
   TransitionAI(RecoveryResume,TEXT("RETRY - DETECT CURRENT PALLET POSE"));
  }
  else if (!bRecoveryNeedsRoute) TransitionAI(RecoveryResume,TEXT("RESUME AFTER CONTACT WITHDRAWAL"));
  else if (PlanRecoveryDetour(bFloorAlignmentRecovery ? FloorDockPose(155.f) : RecoveryGoal))
  {
   if (RecoveryResume==EWarehouseAIState::ElevatorApproach) WaitSeconds=0;
   TransitionAI(RecoveryResume,TEXT("DETOUR FOUND - RESUME WORK ORDER"));
   bRouteStarted=true;
  }
  else RecoveryFault(TEXT("NO SAFE DETOUR - CLEAR SPACE / OPERATOR REQUIRED"),TEXT("안전하게 이동할 우회 경로를 찾지 못했습니다."));
  ProgressLocation=GetActorLocation(); StalledSeconds=0;
 }
}

void AWarehouseForklift::CheckDriveProgress(float Dt)
{
 if (ObservedRouteReplans>0 && FVector::Dist2D(GetActorLocation(),ObservedRouteProgress)>=100.f)
 { ObservedRouteReplans=0;ObservedRouteProgress=GetActorLocation(); }
 if (IsRecovering() || AIState==EWarehouseAIState::WaitingObstacle || FMath::Abs(DesiredDriveSpeed)<.5f)
 { StalledSeconds=0; ProgressLocation=GetActorLocation(); return; }
 if (FVector::Dist2D(GetActorLocation(),ProgressLocation)>=1.f)
 {
  ProgressLocation=GetActorLocation(); StalledSeconds=0;
 }
 else
 {
  StalledSeconds+=Dt;
  if (StalledSeconds>=2.5f) BeginRecovery(AIState,TEXT("DRIVE COMMANDED BUT NO PHYSICAL PROGRESS"));
 }
}
