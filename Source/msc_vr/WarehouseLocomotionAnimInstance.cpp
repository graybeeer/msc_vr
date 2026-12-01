#include "WarehouseLocomotionAnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNode_SequencePlayer.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "AnimNodes/AnimNode_BlendSpacePlayer.h"
#include "AnimNodes/AnimNode_SequenceEvaluator.h"
#include "AnimNodes/AnimNode_TwoWayBlend.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

bool UWarehouseLocomotionAnimInstance::PrepareMotionAsset(UAnimationAsset* Asset,USkeleton* Skeleton)
{
#if WITH_EDITOR
 if (!Asset || !Skeleton) return false;
 Asset->Modify();
 if (auto* Space=Cast<UBlendSpace>(Asset))
 {
  Space->SetSkeleton(Skeleton);
  Space->ValidateSampleData();Space->ResampleData();
 }
 else if (Asset->GetSkeleton()!=Skeleton && !Asset->ReplaceSkeleton(Skeleton,false)) return false;
 Asset->MarkPackageDirty();
 return true;
#else
 return false;
#endif
}

void UWarehouseLocomotionAnimInstance::NativeInitializeAnimation()
{
 Super::NativeInitializeAnimation();
 StandingMotion=LoadObject<UBlendSpace>(nullptr,TEXT("/Game/Warehouse/AnimationSample/BS_WarehouseStanding.BS_WarehouseStanding"));
 CrouchingMotion=LoadObject<UBlendSpace>(nullptr,TEXT("/Game/Warehouse/AnimationSample/BS_WarehouseCrouching.BS_WarehouseCrouching"));
 JumpStartMotion=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/Warehouse/AnimationSample/Sequences/M_Neutral_Jump_F_Start_Stand_Lfoot.M_Neutral_Jump_F_Start_Stand_Lfoot"));
 LandingMotion=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/Warehouse/AnimationSample/Sequences/M_Neutral_Jump_F_Land_Stand_Light_Lfoot.M_Neutral_Jump_F_Land_Stand_Light_Lfoot"));
 RootMotionMode=ERootMotionMode::IgnoreRootMotion;
 ensureMsgf(StandingMotion && CrouchingMotion && JumpStartMotion && LandingMotion,
  TEXT("Missing runtime motion assets; sync Git/LFS files first (TEAM_ASSETS.md). Reconfigure only when intentionally regenerating assets."));
}

struct FWarehouseLocomotionProxy : FAnimInstanceProxy
{
 FAnimNode_BlendSpacePlayer_Standalone Standing,Crouching;
 FAnimNode_SequenceEvaluator_Standalone JumpStart,AirDescent;
 FAnimNode_SequencePlayer_Standalone Land;
 FAnimNode_TwoWayBlend Stance,LandingPose,AirPose,Output;
 bool WasAirborne=false,TookOff=false;
 float LandingSeconds=1;

 explicit FWarehouseLocomotionProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance)
 {
  Standing.SetLoop(true);Crouching.SetLoop(true);
  Land.SetLoopAnimation(false);
  Stance.A.SetLinkNode(&Standing);Stance.B.SetLinkNode(&Crouching);
  LandingPose.A.SetLinkNode(&Stance);LandingPose.B.SetLinkNode(&Land);
  AirPose.A.SetLinkNode(&JumpStart);AirPose.B.SetLinkNode(&AirDescent);
  Output.A.SetLinkNode(&LandingPose);Output.B.SetLinkNode(&AirPose);
 }
 virtual FAnimNode_Base* GetCustomRootNode() override { return &Output; }
 virtual void GetCustomNodes(TArray<FAnimNode_Base*>& Nodes) override
 { Nodes.Append({&Standing,&Crouching,&JumpStart,&AirDescent,&Land,&Stance,&LandingPose,&AirPose,&Output}); }
 virtual void PreUpdate(UAnimInstance* Instance,float Dt) override
 {
  FAnimInstanceProxy::PreUpdate(Instance,Dt);
  auto* Anim=CastChecked<UWarehouseLocomotionAnimInstance>(Instance);
  auto* Character=Cast<ACharacter>(Anim->GetOwningActor());
  if (!Character) return;
  if (Standing.GetBlendSpace()!=Anim->StandingMotion) Standing.SetBlendSpace(Anim->StandingMotion);
  if (Crouching.GetBlendSpace()!=Anim->CrouchingMotion) Crouching.SetBlendSpace(Anim->CrouchingMotion);
  JumpStart.SetSequence(Anim->JumpStartMotion);
  AirDescent.SetSequence(Anim->LandingMotion);
  Land.SetSequence(Anim->LandingMotion);
  const FVector Velocity=Character->GetVelocity();
  const FVector Local=Character->GetActorQuat().UnrotateVector(Velocity);
  Anim->GroundSpeed=Velocity.Size2D();Anim->ShouldMove=Anim->GroundSpeed>3.f;
  Anim->InAir=Character->GetCharacterMovement()->IsFalling();
  Anim->Crouching=Character->bIsCrouched;
  if (Anim->InAir && !WasAirborne) TookOff=Velocity.Z>0.f;
  if (WasAirborne && !Anim->InAir) { LandingSeconds=0;Land.SetAccumulatedTime(0); }
  LandingSeconds+=Dt;
  const float Direction=Anim->ShouldMove ? FMath::RadiansToDegrees(FMath::Atan2(Local.Y,Local.X)) : 0.f;
  Standing.SetPosition(FVector(Direction,Anim->GroundSpeed,0));
  Crouching.SetPosition(FVector(Direction,Anim->GroundSpeed,0));
  Stance.Alpha=FMath::FInterpConstantTo(Stance.Alpha,Anim->Crouching ? 1.f : 0.f,Dt,7.f);
  const float LandingWeight=!Anim->InAir && LandingSeconds<.35f ? FMath::Min(LandingSeconds/.06f,(.35f-LandingSeconds)/.18f) : 0.f;
  LandingPose.Alpha=FMath::Clamp(LandingWeight,0.f,1.f);
  Anim->Landing=LandingPose.Alpha>.01f;
  if (Anim->InAir)
  {
   // The long fall clip flips the legs above the hips. Use the upright portion
   // of the landing clip and approach its first pose before contact.
   const float JumpSpeed=FMath::Max(1.f,Character->GetCharacterMovement()->JumpZVelocity);
   const float VerticalSpeed=Velocity.Z;
   JumpStart.SetExplicitTime(.06f*FMath::Clamp(VerticalSpeed/JumpSpeed,0.f,1.f));
   AirDescent.SetExplicitTime(.14f*(1.f-FMath::Clamp(-VerticalSpeed/JumpSpeed,0.f,1.f)));
   AirPose.Alpha=TookOff ? FMath::SmoothStep(-130.f,60.f,-VerticalSpeed) : 1.f;
  }
  Output.Alpha=FMath::FInterpConstantTo(Output.Alpha,Anim->InAir ? 1.f : 0.f,Dt,12.f);
  WasAirborne=Anim->InAir;
 }
};

FAnimInstanceProxy* UWarehouseLocomotionAnimInstance::CreateAnimInstanceProxy() { return new FWarehouseLocomotionProxy(this); }
void UWarehouseLocomotionAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* Proxy) { delete Proxy; }
