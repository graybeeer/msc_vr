#include "WarehouseForklift.h"
#include "WarehousePerformance.h"
#include "WarehousePhysics.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

void AWarehouseForklift::ConfigureWheelCollision(UStaticMesh* Mesh)
{
#if WITH_EDITOR
 if (!Mesh || !Mesh->GetBodySetup()) return;
 auto* Setup=Mesh->GetBodySetup();
 const FBox Box=Mesh->GetBoundingBox();
 const FVector Center=Box.GetCenter(),Half=Box.GetExtent();
 FKConvexElem Cylinder;
 // Coarse facets make a heavy tyre roll in 3 cm jumps at creep speed.
 // 128 sides reduce radial error to about 0.05 mm at this wheel's radius.
 constexpr int32 Sides=128;
 for (int32 Side : {-1,1}) for (int32 I=0; I<Sides; ++I)
 {
  const double Angle=I*2.*PI/Sides;
  Cylinder.VertexData.Add(Center+FVector(Half.X*FMath::Cos(Angle),Side*Half.Y,Half.Z*FMath::Sin(Angle)));
 }
 Cylinder.UpdateElemBox(); Setup->AggGeom.EmptyElements(); Setup->AggGeom.ConvexElems.Add(Cylinder);
 Setup->CollisionTraceFlag=CTF_UseSimpleAndComplex;
 Setup->InvalidatePhysicsData(); Setup->CreatePhysicsMeshes(); Mesh->MarkPackageDirty();
#endif
}

void AWarehouseForklift::InitializePhysicalRig()
{
 TArray<UStaticMeshComponent*> Parts; GetComponents(Parts);
 for (auto* Part : Parts)
 {
  if (Part->GetName()==TEXT("Body")) ChassisBody=Part;
  if (Part->GetName()==TEXT("DriveSteer")) SteeringBody=Part;
  if (Part->GetName()==TEXT("Carriage")) CarriageBody=Part;
 }
 if (!ChassisBody || !SteeringBody || !CarriageBody || !LiftStage || Wheels.Num()!=3)
 { SetMechanicalFailure(); return; }
 USceneComponent* PreviousRoot=RootComponent;
 ChassisBody->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
 SetRootComponent(ChassisBody);
 PreviousRoot->AttachToComponent(ChassisBody,FAttachmentTransformRules::KeepWorldTransform);
 CarriageBody->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
 SteeringBody->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
 LiftStage->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
 for (UStaticMeshComponent* Wheel : Wheels) Wheel->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);

 for (auto* Part : Parts)
 {
  if (!WarehousePhysics::IsPhysicalContact(Part)) continue;
  WarehousePhysics::ConfigureContact(Part,Part->GetName().Contains(TEXT("Wheel")) ? EWarehouseSurface::Rubber : EWarehouseSurface::Steel);
  float Mass=0;
  const FString Name=Part->GetName();
  if (Part==ChassisBody) Mass=790;
  else if (Part==CarriageBody || Part==LiftStage) Mass=30;
  else if (Name==TEXT("DriveSteer")) Mass=40;
  else if (Name==TEXT("ForkL") || Name==TEXT("ForkR")) Mass=25;
  else if (Name==TEXT("LiftRam") || Name==TEXT("LiftPulley")) Mass=10;
  else if (Name==TEXT("DriveWheel")) Mass=20;
  else if (Name.Contains(TEXT("LoadWheel"))) Mass=10;
  if (Mass>0) Part->SetMassOverrideInKg(NAME_None,Mass*FMath::Max(1.f,VehicleMassKg)/1000.f);
 }
 ChassisBody->SetCollisionObjectType(ECC_Vehicle);
 ChassisBody->SetSimulatePhysics(true);
 SteeringBody->SetSimulatePhysics(true);
 CarriageBody->SetSimulatePhysics(true); LiftStage->SetSimulatePhysics(true);
 for (UStaticMeshComponent* Wheel : Wheels) Wheel->SetSimulatePhysics(true);

 // Fixed equipment is welded, while lift and axle joints remain separate bodies.
 for (auto* Part : Parts)
 {
  if (Part==ChassisBody || Part==SteeringBody || Part==CarriageBody || Part==LiftStage || Wheels.Contains(Part) || !WarehousePhysics::IsPhysicalContact(Part)) continue;
  UStaticMeshComponent* Parent=ChassisBody;
  if (Part->GetName().StartsWith(TEXT("Fork"))) Parent=CarriageBody;
  else if (Part->GetName()==TEXT("LiftRam") || Part->GetName()==TEXT("LiftPulley")) Parent=LiftStage;
  Part->AttachToComponent(Parent,FAttachmentTransformRules(EAttachmentRule::KeepWorld,true));
 }
 Carriage->AttachToComponent(CarriageBody,FAttachmentTransformRules::KeepWorldTransform);
 // One mass ledger: 790+40+80+50+20+10+10=1000kg, no duplicate payload mass.
 const float Scale=FMath::Max(1.f,VehicleMassKg)/1000.f;
 // Chaos combines each welded member's mass; overrides remain per-member, not per-cluster.
 ChassisBody->SetMassOverrideInKg(NAME_None,790.f*Scale);
 SteeringBody->SetMassOverrideInKg(NAME_None,40.f*Scale);
 CarriageBody->SetMassOverrideInKg(NAME_None,30.f*Scale);
 LiftStage->SetMassOverrideInKg(NAME_None,30.f*Scale);
 for (int32 I=0;I<Wheels.Num();++I) Wheels[I]->SetMassOverrideInKg(NAME_None,(I==0 ? 20.f : 10.f)*Scale);
 // Battery/counterweight distribution is a calibration assumption, exposed by the physics documentation.
 const FVector CurrentCOM=GetActorTransform().InverseTransformPosition(ChassisBody->GetCenterOfMass());
 ChassisBody->SetCenterOfMass(FVector(-45,0,38)-CurrentCOM);

 auto Joint=[&](const TCHAR* Name,UStaticMeshComponent* Moving,const FTransform& WorldFrame,UStaticMeshComponent* Mount=nullptr)
 {
  auto* Constraint=NewObject<UPhysicsConstraintComponent>(this,Name);
  AddInstanceComponent(Constraint); Constraint->RegisterComponent();
  Constraint->SetWorldTransform(WorldFrame);
  Constraint->SetDisableCollision(true); // Only the connected internal mounting pair.
  Constraint->SetProjectionEnabled(false);
  Constraint->ConstraintInstance.DisableMassConditioning();
  Constraint->ConstraintInstance.DisableParentDominates();
  Constraint->ConstraintInstance.SetShockPropagationParams(false,0);
  Constraint->SetLinearXLimit(LCM_Locked,0); Constraint->SetLinearYLimit(LCM_Locked,0); Constraint->SetLinearZLimit(LCM_Locked,0);
  Constraint->SetAngularTwistLimit(ACM_Locked,0); Constraint->SetAngularSwing1Limit(ACM_Locked,0); Constraint->SetAngularSwing2Limit(ACM_Locked,0);
  Constraint->SetLinearBreakable(true,50000000.f); Constraint->SetAngularBreakable(true,200000000.f);
  Constraint->SetConstrainedComponents(Mount ? Mount : ChassisBody.Get(),NAME_None,Moving,NAME_None);
  return Constraint;
 };
 const float Range=FMath::Max(0.f,FMath::Min(160.f,MaxForkHeightCm)-9.5f);
 CarriageJoint=Joint(TEXT("CarriageHydraulicJoint"),CarriageBody,Carriage->GetComponentTransform());
 CarriageJoint->SetLinearZLimit(LCM_Limited,Range*.5f);
 CarriageJoint->SetConstraintReferencePosition(EConstraintFrame::Frame1,FVector(0,0,Range*.5f));
 CarriageJoint->SetConstraintReferencePosition(EConstraintFrame::Frame2,FVector(10,0,0));
 CarriageJoint->SetLinearPositionDrive(false,false,true);
 CarriageJoint->SetLinearVelocityDrive(false,false,true);
 CarriageJoint->SetLinearDriveAccelerationMode(false);
 CarriageJoint->SetLinearDriveParams(220000.f,22000.f,FMath::Max(1.f,LiftForceNewtons)*100.f);
 CarriageJoint->SetLinearPositionTarget(FVector(0,0,Range*.5f));
 StageJoint=Joint(TEXT("InnerMastHydraulicJoint"),LiftStage,GetActorTransform());
 StageJoint->SetLinearZLimit(LCM_Limited,Range*.25f);
 StageJoint->SetConstraintReferencePosition(EConstraintFrame::Frame1,FVector(0,0,Range*.25f));
 StageJoint->SetConstraintReferencePosition(EConstraintFrame::Frame2,FVector::ZeroVector);
 StageJoint->SetLinearPositionDrive(false,false,true); StageJoint->SetLinearVelocityDrive(false,false,true);
 StageJoint->SetLinearDriveAccelerationMode(false); StageJoint->SetLinearDriveParams(120000.f,12000.f,FMath::Max(1.f,MastForceNewtons)*100.f);
 StageJoint->SetLinearPositionTarget(FVector(0,0,Range*.25f));
 // The nested guides overlap by design. Their mount permits travel but excludes internal self-contact.
 auto* InternalGuide=NewObject<UPhysicsConstraintComponent>(this,TEXT("MastCarriageMount"));
 AddInstanceComponent(InternalGuide); InternalGuide->RegisterComponent();
 InternalGuide->SetLinearXLimit(LCM_Free,0); InternalGuide->SetLinearYLimit(LCM_Free,0); InternalGuide->SetLinearZLimit(LCM_Free,0);
 InternalGuide->SetAngularTwistLimit(ACM_Free,0); InternalGuide->SetAngularSwing1Limit(ACM_Free,0); InternalGuide->SetAngularSwing2Limit(ACM_Free,0);
 InternalGuide->SetDisableCollision(true); InternalGuide->SetProjectionEnabled(false);
 InternalGuide->SetConstrainedComponents(LiftStage,NAME_None,CarriageBody,NAME_None);

 // Separate the real steering spindle from rolling. SLERP's implicit motor
 // supplies finite steering torque without damping the wheel's rolling axis.
 const FQuat SpindleFrame=FRotationMatrix::MakeFromXZ(GetActorUpVector(),GetActorForwardVector()).ToQuat();
 SteeringJoint=Joint(TEXT("SteeringSpindleJoint"),SteeringBody,FTransform(SpindleFrame,Wheels[0]->GetComponentLocation()));
 SteeringJoint->SetAngularTwistLimit(ACM_Limited,90);
 SteeringJoint->SetAngularSwing1Limit(ACM_Limited,.1f);
 SteeringJoint->SetAngularSwing2Limit(ACM_Limited,.1f);
 SteeringJoint->SetAngularDriveMode(EAngularDriveMode::SLERP);
 SteeringJoint->SetOrientationDriveSLERP(true); SteeringJoint->SetAngularVelocityDriveSLERP(true);
 SteeringJoint->SetAngularDriveAccelerationMode(false);
 SteeringJoint->SetAngularDriveParams(20000000.f,2000000.f,5000000.f);
 auto* WheelHousingExclusion=Joint(TEXT("DriveWheelChassisMount"),Wheels[0],Wheels[0]->GetComponentTransform());
 WheelHousingExclusion->SetLinearXLimit(LCM_Free,0); WheelHousingExclusion->SetLinearYLimit(LCM_Free,0); WheelHousingExclusion->SetLinearZLimit(LCM_Free,0);
 WheelHousingExclusion->SetAngularTwistLimit(ACM_Free,0); WheelHousingExclusion->SetAngularSwing1Limit(ACM_Free,0); WheelHousingExclusion->SetAngularSwing2Limit(ACM_Free,0);

 for (int32 I=0;I<Wheels.Num();++I)
 {
  const FQuat Axle=FRotationMatrix::MakeFromXZ(GetActorRightVector(),GetActorUpVector()).ToQuat();
  auto* Constraint=Joint(*FString::Printf(TEXT("PhysicalAxle_%d"),I),Wheels[I],FTransform(Axle,Wheels[I]->GetComponentLocation()),I==0 ? SteeringBody.Get() : nullptr);
  Constraint->SetAngularTwistLimit(ACM_Free,0);
  if (I==0)
  {
   Constraint->SetAngularDriveMode(EAngularDriveMode::TwistAndSwing);
   Constraint->SetAngularDriveAccelerationMode(false);
   Constraint->SetAngularVelocityTarget(FVector::ZeroVector);
  }
  WheelJoints.Add(Constraint);
  if (I>0)
  {
   // The replacement mesh's lowered fork heels overlap its original load rollers.
   // Exclude this internal guide pair only, as for the nested mast guides above.
   // No drive or attachment is added; both bodies still collide with external loads.
   auto* Clearance=Joint(*FString::Printf(TEXT("ForkRollerClearance_%d"),I),Wheels[I],Wheels[I]->GetComponentTransform(),CarriageBody);
   Clearance->SetLinearXLimit(LCM_Free,0); Clearance->SetLinearYLimit(LCM_Free,0); Clearance->SetLinearZLimit(LCM_Free,0);
   Clearance->SetAngularTwistLimit(ACM_Free,0); Clearance->SetAngularSwing1Limit(ACM_Free,0); Clearance->SetAngularSwing2Limit(ACM_Free,0);
  }
 }
 DesiredLift=LiftMotorTarget=LiftOffset;
 bPhysicsReady=true;
 CaptureRepairPose();
 UE_LOG(LogTemp,Log,TEXT("PHYSICAL_AGV_READY %s mass=%.2f kg"),*GetName(),GetPhysicalMassKg());
}

void AWarehouseForklift::CaptureRepairPose()
{
 InitialPlacement=GetActorTransform();
 RepairParts.Reset();
 TArray<USceneComponent*> Parts;GetComponents(Parts);
 for (auto* Part:Parts)
 {
  FRepairPart Saved;Saved.Component=Part;Saved.Pose=Part->GetComponentTransform();
  if (auto* Joint=Cast<UPhysicsConstraintComponent>(Part))
  {
   Saved.Frame1=Joint->ConstraintInstance.GetRefFrame(EConstraintFrame::Frame1);
   Saved.Frame2=Joint->ConstraintInstance.GetRefFrame(EConstraintFrame::Frame2);
  }
  RepairParts.Add(Saved);
 }
 // Restore parents before their children, including the welded fork geometry.
 auto Depth=[](const FRepairPart& Saved)
 { int32 N=0;for (auto* C=Saved.Component.Get();C && C->GetAttachParent();C=C->GetAttachParent()) ++N;return N; };
 RepairParts.Sort([&](const FRepairPart& A,const FRepairPart& B) { return Depth(A)<Depth(B); });
}

float AWarehouseForklift::GetPhysicalMassKg() const
{
 if (!bPhysicsReady) return VehicleMassKg;
 float Mass=ChassisBody->GetMass()+SteeringBody->GetMass()+CarriageBody->GetMass()+LiftStage->GetMass();
 for (UStaticMeshComponent* Wheel : Wheels) Mass+=Wheel->GetMass();
 return Mass;
}
void AWarehouseForklift::BrakeDrive() { DesiredDriveSpeed=0; DesiredTurnRate=0; }

bool AWarehouseForklift::CommandDrive(float Speed,float Curvature,float Dt)
{
 bRouteTurning=false;
 if (!bPhysicsReady || !FMath::IsFinite(Speed) || !FMath::IsFinite(Curvature)) { BrakeDrive(); return false; }
 // Routes specify floor-plane travel. Chassis suspension/tyre pitch must not
 // turn a normal rolling contact into a predicted downward floor collision.
 const FVector Preview=GetActorForwardVector().GetSafeNormal2D()*Speed*FMath::Max(.008f,Dt);
 if (FMath::Abs(Speed)>1.f) LastDriveDirection=FMath::Sign(Speed);
 if (!ClearToMove(Preview,false)) { BrakeDrive(); return false; }
 const float Limit=bSupportingPallet ? FMath::Min(100.f,LoadedTravelSpeedCm) : FMath::Min(180.f,EmptyTravelSpeedCm);
 DesiredDriveSpeed=FMath::Clamp(Speed,-Limit,Limit);
 DesiredTurnRate=0;
 DesiredCurvature=FMath::Clamp(Curvature,-1.f/FMath::Max(117.3f,MinimumTurningRadiusCm),1.f/FMath::Max(117.3f,MinimumTurningRadiusCm));
 return true;
}

bool AWarehouseForklift::CommandTurn(float YawRate,float Dt,float RemainingDegrees)
{
 if (!bPhysicsReady || !FMath::IsFinite(YawRate) || !ClearToMove(FVector::ZeroVector,false)) { BrakeDrive(); return false; }
 const float Limit=FMath::DegreesToRadians(bSupportingPallet ? 20.f : 30.f);
 const float Rate=FMath::Clamp(YawRate,-Limit,Limit);
 // The front load-wheel centre is the physical pivot. Check the body sweep,
 // but leave all displacement and rotation to tyre contact and the motor.
 const FVector Pivot=(Wheels[1]->GetComponentLocation()+Wheels[2]->GetComponentLocation())*.5f;
 const FQuat Rotation(FVector::UpVector,Rate*FMath::Max(.008f,Dt));
 const FVector Next=Pivot+Rotation.RotateVector(GetActorLocation()-Pivot);
 if (!RemotePoseClear(FTransform(Rotation*GetActorQuat(),Next),RemainingDegrees)) { StopFor(TEXT("OBSTACLE / TURN CLEARANCE")); return false; }
 DesiredDriveSpeed=0;
 DesiredTurnRate=Rate;
 return true;
}

void AWarehouseForklift::UpdatePhysicalRig(float Dt)
{
 CSV_SCOPED_TIMING_STAT(Warehouse,ForkliftMotors);
 if (!bPhysicsReady || Dt<=0) return;
 CurrentSpeedCm=FVector::DotProduct(ChassisBody->GetPhysicsLinearVelocity(),GetActorForwardVector());
 const FVector GuideOffset=GetActorTransform().InverseTransformPosition(Carriage->GetComponentLocation());
 LiftOffset=GuideOffset.Z;
 // The carriage guide locks both planar axes. A detached native carriage
 // must fault even when Chaos's cached IsBroken flag has not reported it.
 const bool GuideLost=GuideOffset.Size2D()>5.f;
 if (GetActorUpVector().Z<.75f || GuideLost || SteeringJoint->IsBroken() || CarriageJoint->IsBroken() || StageJoint->IsBroken() || WheelJoints.ContainsByPredicate([](UPhysicsConstraintComponent* Joint) { return Joint->IsBroken(); }))
 {
  if (!bMechanicalFailure)
  {
   if (GuideLost) UE_LOG(LogTemp,Warning,TEXT("AGV_CARRIAGE_GUIDE_LOST %s offset=%s"),*VehicleName,*GuideOffset.ToString());
   SetMechanicalFailure();
  }
 }
 if (!bPowered || bMechanicalFailure || !bEStopReleased || !bBrakeHealthy) BrakeDrive();
 const float Wheelbase=FMath::Abs((-74.f+7.f)*(215.f/282.55f));
 const bool Turning=!FMath::IsNearlyZero(DesiredTurnRate);
 const bool Manual=IsRemoteControlled();
 const bool ManualPivot=Manual && Turning;
 const bool ManualTravel=Manual && !Turning && !FMath::IsNearlyZero(RemoteForward);
 const bool ManualStraight=ManualTravel && FMath::IsNearlyZero(RemoteSteering);
 const bool ManualCentering=Manual && !Turning && !ManualTravel && FMath::IsNearlyZero(RemoteSteering);
 // From center, turn the spindle toward the requested manual pivot. If it is
 // already sideways, keep the closer side and reverse wheel roll instead.
 const bool ReversePivotWheel=ManualPivot && (SteeringAngle>PI/6.f ||
  (SteeringAngle>=-PI/6.f && DesiredTurnRate<0.f));
 const float RequestedSteering=ManualCentering ? 0.f : Turning ? (ReversePivotWheel ? PI*.5f : -PI*.5f) : -FMath::Atan(Wheelbase*DesiredCurvature);
 // Remote release centers the real spindle while the drive axle brakes.
 if (bSteeringHealthy && (ManualCentering || Turning || !FMath::IsNearlyZero(DesiredDriveSpeed)))
 {
  if (ManualTravel && !ManualStraight)
   SteeringAngle=FMath::FInterpTo(SteeringAngle,RequestedSteering,Dt,4.f);
  else
   SteeringAngle=FMath::FInterpConstantTo(SteeringAngle,RequestedSteering,Dt,
    FMath::DegreesToRadians(ManualPivot ? 720.f : (ManualCentering || ManualStraight) ? 240.f : 120.f));
 }
 auto* Drive=Wheels[0].Get();
 const FVector Axle=Drive->GetRightVector();
 const float Spin=FVector::DotProduct(Drive->GetPhysicsAngularVelocityInRadians()-ChassisBody->GetPhysicsAngularVelocityInRadians(),Axle);
 const float Radius=FMath::Max(1.f,float(Drive->GetStaticMesh()->GetBoundingBox().GetExtent().Z));
 // The tyre's forward vector spins through vertical every revolution. Its
 // axle stays perpendicular to the rolling plane and measures steering only.
 const float ActualSteering=FMath::Atan2(-FVector::DotProduct(Axle,GetActorForwardVector()),FVector::DotProduct(Axle,GetActorRightVector()));
 // A short manual A/D press must not expire during the old 0.75s steering
 // ramp. Respond faster with the existing finite 500Nm spindle motor; keep
 // real axle readiness, tyre contacts and release braking. Autonomy is unchanged.
 const float SteeringStiffness=ManualCentering ? 60000000.f : (ManualPivot || ManualStraight ? 40000000.f : 20000000.f);
 const float SteeringDamping=ManualCentering || ManualStraight ? 3000000.f : 2000000.f;
 float CurrentStiffness,CurrentDamping,CurrentLimit;
 SteeringJoint->ConstraintInstance.GetAngularDriveParams(CurrentStiffness,CurrentDamping,CurrentLimit);
 if (CurrentStiffness!=SteeringStiffness || CurrentDamping!=SteeringDamping)
  SteeringJoint->SetAngularDriveParams(SteeringStiffness,SteeringDamping,5000000.f);
 SteeringJoint->SetAngularOrientationTarget(FRotator(0,0,FMath::RadiansToDegrees(SteeringAngle)));
 if (FMath::Abs(FMath::FindDeltaAngleRadians(ActualSteering,SteeringAngle))>.01f) SteeringBody->WakeAllRigidBodies();
 const float SteeringError=FMath::Abs(FMath::FindDeltaAngleRadians(ActualSteering,RequestedSteering));
 // A loaded, braked tyre can retain about four degrees of finite spindle
 // deflection. Use the same five-degree readiness envelope for travel and
 // pivoting; a tighter travel gate can lock the brake indefinitely. The
 // spindle still corrects its error and all swept/native contacts remain.
 const float SteeringTolerance=FMath::DegreesToRadians(5.f);
 const bool TurnReady=Turning && SteeringError<SteeringTolerance && ChassisBody->GetPhysicsLinearVelocity().Size2D()<30.f;
 const bool CruiseState=!IsRemoteControlled() && (AIState==EWarehouseAIState::NavigatePickup || AIState==EWarehouseAIState::NavigateDelivery ||
  AIState==EWarehouseAIState::NavigateCharge || AIState==EWarehouseAIState::NavigateParking);
 const bool NarrowTravel=RouteClearanceCm>0.f && RouteClearanceCm<25.f && bNarrowSpeed;
 const bool NearSegmentEnd=!CruiseState || !PlannedRoute.IsValidIndex(EndpointSegment) ||
  FVector::DistSquared2D(NavigationTransform().GetLocation(),PlannedRoute[EndpointSegment].Pose.GetLocation())<=250.f*250.f;
 // Keep a moving lane-following truck rolling through normal steering changes.
 // Starting from a stop/pivot, creep, endpoint alignment, narrow passages,
 // traffic retreats and elevator travel retain the steering-ready brake.
 const float RollingSteeringLimit=FMath::DegreesToRadians(35.f);
 const bool RollingCruise=CruiseState && !NearSegmentEnd && !bFloorTransfer && !bTrafficYielding && !NarrowTravel &&
  !bEndpointDriving && !bEndpointOrienting && !bRouteTurning && FMath::Abs(DesiredDriveSpeed)>30.f &&
  CurrentSpeedCm*FMath::Sign(DesiredDriveSpeed)>5.f && FMath::Abs(ActualSteering)<=RollingSteeringLimit && SteeringError<=RollingSteeringLimit;
 // Manual travel remains independent of the autonomous steering gate.
 const bool AwaitSteering=!IsRemoteControlled() && !RollingCruise && SteeringError>SteeringTolerance;
 const bool Braking=Turning ? !TurnReady : FMath::Abs(DesiredDriveSpeed)<.01f || AwaitSteering;
 // Let the finite spindle catch up without either a full stop or full-speed
 // lateral drift. Final approach still uses the original readiness control.
 float TravelSpeed=RollingCruise && SteeringError>SteeringTolerance ?
  FMath::Sign(DesiredDriveSpeed)*FMath::Min(FMath::Abs(DesiredDriveSpeed),60.f) : DesiredDriveSpeed;
 if (ManualStraight)
 {
  const float SteerDegrees=FMath::Abs(FMath::RadiansToDegrees(ActualSteering));
  const float YawRate=FMath::Abs(ChassisBody->GetPhysicsAngularVelocityInDegrees().Z);
  const float Settled=FMath::Clamp(1.f-FMath::Max((SteerDegrees-3.f)/9.f,(YawRate-5.f)/25.f),0.f,1.f);
  const float Creep=FMath::Min(FMath::Clamp(47.f-SteerDegrees,8.f,35.f),FMath::Abs(TravelSpeed));
  TravelSpeed=FMath::Sign(TravelSpeed)*FMath::Lerp(Creep,FMath::Abs(TravelSpeed),FMath::Square(Settled));
 }
 else if (ManualTravel)
 {
  // Limit rolling yaw demand and ramp the actual speed through the same motor.
  const float Curve=FMath::Max(FMath::Abs(DesiredCurvature),FMath::Abs(FMath::Tan(FMath::Clamp(ActualSteering,-1.2f,1.2f)))/Wheelbase);
  const float TurnSpeed=FMath::Max(15.f,FMath::DegreesToRadians(40.f)/FMath::Max(Curve,.0001f));
  TravelSpeed=FMath::Clamp(TravelSpeed,-TurnSpeed,TurnSpeed);
 }
 // Do not accumulate a full-speed target while a readiness brake is engaged.
 DriveSpeedTarget=FMath::FInterpConstantTo(DriveSpeedTarget,Braking ? 0.f : TravelSpeed,Dt,FMath::Max(1.f,DriveAccelerationCm));
 // The implicit joint brake opposes rolling with finite torque each substep.
 // An explicit RPM-zero motor can reverse a locked tyre between game ticks.
 // Wheel RPM alone cannot measure tyre slip. Close the travel loop on the
 // actual chassis velocity as well, without adding a force to the chassis.
 const float SpeedCorrection=FMath::Clamp((DriveSpeedTarget-CurrentSpeedCm)*2.f,-60.f,60.f);
 const float DesiredSpin=Braking ? 0.f : (Turning ? DesiredTurnRate*Wheelbase/Radius*(ReversePivotWheel ? -1.f : 1.f) : (DriveSpeedTarget+SpeedCorrection)/(Radius*FMath::Max(.2f,FMath::Cos(SteeringAngle))));
 const float Limit=Braking ? FMath::Max(1.f,BrakeTorqueNm) : FMath::Min(FMath::Max(1.f,DriveTorqueNm),FMath::Max(1.f,DrivePowerWatts)/FMath::Max(1.f,FMath::Abs(Spin)));
 // Solve the finite axle motor each physics substep. A game-tick explicit
 // RPM torque loop could alternate wheel spin at creep/pivot speed, especially
 // when a briefly unloaded tyre still passed the ground ray test.
 WheelJoints[0]->SetAngularDriveParams(0.f,Braking ? 1800000.f : 900000.f,Limit*10000.f);
 // Joint targets use mount minus wheel, opposite to the measured wheel spin.
 WheelJoints[0]->SetAngularVelocityTarget(FVector(-DesiredSpin/(2.f*PI),0,0));
 WheelJoints[0]->SetAngularVelocityDriveTwistAndSwing(!Braking || bBrakeHealthy,false);
 if ((!Braking || bBrakeHealthy) && FMath::Abs(DesiredSpin-Spin)>.01f)
 { Drive->WakeAllRigidBodies();SteeringBody->WakeAllRigidBodies(); }
 FVector JointForce,JointTorque;
 WheelJoints[0]->GetConstraintForce(JointForce,JointTorque);
 const float TorqueNm=FMath::Clamp(float(FVector::DotProduct(JointTorque,Axle)/10000.),-Limit,Limit);
 if (FParse::Param(FCommandLine::Get(),TEXT("DriveDiagnostics")) &&
     FMath::FloorToInt(GetWorld()->GetTimeSeconds()*2.f)!=FMath::FloorToInt((GetWorld()->GetTimeSeconds()-Dt)*2.f))
  UE_LOG(LogTemp,Log,TEXT("AGV_DRIVE_DIAG %s Turn=%.3f SteerTarget=%.2f SteerActual=%.2f SpinTarget=%.3f Spin=%.3f Torque=%.2f Limit=%.2f Speed=%.2f Powered=%d Route=%d/%d Endpoint=%d Turning=%d Orienting=%d Driving=%d State=%d Lift=%.3f LiftTarget=%.3f LiftVelocity=%.3f CruiseRoll=%d SteeringGate=%d Braking=%d SteeringError=%.2f"),
   *VehicleName,DesiredTurnRate,FMath::RadiansToDegrees(SteeringAngle),FMath::RadiansToDegrees(ActualSteering),DesiredSpin,Spin,TorqueNm,Limit,CurrentSpeedCm,bPowered,RouteIndex,PlannedRoute.Num(),EndpointSegment,bRouteTurning,bEndpointOrienting,bEndpointDriving,
   int32(AIState),LiftOffset,DesiredLift,CarriageBody->GetPhysicsLinearVelocity().Z-ChassisBody->GetPhysicsLinearVelocity().Z,
   RollingCruise,AwaitSteering,Braking,FMath::RadiansToDegrees(SteeringError));
 // Bearing resistance dissipates wheel motion and applies the opposite reaction to the chassis.
 for (int32 I=0; I<Wheels.Num(); ++I)
 {
  auto* Wheel=Wheels[I].Get();
  const FVector Axis=Wheel->GetRightVector();
  const float W=FVector::DotProduct(Wheel->GetPhysicsAngularVelocityInRadians()-ChassisBody->GetPhysicsAngularVelocityInRadians(),Axis);
  // Free roller bearings are not service brakes. The former 8Nm per small
  // roller consumed substantial drive power even on an empty vehicle.
  const FVector Resistance=Axis*(-FMath::Clamp(W*.08f,-1.5f,1.5f)*10000.f);
  // Even AddTorque(0) wakes a sleeping Chaos body. Preserve natural rest;
  // every nonzero bearing torque still applies with its equal reaction.
  if (Resistance.IsZero()) continue;
  Wheel->AddTorqueInRadians(Resistance); (I==0 ? SteeringBody.Get() : ChassisBody.Get())->AddTorqueInRadians(-Resistance);
 }
 if (bPowered && !bMechanicalFailure)
 {
  LiftMotorTarget=FMath::FInterpConstantTo(LiftMotorTarget,DesiredLift,Dt,DesiredLift>LiftMotorTarget ? 11.5f : 16.f);
  const float Range=FMath::Max(0.f,FMath::Min(160.f,MaxForkHeightCm)-9.5f);
  const float LiftWeight=(CarriageBody->GetMass()+(bSupportingPallet ? GetLoadMassKg() : 0.f))*980.f*FMath::Max(0.f,GetActorUpVector().Z);
  // Chaos stores the relative connector target as Frame1 minus Frame2.
  CarriageJoint->SetLinearPositionTarget(FVector(0,0,Range*.5f-LiftMotorTarget-LiftWeight/220000.f));
  StageJoint->SetLinearPositionTarget(FVector(0,0,Range*.25f-LiftMotorTarget*.5f-LiftStage->GetMass()*980.f/120000.f));
  // Position drives must also respond after an idle rig has gone to sleep.
  if (FMath::Abs(LiftOffset-LiftMotorTarget)>.05f) CarriageBody->WakeAllRigidBodies();
  const float StageHeight=GetActorTransform().InverseTransformPosition(LiftStage->GetComponentLocation()).Z;
  if (FMath::Abs(StageHeight-LiftMotorTarget*.5f)>.05f) LiftStage->WakeAllRigidBodies();
 }
 if (LiftChains && LiftChains->GetStaticMesh())
 {
  constexpr float Base=3.5f+15.1f*(215.f/282.55f);
  const float Length=LiftChains->GetStaticMesh()->GetBoundingBox().GetSize().Z;
  const float Stage=GetActorTransform().InverseTransformPosition(LiftStage->GetComponentLocation()).Z;
  LiftChains->SetRelativeLocation(FVector(0,0,Base+LiftOffset));
  LiftChains->SetRelativeScale3D(FVector(1,1,FMath::Max(.01f,(Length+Stage-LiftOffset)/Length)));
 }
 if (bPowered && !bMechanicalFailure)
 {
  if (!Braking) ConsumeEnergy(FMath::Abs(TorqueNm*Spin)*Dt/(.75f*3600.f));
  const FVector Point=Carriage->GetComponentLocation();
  const float RelativeLiftSpeed=FVector::DotProduct(CarriageBody->GetPhysicsLinearVelocityAtPoint(Point)-ChassisBody->GetPhysicsLinearVelocityAtPoint(Point),GetActorUpVector());
  // Energy follows measured motion, not the distance to a repeatedly requested target.
  const float LiftPower=(CarriageBody->GetMass()+.5f*LiftStage->GetMass()+(bSupportingPallet ? GetLoadMassKg() : 0.f))*9.81f*FMath::Max(0.f,RelativeLiftSpeed)*.01f;
  ConsumeEnergy(LiftPower*Dt/(.75f*3600.f));
 }
}
