// Copyright Epic Games, Inc. All Rights Reserved.


#include "msc_vrPlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "InputMappingContext.h"
#include "msc_vrCameraManager.h"
#include "msc_vrCharacter.h"
#include "Blueprint/UserWidget.h"
#include "msc_vr.h"
#include "Widgets/Input/SVirtualJoystick.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameUserSettings.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Engine.h"
#include "SceneViewExtension.h"
#include "EngineUtils.h"
#include "WarehousePallet.h"
#include "WarehouseCargo.h"
#include "WarehouseForklift.h"
#include "WarehousePalletLift.h"
#include "WarehouseElevator.h"
#include "WarehouseComputer.h"
#include "WarehouseComputerDashboard.h"
#include "WarehouseFocusDirector.h"
#include "WarehouseOperationsSettings.h"
#include "WarehouseShippingSystem.h"
#include "WarehouseExperimentUI.h"
#include "WarehouseExperimentSubsystem.h"
#include "WarehousePlayMode.h"
#include "Misc/PackageName.h"
#include "TimerManager.h"
#include "WarehouseUIStyle.h"
#include "WarehouseLayoutEditor.h"
#include "WarehouseLayoutIcons.h"
#include "WarehouseLayoutInventory.h"
#include "WarehouseConstructionEditor.h"
#include "WarehouseConveyor.h"
#include "WarehouseSimulationClock.h"
#include "WarehouseTransportVisualizer.h"
#include "WarehouseObserverWallFade.h"
#include "Agv/AgvForkliftLocalizer.h"
#include "WarehousePerformance.h"
#include "Misc/App.h"
#include "HAL/PlatformTime.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SLeafWidget.h"
#include "Rendering/DrawElements.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundWaveProcedural.h"
#include "Kismet/GameplayStatics.h"

namespace
{
class FWarehouseExposureView final : public FWorldSceneViewExtension
{
public:
 FWarehouseExposureView(const FAutoRegister& AutoRegister,Amsc_vrPlayerController* Player)
  : FWorldSceneViewExtension(AutoRegister,Player->GetWorld()),Controller(Player) {}

 void SetupView(FSceneViewFamily&,FSceneView& View) override
 {
  const auto* Player=Controller.Get();
  const auto* LocalPlayer=Player ? Player->GetLocalPlayer() : nullptr;
  if (LocalPlayer && !View.bIsSceneCapture && View.PlayerIndex==LocalPlayer->GetControllerId())
   View.FinalPostProcessSettings.AutoExposureBias+=FMath::Clamp(Player->BrightnessOffset,-2.f,2.f);
 }

private:
 TWeakObjectPtr<Amsc_vrPlayerController> Controller;
};

const FTextBlockStyle& SettingsButtonText()
{
 static const FTextBlockStyle Style=FTextBlockStyle(FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
  .SetFont(WarehouseUIStyle::Font()).SetColorAndOpacity(WarehouseUIStyle::Text);
 return Style;
}

// Slate keeps the actual down/move/up positions even if a short mouse gesture
// falls between paused world ticks. The toolbar remains above this canvas.
class SWarehouseLayoutCanvas:public SLeafWidget
{
public:
 SLATE_BEGIN_ARGS(SWarehouseLayoutCanvas) {}
  SLATE_ARGUMENT(AWarehouseLayoutEditor*,Layout)
  SLATE_ARGUMENT(Amsc_vrPlayerController*,Controller)
  SLATE_EVENT(FSimpleDelegate,OnEnded)
 SLATE_END_ARGS()
 void Construct(const FArguments& Args) { Layout=Args._Layout;Controller=Args._Controller;OnEnded=Args._OnEnded; }
 virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
 FVector2D ViewportPoint(const FGeometry& Geometry,const FPointerEvent& Event) const
 {
  int32 Width=0,Height=0;if (Controller.IsValid()) Controller->GetViewportSize(Width,Height);
  const FVector2D Size=Geometry.GetLocalSize(),Local=Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
  return Local*FVector2D(Width/FMath::Max(1.,Size.X),Height/FMath::Max(1.,Size.Y));
 }
 virtual FReply OnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override
 {
  if (Event.GetEffectingButton()==EKeys::RightMouseButton && Layout.IsValid() && Controller.IsValid())
  {
   if (auto* Building=Controller->GetConstructionEditor();Building && Building->bActive)
   { Building->EndGesture(false);return FReply::Handled().ReleaseMouseCapture(); }
   if (Layout->bDragging || Layout->bMarqueeSelecting) Layout->PointerUp(false);
   return Controller->OpenLayoutRotationMenu(Event.GetScreenSpacePosition()) ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
  }
  if (Event.GetEffectingButton()!=EKeys::LeftMouseButton || !Layout.IsValid() || !Controller.IsValid()) return FReply::Unhandled();
  if (auto* Building=Controller->GetConstructionEditor();Building && Building->bActive)
   return Building->PointerDown(ViewportPoint(Geometry,Event)) ? FReply::Handled().CaptureMouse(SharedThis(this)) : FReply::Handled();
  Layout->PointerDown(Controller.Get(),ViewportPoint(Geometry,Event),Event.IsControlDown());
  return FReply::Handled().CaptureMouse(SharedThis(this));
 }
 virtual FReply OnMouseMove(const FGeometry& Geometry,const FPointerEvent& Event) override
 {
  if (!HasMouseCapture() || !Layout.IsValid() || !Controller.IsValid()) return FReply::Unhandled();
  if (auto* Building=Controller->GetConstructionEditor();Building && Building->bActive)
  { Building->PointerMove(ViewportPoint(Geometry,Event));return FReply::Handled(); }
  Layout->PointerMove(Controller.Get(),ViewportPoint(Geometry,Event));return FReply::Handled();
 }
 virtual FReply OnMouseButtonUp(const FGeometry& Geometry,const FPointerEvent& Event) override
 {
  if (Event.GetEffectingButton()!=EKeys::LeftMouseButton || !HasMouseCapture()) return FReply::Unhandled();
  if (Layout.IsValid() && Controller.IsValid())
  {
   if (auto* Building=Controller->GetConstructionEditor();Building && Building->bActive)
   { Building->PointerMove(ViewportPoint(Geometry,Event));Building->EndGesture(); }
   else { Layout->PointerMove(Controller.Get(),ViewportPoint(Geometry,Event));Layout->PointerUp(); }
  }
  OnEnded.ExecuteIfBound();return FReply::Handled().ReleaseMouseCapture();
 }
 virtual void OnMouseCaptureLost(const FCaptureLostEvent&) override
 {
  if (Layout.IsValid()) Layout->PointerUp(false);
  if (Controller.IsValid()) if (auto* Building=Controller->GetConstructionEditor()) Building->EndGesture(false);
 }
 virtual int32 OnPaint(const FPaintArgs&,const FGeometry& Geometry,const FSlateRect&,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle&,bool) const override
 {
  if (!Layout.IsValid() || !Controller.IsValid()) return Layer;
  int32 Width=0,Height=0;Controller->GetViewportSize(Width,Height);if (Width<=0 || Height<=0) return Layer;
  const FVector2D Factor=Geometry.GetLocalSize()/FVector2D(Width,Height);
  auto Outline=[&](FVector2D A,FVector2D B,FLinearColor Color)
  {
   A*=Factor;B*=Factor;
   TArray<FVector2D> Points{A,FVector2D(B.X,A.Y),B,FVector2D(A.X,B.Y),A};
   FSlateDrawElement::MakeLines(Elements,Layer+1,Geometry.ToPaintGeometry(),Points,ESlateDrawEffect::None,Color,true,2);
  };
  if (const auto* Building=Controller->GetConstructionEditor();Building && Building->bActive)
  {
   auto Line=[&](FVector A,FVector B,FLinearColor Color,float Thickness=1.f)
   {
    FVector2D ScreenA,ScreenB;
    if (Controller->ProjectWorldLocationToScreen(A,ScreenA) && Controller->ProjectWorldLocationToScreen(B,ScreenB))
     FSlateDrawElement::MakeLines(Elements,Layer+1,Geometry.ToPaintGeometry(),TArray<FVector2D>{ScreenA*Factor,ScreenB*Factor},ESlateDrawEffect::None,Color,true,Thickness);
   };
   auto Rectangle=[&](const FBox& Box,FLinearColor Color,float Thickness)
   {
    if (!Box.IsValid) return;
    const FVector A=Box.Min,B(Box.Max.X,Box.Min.Y,Box.Min.Z),C=Box.Max,D(Box.Min.X,Box.Max.Y,Box.Min.Z);
    Line(A,B,Color,Thickness);Line(B,C,Color,Thickness);Line(C,D,Color,Thickness);Line(D,A,Color,Thickness);
   };
   const FBox Bounds=Building->GetBuildingBounds();
   const FVector Origin=Building->GetOrigin();
   // Screen-only tiles never add meshes, traces or physical contacts to the map.
   for (double X=FMath::CeilToDouble((Bounds.Min.X-Origin.X)/100.)*100.+Origin.X;X<=Bounds.Max.X;X+=100.)
    Line(FVector(X,Bounds.Min.Y,Bounds.Min.Z),FVector(X,Bounds.Max.Y,Bounds.Min.Z),FLinearColor(.25f,.65f,.8f,.16f));
   for (double Y=FMath::CeilToDouble((Bounds.Min.Y-Origin.Y)/100.)*100.+Origin.Y;Y<=Bounds.Max.Y;Y+=100.)
    Line(FVector(Bounds.Min.X,Y,Bounds.Min.Z),FVector(Bounds.Max.X,Y,Bounds.Min.Z),FLinearColor(.25f,.65f,.8f,.16f));
   Rectangle(Bounds,FLinearColor(.3f,.65f,.75f,.65f),1.5f);
   if (Building->IsFloorTarget())
   {
    const double Z=Building->GetPlaneHeight();
    for (const auto& Edge:Building->GetPreviewEdges())
     Line(FVector(Origin.X+Edge.Key.X,Origin.Y+Edge.Key.Y,Z),FVector(Origin.X+Edge.Value.X,Origin.Y+Edge.Value.Y,Z),WarehouseUIStyle::Accent,3.f);
    auto ChangedTile=[&](FIntPoint Cell,bool Added)
    {
     const FVector A(Origin.X+Cell.X*100.+4,Origin.Y+Cell.Y*100.+4,Z),B=A+FVector(92,92,0);
     const FLinearColor Color=Added ? FLinearColor(.25f,1.f,.45f,.95f) : FLinearColor(1.f,.3f,.2f,.95f);
     Rectangle(FBox(A,B),Color,2.f);Line(A,B,Color,2.f);
     if (!Added) Line(FVector(B.X,A.Y,Z),FVector(A.X,B.Y,Z),Color,2.f);
    };
    for (FIntPoint Cell:Building->GetAddedTiles()) ChangedTile(Cell,true);
    for (FIntPoint Cell:Building->GetRemovedTiles()) ChangedTile(Cell,false);
   }
   if (!Building->IsTileBrush())
   {
    Rectangle(Building->GetTargetBounds(),WarehouseUIStyle::Accent,2.f);
    Rectangle(Building->GetAtriumBounds(),WarehouseUIStyle::Warning,2.f);
   }
   for (FVector World:Building->GetResizeHandles())
   {
    FVector2D Point;if (Controller->ProjectWorldLocationToScreen(World,Point))
     Outline(Point-FVector2D(6,6),Point+FVector2D(6,6),WarehouseUIStyle::Accent);
   }
   return Layer+1;
  }
  for (AActor* Selected:Layout->GetSelection())
  {
   const FBox Bounds=Layout->GetSelectionBounds(Selected);if (!Bounds.IsValid) continue;
   FBox2D Screen(ForceInit);
   for (int32 Corner=0;Corner<8;++Corner)
   {
    FVector2D Point;const FVector World(Corner&1 ? Bounds.Max.X:Bounds.Min.X,Corner&2 ? Bounds.Max.Y:Bounds.Min.Y,Corner&4 ? Bounds.Max.Z:Bounds.Min.Z);
    if (Controller->ProjectWorldLocationToScreen(World,Point)) Screen+=Point;
   }
   if (Screen.bIsValid) Outline(Screen.Min,Screen.Max,WarehouseUIStyle::Accent);
  }
  if (Layout->bMarqueeSelecting) Outline(Layout->MarqueeStart,Layout->MarqueeEnd,FLinearColor(.3f,.8f,1.f,1.f));
  return Layer+1;
 }
private:
 TWeakObjectPtr<AWarehouseLayoutEditor> Layout;
 TWeakObjectPtr<Amsc_vrPlayerController> Controller;
 FSimpleDelegate OnEnded;
};
}

Amsc_vrPlayerController::Amsc_vrPlayerController()
{
	// set the player camera manager class
	PlayerCameraManagerClass = Amsc_vrCameraManager::StaticClass();
	PrimaryActorTick.bTickEvenWhenPaused=true;
	bShouldPerformFullTickWhenPaused=true;
	TransportVisualizer=CreateDefaultSubobject<UWarehouseTransportVisualizer>(TEXT("TransportVisualizer"));
	ObserverWallFade=CreateDefaultSubobject<UWarehouseObserverWallFade>(TEXT("ObserverWallFade"));
}

void Amsc_vrPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (IsLocalPlayerController()) ApplyAIViewSettings();
	if (IsLocalPlayerController()) { LayoutEditor=AWarehouseLayoutEditor::Find(this);SimulationClock=AWarehouseSimulationClock::Find(this);
		ConstructionEditor=NewObject<UWarehouseConstructionEditor>(this);ConstructionEditor->Initialize(this); }
	if (IsLocalPlayerController() && GetWorld()->GetGameViewport())
	{
		ExposureView=FSceneViewExtensions::NewExtension<FWarehouseExposureView>(this);
		auto RemoteActive=[this]()
		{
			const auto* OperatorCharacter=Cast<Amsc_vrCharacter>(GetPawn());
			return OperatorCharacter && OperatorCharacter->GetRemoteForklift()!=nullptr;
		};
		CargoReadoutWidget=SAssignNew(CargoReadoutBox,SBox).HAlign(HAlign_Center).VAlign(VAlign_Bottom)
			.Padding_Lambda([RemoteActive]() { return FMargin(0,0,0,RemoteActive() ? 24 : 48); })
			.Visibility(EVisibility::HitTestInvisible)
			[SNew(SBorder).Padding_Lambda([RemoteActive]() { return RemoteActive() ? FMargin(0) : WarehouseUIStyle::PanelPadding; })
				.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor_Lambda([RemoteActive]() { return RemoteActive() ? FLinearColor::Transparent : WarehouseUIStyle::Panel; })
				.Visibility_Lambda([this]() { return GetCargoReadout().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
				[SNew(STextBlock).Font_Lambda([RemoteActive]() { return WarehouseUIStyle::Font(RemoteActive() ? WarehouseUIStyle::CompactSize : WarehouseUIStyle::ReadoutSize); })
					.ColorAndOpacity(WarehouseUIStyle::Text).WrapTextAt_Lambda([RemoteActive]() { return RemoteActive() ? 1000.f : 680.f; })
					.Justification_Lambda([RemoteActive]() { return RemoteActive() ? ETextJustify::Center : ETextJustify::Left; })
					.ShadowOffset(FVector2D(1,1)).ShadowColorAndOpacity(FLinearColor::Black)
					.Text_Lambda([this]() { return GetCargoReadout(); })]];
		GetWorld()->GetGameViewport()->AddViewportWidgetContent(CargoReadoutWidget.ToSharedRef(),5);
		EmergencyAlertWidget=SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(FMargin(24,24))
			.Visibility(EVisibility::SelfHitTestInvisible)
			[SNew(SBox).WidthOverride(820)
				[SNew(SBorder).Padding(WarehouseUIStyle::PanelPadding).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
					.BorderBackgroundColor(WarehouseUIStyle::DangerPanel)
				.Visibility_Lambda([this]() { return IsWarehouseAlertVisible() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
					[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
							+SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Font(WarehouseUIStyle::Font(WarehouseUIStyle::TitleSize,true))
						.ColorAndOpacity(WarehouseUIStyle::Warning).Text_Lambda([this]() { return FText::FromString(VisibleEmergencyAlertText.IsEmpty() ? TEXT("운영 · 필요한 설비 확인") : TEXT("비상 · 지게차 작업 중단")); })]
							+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12,0)[SNew(STextBlock)
								.Font(WarehouseUIStyle::Font(WarehouseUIStyle::CompactSize)).ColorAndOpacity(WarehouseUIStyle::Text)
								.Text(FText::FromString(TEXT("Alt: 커서")))]
							+SHorizontalBox::Slot().AutoWidth()[SNew(SButton).IsFocusable(false).ContentPadding(FMargin(12,4))
								.ToolTipText(FText::FromString(TEXT("현재 알림 닫기")))
								.OnClicked_Lambda([this]() { DismissWarehouseAlert(); return FReply::Handled(); })
								[SNew(STextBlock).Font(WarehouseUIStyle::Font(WarehouseUIStyle::TitleSize,true))
									.ColorAndOpacity(WarehouseUIStyle::Text).Text(FText::FromString(TEXT("×")))]]]
						+SVerticalBox::Slot().AutoHeight().Padding(0,8)[SNew(STextBlock).Font(WarehouseUIStyle::Font())
						.ColorAndOpacity(WarehouseUIStyle::Text).WrapTextAt(780).Text_Lambda([this]() { return FText::FromString(VisibleEmergencyAlertText.IsEmpty() ? VisibleResourceAlertText : VisibleEmergencyAlertText+TEXT("\n")+VisibleResourceAlertText); })]
						+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(WarehouseUIStyle::Font())
						.ColorAndOpacity(WarehouseUIStyle::Text).WrapTextAt(780).Text_Lambda([this]() { return FText::FromString(VisibleEmergencyAlertText.IsEmpty() ? TEXT("중앙 컴퓨터에서 작업을 확인하거나 배치 모드에서 필요한 설비를 추가하세요.") : TEXT("주변 장애물을 제거하거나 G로 수동 탈출하세요. 해결 후 E로 재점검·재개합니다.")); })]]]];
		GetWorld()->GetGameViewport()->AddViewportWidgetContent(EmergencyAlertWidget.ToSharedRef(),200);
		auto Tools=SNew(SVerticalBox);
		LayoutCanvas=SNew(SWarehouseLayoutCanvas).Layout(LayoutEditor).Controller(this)
			.OnEnded_Lambda([this]() { if (!(ConstructionEditor && ConstructionEditor->bActive && ConstructionEditor->IsTileBrush())) { SetObserverRoofVisibility(false);SetObserverRoofVisibility(true); } })
			.Visibility_Lambda([this]() { return bObserverView && LayoutEditor && LayoutEditor->bEditing && !IsWarehouseMenuOpen() ? EVisibility::Visible:EVisibility::Collapsed; });
		GetWorld()->GetGameViewport()->AddViewportWidgetContent(LayoutCanvas.ToSharedRef(),10);
		const FSlateFontInfo ToolFont=WarehouseUIStyle::Font(WarehouseUIStyle::CompactSize);
		const FMargin ToolButtonPadding(8,4);
		constexpr float CategoryIconSize=22.f;
		auto Floors=SNew(SWrapBox).UseAllottedSize(true);
		for (int32 Floor=-1;Floor<4;++Floor)
			Floors->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.Visibility(AWarehousePlayStage::IsPlay(this) && Floor>0 ? EVisibility::Collapsed : EVisibility::Visible)
				.ToolTipText(FText::FromString(Floor<0 ? TEXT("전체 층 관찰 · 재배치를 끄고 시뮬레이션을 재개합니다.") : TEXT("선택한 층을 관찰하고 같은 층 안에서 편집합니다.")))
				.OnClicked_Lambda([this,Floor]() { SetObserverFloor(Floor);return FReply::Handled(); })
				[SNew(STextBlock).Font(ToolFont)
					.ColorAndOpacity_Lambda([this,Floor]() { return ObserverFloor==Floor ? WarehouseUIStyle::Accent : WarehouseUIStyle::Text; })
					.Text(FText::FromString(Floor<0 ? FString(TEXT("전체 보기")) : FString::Printf(TEXT("%d층"),Floor+1)))]];
		Tools->AddSlot().AutoHeight()[Floors];
		auto Actions=SNew(SHorizontalBox);
		const TCHAR* ActionNames[]={TEXT("재배치"),TEXT("삭제"),TEXT("추가")};
		for (int32 I=0;I<3;++I)
			Actions->AddSlot().FillWidth(1).Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.OnClicked_Lambda([this,I]() { SetLayoutAction(I);return FReply::Handled(); })
				[SNew(STextBlock).Font(ToolFont).ColorAndOpacity_Lambda([this,I]() { return LayoutEditor && !(ConstructionEditor && ConstructionEditor->bActive) && int32(LayoutEditor->Action)==I ? WarehouseUIStyle::Accent : WarehouseUIStyle::Text; }).Text(FText::FromString(ActionNames[I]))]];
		Actions->AddSlot().FillWidth(1).Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding).Visibility(AWarehousePlayStage::IsPlay(this) ? EVisibility::Collapsed : EVisibility::Visible)
			.OnClicked_Lambda([this]() { SetConstructionEditing(true);return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).ColorAndOpacity_Lambda([this]() { return ConstructionEditor && ConstructionEditor->bActive ? WarehouseUIStyle::Accent : WarehouseUIStyle::Text; }).Text(FText::FromString(TEXT("건물 · 복층")))]];
		Tools->AddSlot().AutoHeight()[Actions];
		auto BuildingTools=SNew(SVerticalBox).Visibility_Lambda([this]() { return ConstructionEditor && ConstructionEditor->bActive ? EVisibility::Visible : EVisibility::Collapsed; });
		auto BuildingTargets=SNew(SWrapBox).UseAllottedSize(true);
		const TCHAR* BuildingNames[]={TEXT("건물 외곽"),TEXT("2층 바닥"),TEXT("3층 바닥"),TEXT("4층 바닥"),TEXT("계단")};
		for (int32 I=0;I<UE_ARRAY_COUNT(BuildingNames);++I)
			BuildingTargets->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.OnClicked_Lambda([this,I]() { if (I<4) SetObserverFloor(I);ConstructionEditor->SetTarget(EWarehouseConstructionTarget(I));return FReply::Handled(); })
				[SNew(STextBlock).Font(ToolFont).ColorAndOpacity_Lambda([this,I]() { return ConstructionEditor && int32(ConstructionEditor->Target)==I ? WarehouseUIStyle::Accent : WarehouseUIStyle::Text; }).Text(FText::FromString(BuildingNames[I]))]];
		BuildingTools->AddSlot().AutoHeight()[BuildingTargets];
		auto TileTools=SNew(SWrapBox).UseAllottedSize(true)
			.Visibility_Lambda([this]() { return ConstructionEditor && ConstructionEditor->IsFloorTarget() ? EVisibility::Visible : EVisibility::Collapsed; });
		const TCHAR* TileBrushNames[]={TEXT("크기 · 위치"),TEXT("타일 추가"),TEXT("타일 제거")};
		for (int32 I=0;I<UE_ARRAY_COUNT(TileBrushNames);++I)
			TileTools->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.OnClicked_Lambda([this,I]() { ConstructionEditor->SetBrushMode(EWarehouseConstructionBrush(I));return FReply::Handled(); })
				[SNew(STextBlock).Font(ToolFont).ColorAndOpacity_Lambda([this,I]() { return ConstructionEditor && int32(ConstructionEditor->BrushMode)==I ? WarehouseUIStyle::Accent : WarehouseUIStyle::Text; })
				.Text(FText::FromString(TileBrushNames[I]))]];
		TileTools->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.IsEnabled_Lambda([this]() { return ConstructionEditor && ConstructionEditor->bHasPendingTiles; })
			.ToolTipText(FText::FromString(TEXT("모든 미확정 타일을 한 번에 적용하고 난간·장식·지지대를 재배치합니다.")))
			.OnClicked_Lambda([this]() { if (ConstructionEditor->ApplyPendingTiles()) { SetObserverRoofVisibility(false);SetObserverRoofVisibility(true); }return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Accent).Text(FText::FromString(TEXT("편집 적용")))]];
		TileTools->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.IsEnabled_Lambda([this]() { return ConstructionEditor && (ConstructionEditor->bHasPendingTiles || ConstructionEditor->bDragging); })
			.OnClicked_Lambda([this]() { ConstructionEditor->CancelPendingTiles();return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).Text(FText::FromString(TEXT("취소")))]];
		BuildingTools->AddSlot().AutoHeight()[TileTools];
		auto BuildingActions=SNew(SWrapBox).UseAllottedSize(true);
		for (int32 Direction:{-1,1})
			BuildingActions->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.OnClicked_Lambda([this,Direction]() { ConstructionEditor->AdjustRoofHeight(Direction*100.f);SetObserverRoofVisibility(false);SetObserverRoofVisibility(true);return FReply::Handled(); })
				[SNew(STextBlock).Font(ToolFont).Text(FText::FromString(Direction<0 ? TEXT("건물 높이 −1m") : TEXT("건물 높이 +1m")))]];
		BuildingActions->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.Visibility_Lambda([this]() { return ConstructionEditor && ConstructionEditor->Target!=EWarehouseConstructionTarget::Building ? EVisibility::Visible : EVisibility::Collapsed; })
			.OnClicked_Lambda([this]() { ConstructionEditor->ToggleSelectedFloor();SetObserverRoofVisibility(false);SetObserverRoofVisibility(true);return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).Text(FText::FromString(TEXT("선택층 켜기 / 끄기")))]];
		for (int32 Floor=1;Floor<=3;++Floor)
			BuildingActions->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.Visibility_Lambda([this]() { return ConstructionEditor && ConstructionEditor->Target==EWarehouseConstructionTarget::Stairs ? EVisibility::Visible : EVisibility::Collapsed; })
				.OnClicked_Lambda([this,Floor]() { SetObserverFloor(Floor);ConstructionEditor->SetStairFloor(Floor);return FReply::Handled(); })
				[SNew(STextBlock).Font(ToolFont).ColorAndOpacity_Lambda([this,Floor]() { return ConstructionEditor && ConstructionEditor->StairFloor==Floor ? WarehouseUIStyle::Accent : WarehouseUIStyle::Text; }).Text(FText::FromString(FString::Printf(TEXT("%d층 계단"),Floor+1)))]];
		for (int32 Direction:{-1,1})
			BuildingActions->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.Visibility_Lambda([this]() { return ConstructionEditor && ConstructionEditor->Target==EWarehouseConstructionTarget::Stairs ? EVisibility::Visible : EVisibility::Collapsed; })
				.OnClicked_Lambda([this,Direction]() { ConstructionEditor->RotateStairs(Direction*90.f);return FReply::Handled(); })
				[SNew(STextBlock).Font(ToolFont).Text(FText::FromString(Direction<0 ? TEXT("계단 좌측 90°") : TEXT("계단 우측 90°")))]];
		BuildingTools->AddSlot().AutoHeight()[BuildingActions];
		BuildingTools->AddSlot().AutoHeight().Padding(3,2)[SNew(STextBlock).Font(ToolFont).AutoWrapText(true).ColorAndOpacity(WarehouseUIStyle::Accent)
			.Text_Lambda([this]() { return FText::FromString(ConstructionEditor ? ConstructionEditor->GetReadout() : FString()); })];
		Tools->AddSlot().AutoHeight()[BuildingTools];
		auto OrdinaryTools=SNew(SVerticalBox).Visibility_Lambda([this]() { return ConstructionEditor && ConstructionEditor->bActive ? EVisibility::Collapsed : EVisibility::Visible; });
		Tools->AddSlot().AutoHeight()[OrdinaryTools];
		auto Row=SNew(SWrapBox).UseAllottedSize(true);
		Row->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.Visibility_Lambda([this]() { return LayoutEditor && LayoutEditor->Action!=EWarehouseLayoutAction::Add ? EVisibility::Visible : EVisibility::Collapsed; })
			.ToolTipText(FText::FromString(TEXT("현재 층의 모든 편집 가능한 종류를 함께 선택합니다.")))
			.OnClicked_Lambda([this]() { SetLayoutCategory(int32(EWarehouseLayoutCategory::All));return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont)
				.ColorAndOpacity_Lambda([this]() { return LayoutEditor && LayoutEditor->Category==EWarehouseLayoutCategory::All ? WarehouseUIStyle::Accent : WarehouseUIStyle::Text; })
				.Text(FText::FromString(TEXT("모두")))]];
		const TCHAR* Labels[]={TEXT("랙"),TEXT("지게차"),TEXT("승강기"),TEXT("입출고 구역"),TEXT("기타 물건"),TEXT("충전기"),TEXT("일반 대기 자리"),TEXT("상자"),TEXT("팔레트")};
		for (int32 I=0;I<UE_ARRAY_COUNT(Labels);++I)
			Row->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.Visibility(AWarehousePlayStage::IsPlay(this) && AWarehousePlayStage::RequiredStage(EWarehouseLayoutCategory(I))>3 ? EVisibility::Collapsed : EVisibility::Visible)
				.OnClicked_Lambda([this,I]() { SetLayoutCategory(I);return FReply::Handled(); })
				[SNew(SHorizontalBox)
				 +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[MakeWarehouseLayoutIcon([I](){return EWarehouseLayoutCategory(I);},[](){return FString();},CategoryIconSize)]
				 +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4,0)[SNew(STextBlock).Font(ToolFont).ColorAndOpacity_Lambda([this,I]() { return LayoutEditor && int32(LayoutEditor->Category)==I ? WarehouseUIStyle::Accent : WarehouseUIStyle::Text; }).Text(FText::FromString(Labels[I]))]]];
		Row->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.OnClicked_Lambda([this]() { SetLayoutCategory(int32(EWarehouseLayoutCategory::Conveyor));return FReply::Handled(); })
			[SNew(SHorizontalBox)
			 +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[MakeWarehouseLayoutIcon([](){return EWarehouseLayoutCategory::Conveyor;},[](){return FString();},CategoryIconSize)]
			 +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4,0)[SNew(STextBlock).Font(ToolFont).ColorAndOpacity_Lambda([this]() { return LayoutEditor && LayoutEditor->Category==EWarehouseLayoutCategory::Conveyor ? WarehouseUIStyle::Accent : WarehouseUIStyle::Text; }).Text(FText::FromString(TEXT("컨베이어")))]]];
		OrdinaryTools->AddSlot().AutoHeight()[Row];
		auto SelectionRow=SNew(SWrapBox).UseAllottedSize(true);
		SelectionRow->AddSlot().VAlign(VAlign_Center).Padding(3)[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Accent)
			.Text_Lambda([this]() { return FText::FromString(FString::Printf(TEXT("선택 %d개 그룹"),LayoutEditor ? LayoutEditor->SelectionCount:0)); })];
		SelectionRow->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.OnClicked_Lambda([this]() { if (LayoutEditor) LayoutEditor->ClearSelection();return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).Text(FText::FromString(TEXT("선택 해제")))]];
		SelectionRow->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.OnClicked_Lambda([this]() { if (LayoutEditor) LayoutEditor->bEdgeSnapEnabled=!LayoutEditor->bEdgeSnapEnabled;return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).Text_Lambda([this]() { return FText::FromString(LayoutEditor && LayoutEditor->bEdgeSnapEnabled ? TEXT("스냅 켜짐"):TEXT("스냅 꺼짐")); })]];
		SelectionRow->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding).Visibility(AWarehousePlayStage::IsPlay(this) ? EVisibility::Collapsed : EVisibility::Visible)
			.OnClicked_Lambda([this]() { OpenWarehouseExperiments();return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Accent)
				.Text(FText::FromString(TEXT("배치 저장 · 실험")))]];
		SelectionRow->AddSlot().VAlign(VAlign_Center).Padding(6,2)[SNew(STextBlock).Font(ToolFont)
			.ColorAndOpacity(WarehouseUIStyle::Text).Text(FText::FromString(TEXT("선택 후 우클릭 · 회전 / 삭제")))];
		OrdinaryTools->AddSlot().AutoHeight()[SelectionRow];
		auto ConveyorTools=SNew(SVerticalBox).Visibility_Lambda([this]() { return LayoutEditor && LayoutEditor->GetSelectedConveyor() && LayoutEditor->Action!=EWarehouseLayoutAction::Add ? EVisibility::Visible : EVisibility::Collapsed; });
		auto ConveyorValues=SNew(SWrapBox).UseAllottedSize(true);
		const TCHAR* ConveyorFields[]={TEXT("방향 °"),TEXT("경사 °"),TEXT("바닥 높이 cm"),TEXT("길이 cm"),TEXT("폭 cm"),TEXT("속도 cm/s")};
		const float Minimum[]={0,-20,0,125,50,1},Maximum[]={360,20,2000,1200,200,50};
		for (int32 Field=0;Field<UE_ARRAY_COUNT(ConveyorFields);++Field)
			ConveyorValues->AddSlot().Padding(3)[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(3)[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Text).Text(FText::FromString(ConveyorFields[Field]))]
				+SHorizontalBox::Slot().AutoWidth()[SNew(SNumericEntryBox<float>).MinDesiredValueWidth(64).AllowSpin(false)
					.Font(ToolFont).MinValue(Minimum[Field])
					.MaxValue_Lambda([this,Field,Limit=Maximum[Field]]() -> TOptional<float>
					{
						const auto* Conveyor=LayoutEditor ? LayoutEditor->GetSelectedConveyor() : nullptr;
						return Field==4 && Conveyor && Conveyor->Kind!=EWarehouseConveyorKind::RotaryTransfer ? 150.f : Limit;
					})
					.IsEnabled_Lambda([this,Field]()
					{
						const auto* Conveyor=LayoutEditor ? LayoutEditor->GetSelectedConveyor() : nullptr;
						return Conveyor && !(Conveyor->Kind==EWarehouseConveyorKind::RotaryTransfer && (Field==1 || Field==3 || Field==4));
					})
					.Value_Lambda([this,Field]() -> TOptional<float>
					{
						const auto* Conveyor=LayoutEditor ? LayoutEditor->GetSelectedConveyor() : nullptr;if (!Conveyor) return TOptional<float>();
						switch (Field) { case 0:return FRotator::ClampAxis(Conveyor->GetActorRotation().Yaw);case 1:return Conveyor->GetActorRotation().Pitch;case 2:return Conveyor->GetActorLocation().Z;
						case 3:return Conveyor->LengthCm;case 4:return Conveyor->WidthCm;default:return Conveyor->SpeedCm; }
					})
					.OnValueCommitted_Lambda([this,Field](float Value,ETextCommit::Type) { ConfigureLayoutConveyor(Field,Value); })]];
		ConveyorTools->AddSlot().AutoHeight()[ConveyorValues];
		ConveyorTools->AddSlot().AutoHeight().Padding(3)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.Visibility_Lambda([this]() { const auto* Conveyor=LayoutEditor ? LayoutEditor->GetSelectedConveyor() : nullptr;return Conveyor && Conveyor->Kind==EWarehouseConveyorKind::RotaryTransfer ? EVisibility::Visible : EVisibility::Collapsed; })
			.OnClicked_Lambda([this]() { if (const auto* Conveyor=LayoutEditor->GetSelectedConveyor()) LayoutEditor->SetSelectedConveyorTurnDirection(!Conveyor->bTurnRight);return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Accent)
				.Text_Lambda([this]() { const auto* Conveyor=LayoutEditor ? LayoutEditor->GetSelectedConveyor() : nullptr;return FText::FromString(Conveyor && Conveyor->bTurnRight ? TEXT("회전 출구: 우측 90° · 클릭하여 좌측으로") : TEXT("회전 출구: 좌측 90° · 클릭하여 우측으로")); })]];
		ConveyorTools->AddSlot().AutoHeight().Padding(3)[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Text)
			.Visibility_Lambda([this]() { const auto* Conveyor=LayoutEditor ? LayoutEditor->GetSelectedConveyor() : nullptr;return Conveyor && Conveyor->Kind==EWarehouseConveyorKind::RotaryTransfer ? EVisibility::Visible : EVisibility::Collapsed; })
			.Text(FText::FromString(TEXT("회전 이송대는 수평 2 × 2m 규격 · 화물을 중심에 정렬한 후 실제로 90° 회전하여 반출")))];
		ConveyorTools->AddSlot().AutoHeight().Padding(3)[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Text)
			.AutoWrapText(true).Text(FText::FromString(TEXT("값 입력 후 Enter · 비어 있는 설비만 변경 · Ctrl로 2개 선택 후 우클릭하여 순서대로 연결\n직결은 같은 방향·경사(오차 1° 이내) · 방향 전환에는 90° 회전 이송대 사용")))];
		auto LiftTools=SNew(SVerticalBox).Visibility_Lambda([this]() { const auto* Conveyor=LayoutEditor ? LayoutEditor->GetSelectedConveyor() : nullptr;return Conveyor && Conveyor->Kind==EWarehouseConveyorKind::PalletRoller ? EVisibility::Visible : EVisibility::Collapsed; });
		auto LiftActions=SNew(SWrapBox).UseAllottedSize(true);
		for (bool Infeed:{true,false})
			LiftActions->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.OnClicked_Lambda([this,Infeed]() { bConveyorLiftInfeedDraft=Infeed;return FReply::Handled(); })
				[SNew(STextBlock).Font(ToolFont).ColorAndOpacity_Lambda([this,Infeed]() { return bConveyorLiftInfeedDraft==Infeed ? WarehouseUIStyle::Accent : WarehouseUIStyle::Text; })
					.Text(FText::FromString(Infeed ? TEXT("승강기로 공급") : TEXT("승강기에서 수신")))]];
		LiftActions->AddSlot().Padding(6,3)[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(3)[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Text).Text(FText::FromString(TEXT("상대층")))]
			+SHorizontalBox::Slot().AutoWidth()[SNew(SNumericEntryBox<int32>).MinDesiredValueWidth(45).AllowSpin(true)
				.Font(ToolFont).MinValue(1).MaxValue(4)
				.Value_Lambda([this]() -> TOptional<int32> { return ConveyorLiftDestinationDraft; })
				.OnValueChanged_Lambda([this](int32 Value) { ConveyorLiftDestinationDraft=FMath::Clamp(Value,1,4); })]];
		LiftActions->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.OnClicked_Lambda([this]() { LayoutEditor->LinkSelectedConveyorToNearestLift(bConveyorLiftInfeedDraft,ConveyorLiftDestinationDraft-1);SetObserverRoofVisibility(false);SetObserverRoofVisibility(true);return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).Text(FText::FromString(TEXT("가장 가까운 화물용 승강기에 연결")))]];
		LiftActions->AddSlot().Padding(2)[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.OnClicked_Lambda([this]() { LayoutEditor->DisconnectSelectedConveyorLift();return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).Text(FText::FromString(TEXT("승강기 연결 해제")))]];
		LiftTools->AddSlot().AutoHeight()[LiftActions];
		LiftTools->AddSlot().AutoHeight().Padding(3,2)[SNew(STextBlock).Font(ToolFont).AutoWrapText(true).ColorAndOpacity(WarehouseUIStyle::Text)
			.Text_Lambda([this]()
			{
				const auto* Conveyor=LayoutEditor ? LayoutEditor->GetSelectedConveyor() : nullptr;
				return FText::FromString(Conveyor && Conveyor->Lift ? FString::Printf(TEXT("연결: %s · %d층 %s · 상대층 %d층"),*Conveyor->Lift->GetActorNameOrLabel(),Conveyor->LiftFloor+1,Conveyor->bLiftInfeed ? TEXT("공급") : TEXT("수신"),Conveyor->DestinationFloor+1) :
					TEXT("팔레트 롤러만 연결 · 현재 관찰층의 포트에 스냅 · 수신 포트도 상대층에 연결해야 자동 층간 이송"));
			})];
		ConveyorTools->AddSlot().AutoHeight()[LiftTools];
		OrdinaryTools->AddSlot().AutoHeight()[ConveyorTools];
		OrdinaryTools->AddSlot().AutoHeight()[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.Visibility_Lambda([this]() { return LayoutEditor && LayoutEditor->Action==EWarehouseLayoutAction::Delete ? EVisibility::Visible : EVisibility::Collapsed; })
			.OnClicked_Lambda([this]() { DeleteLayoutSelection();return FReply::Handled(); })
			[SNew(STextBlock).Font(ToolFont).Text(FText::FromString(TEXT("선택한 요소 모두 삭제 · 상자는 보류 목록으로")))]];
		OrdinaryTools->AddSlot().AutoHeight()[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
			.Visibility_Lambda([this]() { return LayoutEditor && LayoutEditor->Action==EWarehouseLayoutAction::Add ? EVisibility::Visible : EVisibility::Collapsed; })
			.OnClicked_Lambda([this]() { if (LayoutEditor) LayoutEditor->CycleAddChoice();return FReply::Handled(); })
			[SNew(SHorizontalBox)
			 +SHorizontalBox::Slot().AutoWidth().Padding(0,0,10,0)[MakeWarehouseLayoutIcon([this](){return LayoutEditor ? LayoutEditor->Category : EWarehouseLayoutCategory::All;},[this](){return LayoutEditor ? LayoutEditor->GetAddChoiceLabel() : FString();},44)]
			 +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Font(ToolFont).AutoWrapText(true).Text_Lambda([this]() { return FText::FromString(LayoutEditor ? TEXT("추가 대상: ")+LayoutEditor->GetAddChoiceLabel()+TEXT(" · 클릭하면 다음 종류") : FString()); })]]];
		OrdinaryTools->AddSlot().AutoHeight().Padding(3,2)[SNew(STextBlock).Font(ToolFont).AutoWrapText(true).ColorAndOpacity(WarehouseUIStyle::Text)
			.Text_Lambda([this]()
			{
				if(AWarehousePlayStage::IsPlay(this)) return FText::FromString(TEXT("고정 창고 · 설비 추가는 예산에서 결제 · 취소 무료 · 철거 환불 없음"));
				const auto* Store=AWarehouseLayoutInventory::Find(this);const int32 Count=Store ? Store->HeldCargo.Num() : 0;
				return FText::FromString(AWarehouseFocusDirector::IsActive(this)
					? FString::Printf(TEXT("보류된 물류 %d개 · 추가에서 다시 배치할 수 있습니다. 새 입고 물류는 자동으로 준비됩니다."),Count)
					: FString::Printf(TEXT("보류된 물류 %d개 · 상자 데이터 생성·영구 삭제는 중앙 컴퓨터에서"),Count));
			})];
		Tools->AddSlot().AutoHeight().Padding(3,2)[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Text).AutoWrapText(true)
			.Text_Lambda([this]() { return FText::FromString(ConstructionEditor && ConstructionEditor->bActive ? ConstructionEditor->Status : LayoutEditor ? LayoutEditor->Status : FString()); })];
		auto ObserverTools=SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[SNew(SBox).WidthOverride(1000.f).MaxDesiredHeight(390.f)
				.Visibility_Lambda([this]() { return IsLayoutEditing() ? EVisibility::Visible : EVisibility::Collapsed; })
				[SNew(SBorder).Padding(FMargin(8,6)).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(WarehouseUIStyle::Panel)
					[SNew(SScrollBox)+SScrollBox::Slot()[Tools]]]]
			+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0,4,0,0)
			[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().AutoWidth().Padding(0,0,4,0)
			[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.Visibility_Lambda([this]() {return AWarehouseFocusDirector::Find(this) ? EVisibility::Visible : EVisibility::Collapsed;})
				.ToolTipText(FText::FromString(TEXT("재배치를 마치고 시뮬레이션을 재개한 뒤 지게차 명령 화면을 엽니다.")))
				.OnClicked_Lambda([this]() {OpenForkliftCommands();return FReply::Handled();})
				[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Accent).Text(FText::FromString(TEXT("지게차 명령")))]]
			+SHorizontalBox::Slot().AutoWidth()
			[SNew(SButton).IsFocusable(false).ContentPadding(ToolButtonPadding)
				.ToolTipText_Lambda([this]() { return FText::FromString(IsLayoutEditing() ? TEXT("편집 도구를 숨기고 시뮬레이션을 재개합니다.") : TEXT("마지막 편집층의 배치 도구를 열고 시뮬레이션을 일시정지합니다.")); })
				.OnClicked_Lambda([this]() { ToggleLayoutEditing();return FReply::Handled(); })
				[SNew(STextBlock).Font(ToolFont).ColorAndOpacity(WarehouseUIStyle::Text)
					.Text_Lambda([this]() { return FText::FromString(IsLayoutEditing() ? TEXT("재배치 모드 끄기") : TEXT("재배치 모드 켜기")); })]]];
		LayoutToolbar=SNew(SBox).HAlign(HAlign_Fill).VAlign(VAlign_Bottom).Padding(FMargin(20,0,20,20))
			.Visibility_Lambda([this]() { return bObserverView && LayoutEditor && !IsWarehouseMenuOpen() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
			[ObserverTools];
		GetWorld()->GetGameViewport()->AddViewportWidgetContent(LayoutToolbar.ToSharedRef(),20);
	}

	
	if (IsLocalPlayerController() && GetWorld()->GetGameViewport())
	 if (auto* Stage=AWarehousePlayStage::Find(this))
	 {
	  if (Stage->StageIndex>0 && !AWarehousePlayStage::IsPlayAvailable())
	  {
	   OpenPlayMode(0);return;
	  }
	  PlayWidget=MakeWarehousePlayPanel(this,Stage);
	  GetWorld()->GetGameViewport()->AddViewportWidgetContent(PlayWidget.ToSharedRef(),Stage->StageIndex==0 ? 300 : 40);
	  if (Stage->StageIndex==0) { UGameplayStatics::SetGamePaused(this,true);UpdateInputMode(); }
	  else GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,[this]() { SetLayoutEditing(true); }));
	 }
	// only spawn touch controls on local player controllers
	if (IsLocalPlayerController() && ShouldUseTouchControls())
	{
		// spawn the mobile controls widget
		MobileControlsWidget = CreateWidget<UUserWidget>(this, MobileControlsWidgetClass);

		if (MobileControlsWidget)
		{
			// add the controls to the player screen
			MobileControlsWidget->AddToPlayerScreen(0);

		} else {

			UE_LOG(Logmsc_vr, Error, TEXT("Could not spawn mobile controls widget."));

		}

	}
}

bool Amsc_vrPlayerController::IsMainMenu() const { return AWarehousePlayStage::IsMenu(this); }
bool Amsc_vrPlayerController::OpenForkliftCommands()
{
 if(IsMainMenu() || !IsLocalController() || !GetWorld()->GetGameViewport() || !AWarehouseFocusDirector::Find(this)) return false;
 if(ComputerWidget.IsValid()) return true;
 AWarehouseComputer* Computer=nullptr;
 for(TActorIterator<AWarehouseComputer> It(GetWorld());It;++It) if(It->CanUse()) {Computer=*It;break;}
 if(!Computer) return false;
 if(ExperimentWidget.IsValid()) CloseWarehouseExperiments();
 if(auto* OperatorCharacter=Cast<Amsc_vrCharacter>(GetPawn())) OperatorCharacter->EndRemoteControl();
 SetLayoutEditing(false);CloseWarehouseMenu();
 Computer->RefreshState();ActiveComputer=Computer;
 ComputerWidget=MakeWarehouseComputerDashboard(Computer,this);
 GetWorld()->GetGameViewport()->AddViewportWidgetContent(ComputerWidget.ToSharedRef(),250);
 UpdateInputMode();FSlateApplication::Get().SetKeyboardFocus(ComputerWidget);return true;
}
bool Amsc_vrPlayerController::OpenPlayMode(int32 StageIndex)
{
 if (StageIndex < -1 || StageIndex>3) return false;
 if (const auto* Experiment=GetGameInstance()->GetSubsystem<UWarehouseExperimentSubsystem>();Experiment && (Experiment->bLoading || Experiment->bBatchRunning)) return false;
 const auto* Progress=GetGameInstance()->GetSubsystem<UWarehousePlayProgress>();
 if (StageIndex>0 && (!AWarehousePlayStage::IsPlayAvailable() || !Progress || StageIndex>Progress->UnlockedStage)) return false;
 const FString Map=StageIndex==-1 ? TEXT("/Game/FirstPerson/Lvl_FirstPerson") : AWarehousePlayStage::StageMap(StageIndex);
 if (!FPackageName::DoesPackageExist(Map)) return false;
 if (LayoutEditor && LayoutEditor->bDragging) LayoutEditor->EndDrag(false);
 UGameplayStatics::SetGamePaused(this,false);UGameplayStatics::OpenLevel(this,FName(*Map));return true;
}
void Amsc_vrPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	InputComponent->BindKey(EKeys::F1,IE_Pressed,this,&Amsc_vrPlayerController::ToggleWarehouseMenu).bExecuteWhenPaused=true;
	InputComponent->BindKey(EKeys::LeftAlt,IE_Pressed,this,&Amsc_vrPlayerController::ToggleWarehouseAlertCursor).bExecuteWhenPaused=true;
	InputComponent->BindKey(EKeys::Escape,IE_Pressed,this,&Amsc_vrPlayerController::ToggleWarehouseMenu).bExecuteWhenPaused=true;

	// only add IMCs for local player controllers
	if (IsLocalPlayerController())
	{
		// Add Input Mapping Context
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			for (UInputMappingContext* CurrentContext : DefaultMappingContexts)
			{
				Subsystem->AddMappingContext(CurrentContext, 0);
			}

			// only add these IMCs if we're not using mobile touch input
			if (!ShouldUseTouchControls())
			{
				for (UInputMappingContext* CurrentContext : MobileExcludedMappingContexts)
				{
					Subsystem->AddMappingContext(CurrentContext, 0);
				}
			}
		}
	}
	
}

bool Amsc_vrPlayerController::ShouldUseTouchControls() const
{
	// are we on a mobile platform? Should we force touch?
	return SVirtualJoystick::ShouldDisplayTouchInterface() || bForceTouchControls;
}

void Amsc_vrPlayerController::UpdateInputMode()
{
	const bool Locked=IsWarehouseMenuOpen() || bObserverView || bWarehouseAlertCursor;
	if (Locked!=bWarehouseInputLocked)
	{
		SetIgnoreMoveInput(Locked); SetIgnoreLookInput(Locked);
		bWarehouseInputLocked=Locked;
		if (auto* PlayerCharacter=Cast<ACharacter>(GetPawn())) PlayerCharacter->GetCharacterMovement()->StopMovementImmediately();
	}
	bShowMouseCursor=IsWarehouseMenuOpen() || bObserverView || bWarehouseAlertCursor;
	if (IsMainMenu() && PlayWidget.IsValid())
	{
		FInputModeUIOnly Mode;SetInputMode(Mode);
	}
	else if (ExperimentWidget.IsValid())
	{
		FInputModeUIOnly Mode;Mode.SetWidgetToFocus(ExperimentWidget);SetInputMode(Mode);
	}
	else if (ComputerWidget.IsValid())
	{
		FInputModeUIOnly Mode;Mode.SetWidgetToFocus(ComputerWidget);SetInputMode(Mode);
	}
	else if (MenuWidget.IsValid() || bObserverView || bWarehouseAlertCursor)
	{
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		SetInputMode(Mode);
		if (GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->SetMouseCaptureMode(EMouseCaptureMode::NoCapture);
		if (bObserverView && !IsWarehouseMenuOpen() && FSlateApplication::IsInitialized()) FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
	else
	{
		SetInputMode(FInputModeGameOnly());
		if (GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->SetMouseCaptureMode(EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown);
		if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void Amsc_vrPlayerController::CloseWarehouseMenu()
{
	const bool bHadMenu=MenuWidget.IsValid();
	if (MenuWidget.IsValid() && GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(MenuWidget.ToSharedRef());
	MenuWidget.Reset();
	if (bHadMenu) SaveConfig();
	UpdateInputMode();
}

void Amsc_vrPlayerController::ToggleWarehouseMenu()
{
	if (IsMainMenu()) return;
	if (ExperimentWidget.IsValid()) { CloseWarehouseExperiments();return; }
	if (LayoutEditor && (LayoutEditor->bDragging || LayoutEditor->bMarqueeSelecting)) LayoutEditor->PointerUp(false);
	if (ConstructionEditor) ConstructionEditor->EndGesture(false);
	if (ComputerWidget.IsValid()) { CloseWarehouseComputer(); return; }
	if (!IsLocalController() || !GetWorld()->GetGameViewport()) return;
	if (MenuWidget.IsValid()) { CloseWarehouseMenu(); return; }
	if (auto* OperatorCharacter=Cast<Amsc_vrCharacter>(GetPawn())) OperatorCharacter->EndRemoteControl();
	OpenWarehouseSettings();
}

void Amsc_vrPlayerController::OpenWarehouseSettings()
{
	auto Panel=SNew(SVerticalBox);
	auto Text=[&](const FString& Label)
	{
		Panel->AddSlot().AutoHeight().Padding(8)[SNew(STextBlock).Font(WarehouseUIStyle::Font())
			.ColorAndOpacity(WarehouseUIStyle::Text).Text(FText::FromString(Label)).AutoWrapText(true)];
	};
	auto Button=[&](const FString& Label, TFunction<void()> Action)
	{
		Panel->AddSlot().AutoHeight().Padding(8,4)[SNew(SButton).IsFocusable(false).ContentPadding(10).TextStyle(&SettingsButtonText())
			.Text(FText::FromString(Label)).OnClicked_Lambda([Action]() { Action(); return FReply::Handled(); })];
	};
	Panel->AddSlot().AutoHeight().Padding(8)[SNew(STextBlock).Font(WarehouseUIStyle::Font(WarehouseUIStyle::TitleSize,true))
		.ColorAndOpacity(WarehouseUIStyle::Accent).Text(FText::FromString(TEXT("물류창고 · 설정 / 관찰")))];
	Button(TEXT("지게차 실시간 센서 화면"),[this]() { OpenAIViewSettings(); });
	Button(TEXT("그래픽 설정"),[this]() { OpenGraphicsSettings(); });
	const TWeakObjectPtr<UWarehouseOperationsSettings> VisitSettings=UWarehouseOperationsSettings::Find(this);
	const TActorIterator<AWarehouseShippingSystem> ShippingIt(GetWorld());
	if (VisitSettings.IsValid() && ShippingIt && !AWarehousePlayStage::IsPlay(this))
	{
		const TWeakObjectPtr<AWarehouseShippingSystem> Shipping=*ShippingIt;
		const FCheckBoxStyle* ToggleStyle=&FCoreStyle::Get().GetWidgetStyle<FCheckBoxStyle>("ToggleButtonCheckbox");
		auto Visits=SNew(SVerticalBox);
		Visits->AddSlot().AutoHeight().Padding(0,0,0,6)[SNew(STextBlock)
			.Font(WarehouseUIStyle::Font(18,true)).ColorAndOpacity(WarehouseUIStyle::Accent)
			.Text(FText::FromString(TEXT("트럭 방문 주기 · 1 느림 / 5 빠름")))];
		for (bool bInbound:{true,false})
		{
			auto Bar=SNew(SHorizontalBox);
			Bar->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,12,0)
				[SNew(STextBlock).Font(WarehouseUIStyle::Font(18)).Text(FText::FromString(bInbound ? TEXT("입고") : TEXT("출고")))];
			for (int32 Level=1;Level<=5;++Level)
				Bar->AddSlot().FillWidth(1).Padding(1)[SNew(SCheckBox).Style(ToggleStyle).HAlign(HAlign_Center).Padding(FMargin(6,4))
					.IsChecked_Lambda([VisitSettings,bInbound,Level]() { return VisitSettings.IsValid() && VisitSettings->GetTruckVisitLevel(bInbound)==Level ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([VisitSettings,bInbound,Level](ECheckBoxState State) { if (VisitSettings.IsValid() && State==ECheckBoxState::Checked) VisitSettings->SetTruckVisitLevel(bInbound,Level); })
					[SNew(STextBlock).Font(WarehouseUIStyle::Font(16,true)).Text(FText::AsNumber(Level))]];
			Bar->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(12,0,0,0)
				[SNew(SBox).WidthOverride(122)[SNew(STextBlock).Font(WarehouseUIStyle::Font(16)).Justification(ETextJustify::Right)
					.ColorAndOpacity(WarehouseUIStyle::Accent).Text_Lambda([Shipping,bInbound]()
					{
						if (!Shipping.IsValid()) return FText::GetEmpty();
						FNumberFormattingOptions SecondsFormat;SecondsFormat.MaximumFractionalDigits=1;
						return FText::Format(NSLOCTEXT("Warehouse", "TruckVisitSeconds", "{0}초"),FText::AsNumber(Shipping->GetTruckVisitInterval(bInbound),&SecondsFormat));
					})]];
			Visits->AddSlot().AutoHeight().Padding(0,2)[Bar];
		}
		Panel->AddSlot().AutoHeight().Padding(8,6)[SNew(SBorder).Padding(FMargin(12,8))
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(WarehouseUIStyle::Panel)[Visits]];
	}
	auto CargoResetResult=SNew(STextBlock).Font(WarehouseUIStyle::Font(16)).ColorAndOpacity(WarehouseUIStyle::Accent).AutoWrapText(true);
	Button(TEXT("물품 올바른 위치로 초기화"),[this,CargoResetResult]()
	{
		if (auto* Layout=AWarehouseLayoutEditor::Find(this))
		{
			Layout->ResetScatteredCargo();
			CargoResetResult->SetText(FText::FromString(Layout->Status));
		}
	});
	Panel->AddSlot().AutoHeight().Padding(8,0)[CargoResetResult];
	Text(TEXT("F1: 메뉴  |  Shift: 달리기  |  Ctrl: 앉기  |  E: 집기 / 적재\nG: 바라보는 지게차의 후방 3인칭 원격 조작 / 종료\n원격: W/S 전후진 · A/D 조향·자리 회전 · 좌클릭 포크 올림 · 우클릭 내림 · Space 제동\n마우스 이동: 지게차 주변 보기 · 종료하면 플레이어 1인칭 복귀\n관찰 진입 시 재배치 모드가 켜지며 시뮬레이션이 일시정지됩니다. 하단 버튼으로 재배치를 끄면 시뮬레이션이 재개됩니다."));
	Button(bObserverView ? TEXT("1인칭 캐릭터로 돌아가기") : TEXT("전지적 관찰 시점으로 전환"),[this]() { ToggleObserverView(); CloseWarehouseMenu(); });
	if(auto* Director=AWarehouseFocusDirector::Find(this))
	{
		Button(TEXT("지게차 명령"),[this]() {OpenForkliftCommands();});
		const TWeakObjectPtr<AWarehouseFocusDirector> Operations=Director;
		Panel->AddSlot().AutoHeight().Padding(8)[SNew(SCheckBox)
			.IsChecked_Lambda([Operations]() {return Operations.IsValid() && Operations->IsManualOperations() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;})
			.OnCheckStateChanged_Lambda([this,Operations](ECheckBoxState State)
			{
				if(Operations.IsValid()) {CloseWarehouseComputer();Operations->SetManualOperations(State==ECheckBoxState::Checked);}
			})[SNew(STextBlock).Font(WarehouseUIStyle::Font(18)).ColorAndOpacity(WarehouseUIStyle::Text).Text(FText::FromString(TEXT("모든 작업 수동으로 처리")))]];
		Text(TEXT("기본은 자동 운영입니다. 켜면 입고 검수·배송편·트럭 등 전체 업무 화면을 직접 사용하며, 이미 진행 중인 작업은 이어서 완료됩니다."));
	}
	Panel->AddSlot().AutoHeight().Padding(8)[SNew(STextBlock).Font(WarehouseUIStyle::Font()).ColorAndOpacity(WarehouseUIStyle::Accent)
		.Text_Lambda([this]() { return FText::FromString(FString::Printf(TEXT("시뮬레이션 배속: %d배 · 실제 처리 %.2f배 · 같은 물리 정확도"),SimulationClock ? SimulationClock->RequestedSpeed : 1,SimulationClock ? SimulationClock->AchievedSpeed : 1.f)); }).AutoWrapText(true)];
	for (int32 Speed:{1,2,4}) Button(FString::Printf(TEXT("시뮬레이션 %d배"),Speed),[this,Speed]() { SetSimulationSpeed(Speed); });
	Text(TEXT("관찰: WASD 평면 이동 · 휠 확대/축소 · 우클릭 드래그 회전\nSpace/Ctrl 축소/확대 · Shift 가속\n층 선택과 컨베이어 등 편집 도구는 하단 재배치 모음에 있습니다. 지붕은 관찰 중 투명해집니다. F1 메뉴에서 1인칭으로 복귀하세요."));
	Text(TEXT("마우스 감도 (0.2 ~ 3.0)"));
	Panel->AddSlot().AutoHeight().Padding(12)[SNew(SSlider).IsFocusable(false).Value((MouseSensitivity-.2f)/2.8f)
		.OnValueChanged_Lambda([this](float V) { MouseSensitivity=.2f+V*2.8f; })];
	Button(TEXT("설정 저장 · 메뉴 닫기"),[this]() { CloseWarehouseMenu(); });
	if (!AWarehousePlayStage::IsPlay(this))
	{
		auto Result=SNew(STextBlock).Font(WarehouseUIStyle::Font(16)).ColorAndOpacity(WarehouseUIStyle::Accent).AutoWrapText(true);
		Button(TEXT("진행 저장 후 나가기"),[this,Result]()
		{
			SaveConfig();
			if (auto* Session=GetGameInstance()->GetSubsystem<UWarehouseExperimentSubsystem>();Session && !Session->SaveSessionAndExit())
				Result->SetText(FText::FromString(Session->SessionMessage));
		});
		Panel->AddSlot().AutoHeight().Padding(8,0)[Result];
	}
	ShowSettingsPanel(Panel,680.f,.72f);
}

void Amsc_vrPlayerController::OpenGraphicsSettings()
{
	if (IsMainMenu() || !MenuWidget.IsValid() || !GetWorld()->GetGameViewport()) return;
	auto Panel=SNew(SVerticalBox);
	Panel->AddSlot().AutoHeight().Padding(8)[SNew(STextBlock).Font(WarehouseUIStyle::Font(WarehouseUIStyle::TitleSize,true))
		.ColorAndOpacity(WarehouseUIStyle::Accent).Text(FText::FromString(TEXT("그래픽 설정")))];
	Panel->AddSlot().AutoHeight().Padding(8)[SNew(STextBlock).Font(WarehouseUIStyle::Font())
		.Text_Lambda([this]() {return FText::FromString(FString::Printf(TEXT("시야각 (FOV) · %d°"),FMath::RoundToInt(ViewFOV)));})];
	Panel->AddSlot().AutoHeight().Padding(8,4,8,14)[SNew(SSlider).Value_Lambda([this]() {return (FMath::Clamp(ViewFOV,70.f,110.f)-70.f)/40.f;})
		.OnValueChanged_Lambda([this](float Value) {ViewFOV=FMath::RoundToFloat(70.f+Value*40.f);})];
	Panel->AddSlot().AutoHeight().Padding(8)[SNew(STextBlock).Font(WarehouseUIStyle::Font())
		.Text_Lambda([this]() {return FText::FromString(FString::Printf(TEXT("밝기 · %d%%"),FMath::RoundToInt((FMath::Clamp(BrightnessOffset,-2.f,2.f)+2.f)*25.f)));})];
	Panel->AddSlot().AutoHeight().Padding(8,4,8,14)[SNew(SSlider).Value_Lambda([this]() {return (FMath::Clamp(BrightnessOffset,-2.f,2.f)+2.f)/4.f;})
		.OnValueChanged_Lambda([this](float Value) {BrightnessOffset=Value*4.f-2.f;})];
	Panel->AddSlot().AutoHeight().Padding(8,4)[SNew(SButton).IsFocusable(false).ContentPadding(10).TextStyle(&SettingsButtonText())
		.Text_Lambda([]() { const int32 Q=GEngine->GetGameUserSettings()->GetOverallScalabilityLevel(); return FText::FromString(FString::Printf(TEXT("그래픽 품질: %s (클릭하여 변경)"),Q<0 ? TEXT("사용자 지정") : *FString::FromInt(Q))); })
		.OnClicked_Lambda([]() { auto* S=GEngine->GetGameUserSettings(); S->SetOverallScalabilityLevel((S->GetOverallScalabilityLevel()+1)%4); S->ApplySettings(false); return FReply::Handled(); })];
	Panel->AddSlot().AutoHeight().Padding(8,4)[SNew(SButton).IsFocusable(false).ContentPadding(10).TextStyle(&SettingsButtonText())
		.Text_Lambda([]() { return FText::FromString(GEngine->GetGameUserSettings()->IsVSyncEnabled() ? TEXT("수직 동기화: 켜짐") : TEXT("수직 동기화: 꺼짐")); })
		.OnClicked_Lambda([]() { auto* S=GEngine->GetGameUserSettings(); S->SetVSyncEnabled(!S->IsVSyncEnabled()); S->ApplySettings(false); return FReply::Handled(); })];
	Panel->AddSlot().AutoHeight().Padding(8,12,8,4)[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[SNew(SButton).IsFocusable(false).ContentPadding(10).TextStyle(&SettingsButtonText())
			.Text(FText::FromString(TEXT("설정으로 돌아가기"))).OnClicked_Lambda([this]() {OpenWarehouseSettings();return FReply::Handled();})]
		+SHorizontalBox::Slot().FillWidth(1)[SNew(SButton).IsFocusable(false).ContentPadding(10).TextStyle(&SettingsButtonText())
			.Text(FText::FromString(TEXT("저장하고 닫기"))).OnClicked_Lambda([this]() {CloseWarehouseMenu();return FReply::Handled();})]];
	ShowSettingsPanel(Panel,540.f,.35f);
}

void Amsc_vrPlayerController::ShowSettingsPanel(const TSharedRef<SWidget>& Panel,float Width,float OverlayOpacity)
{
	auto* Viewport=GetWorld()->GetGameViewport();
	if (MenuWidget.IsValid()) Viewport->RemoveViewportWidgetContent(MenuWidget.ToSharedRef());
	MenuWidget=SNew(SBorder).HAlign(HAlign_Center).VAlign(VAlign_Center)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0,0,0,OverlayOpacity))
		[SNew(SBox).WidthOverride(Width).MaxDesiredHeight(760)
			[SNew(SBorder).Padding(WarehouseUIStyle::PanelPadding).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(WarehouseUIStyle::Panel)
				[SNew(SScrollBox)+SScrollBox::Slot()[Panel]]]];
	Viewport->AddViewportWidgetContent(MenuWidget.ToSharedRef(),100);
	UpdateInputMode();
}

static FString SensorPanelVehicleKey(const AWarehouseForklift& Vehicle)
{
	const UWorld* World = Vehicle.GetWorld();
	return UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) + TEXT(":") + Vehicle.GetPathName(World);
}

void Amsc_vrPlayerController::ApplyAIViewSettings()
{
	UAgvLocalizationSubsystem* Views=GetWorld() ? GetWorld()->GetSubsystem<UAgvLocalizationSubsystem>() : nullptr;
	if (!Views) return;
	TArray<AWarehouseForklift*> Selected;
	for (TActorIterator<AWarehouseForklift> It(GetWorld()); It; ++It)
		if (AIVehicleSelection.Contains(SensorPanelVehicleKey(**It))) Selected.Add(*It);
	if (bShowForklift1AIView)
		if (const auto* Legacy = Views->FindPanelVehicle(1)) Selected.AddUnique(Legacy->GetForklift());
	if (bShowForklift2AIView)
		if (const auto* Legacy = Views->FindPanelVehicle(2)) Selected.AddUnique(Legacy->GetForklift());
	Views->SetVehiclePanels(Selected);
	Views->SetPanel3D(bAIViewFirstPerson);
	Views->SetPanelMap(bAIViewMapLines);
	Views->SetPanelFront(bAIViewForkSide);
	Views->SetPanelAccumulate(bAIViewAccumulate);
}

bool Amsc_vrPlayerController::SetAIVehiclePanel(AWarehouseForklift* Vehicle, bool bVisible)
{
	if (!IsLocalController() || !IsValid(Vehicle) || Vehicle->GetWorld() != GetWorld()) return false;
	auto* Views = GetWorld()->GetSubsystem<UAgvLocalizationSubsystem>();
	if (!Views) return false;
	if (Views->IsVehiclePanelVisible(Vehicle) == bVisible) return true;
	if (bVisible && Views->GetVehiclePanelCount() >= UAgvLocalizationSubsystem::MaxVehiclePanels) return false;
	if (bShowForklift1AIView || bShowForklift2AIView)
	{
		for (TActorIterator<AWarehouseForklift> It(GetWorld()); It; ++It)
			if (Views->IsVehiclePanelVisible(*It)) AIVehicleSelection.AddUnique(SensorPanelVehicleKey(**It));
		bShowForklift1AIView = bShowForklift2AIView = false;
	}
	const FString Key = SensorPanelVehicleKey(*Vehicle);
	if (bVisible) AIVehicleSelection.AddUnique(Key);
	else AIVehicleSelection.Remove(Key);
	ApplyAIViewSettings();
	return Views->IsVehiclePanelVisible(Vehicle) == bVisible;
}

void Amsc_vrPlayerController::OpenAIViewSettings()
{
	// A separate window in place of the F1 menu; closing it (button, F1 or Esc) goes through the same menu path and saves.
	if (!IsLocalController() || !GetWorld()->GetGameViewport()) return;
	auto* Views = GetWorld()->GetSubsystem<UAgvLocalizationSubsystem>();
	if (!Views) return;
	ApplyAIViewSettings();
	static const FTextBlockStyle ButtonText=FTextBlockStyle(FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
		.SetFont(WarehouseUIStyle::Font()).SetColorAndOpacity(WarehouseUIStyle::Text);
	auto Panel=SNew(SVerticalBox);
	Panel->AddSlot().AutoHeight().Padding(8)[SNew(STextBlock).Font(WarehouseUIStyle::Font(WarehouseUIStyle::TitleSize,true))
		.ColorAndOpacity(WarehouseUIStyle::Accent).Text(FText::FromString(TEXT("지게차 실시간 센서 화면 설정")))];
	Panel->AddSlot().AutoHeight().Padding(8)[SNew(STextBlock).Font(WarehouseUIStyle::Font()).ColorAndOpacity(WarehouseUIStyle::Text).AutoWrapText(true)
		.Text(FText::FromString(TEXT("표시할 지게차를 최대 4대 선택하세요. 초록은 지도와 일치한 점, 주황은 지도에 없는 관측점, 파랑은 계획 경로입니다.")))];
	Panel->AddSlot().AutoHeight().Padding(8,4)[SNew(STextBlock).Font(WarehouseUIStyle::Font(18,true)).ColorAndOpacity(WarehouseUIStyle::Accent)
		.Text_Lambda([Views]() { return FText::FromString(FString::Printf(TEXT("선택 %d / %d대"),Views->GetVehiclePanelCount(),UAgvLocalizationSubsystem::MaxVehiclePanels)); })];
	TArray<AWarehouseForklift*> Vehicles;
	TMap<FString,int32> NameCounts;
	for (TActorIterator<AWarehouseForklift> It(GetWorld()); It; ++It)
	{
		Vehicles.Add(*It);
		++NameCounts.FindOrAdd(It->VehicleName);
	}
	Vehicles.Sort([](const AWarehouseForklift& A,const AWarehouseForklift& B) {
		return A.VehicleName == B.VehicleName ? A.GetName() < B.GetName() : A.VehicleName < B.VehicleName;
	});
	if (Vehicles.IsEmpty())
		Panel->AddSlot().AutoHeight().Padding(8)[SNew(STextBlock).Font(WarehouseUIStyle::Font(18)).Text(FText::FromString(TEXT("현재 맵에 지게차가 없습니다.")))];
	else
	{
		auto List = SNew(SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::InstantScroll);
		for (AWarehouseForklift* Vehicle : Vehicles)
		{
			const TWeakObjectPtr<AWarehouseForklift> WeakVehicle(Vehicle);
			const FString Label = Vehicle->VehicleName.IsEmpty() ? Vehicle->GetName() : NameCounts.FindRef(Vehicle->VehicleName)>1 ?
				Vehicle->VehicleName + TEXT(" · ") + Vehicle->GetName() : Vehicle->VehicleName;
			List->AddSlot().Padding(2,5,12,5)[SNew(SCheckBox)
				.IsChecked_Lambda([Views,WeakVehicle]() { return Views->IsVehiclePanelVisible(WeakVehicle.Get()) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.IsEnabled_Lambda([Views,WeakVehicle]() { return WeakVehicle.IsValid() && (Views->IsVehiclePanelVisible(WeakVehicle.Get()) || Views->GetVehiclePanelCount()<UAgvLocalizationSubsystem::MaxVehiclePanels); })
				.OnCheckStateChanged_Lambda([this,WeakVehicle](ECheckBoxState State) { SetAIVehiclePanel(WeakVehicle.Get(),State==ECheckBoxState::Checked); })
				[SNew(STextBlock).Font(WarehouseUIStyle::Font(18)).ColorAndOpacity(WarehouseUIStyle::Text).AutoWrapText(true).Text(FText::FromString(Label))]];
		}
		Panel->AddSlot().AutoHeight().Padding(8,4)[SNew(SBox).MaxDesiredHeight(172.f)[List]];
	}
	auto Check=[&](const FString& Label,bool Amsc_vrPlayerController::* Field)
	{
		Panel->AddSlot().AutoHeight().Padding(8,6)[SNew(SCheckBox)
			.IsChecked_Lambda([this,Field]() { return this->*Field ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this,Field](ECheckBoxState State) { this->*Field=State==ECheckBoxState::Checked;ApplyAIViewSettings(); })
			[SNew(STextBlock).Font(WarehouseUIStyle::Font(18)).ColorAndOpacity(WarehouseUIStyle::Text).Text(FText::FromString(Label))]];
	};
	Check(TEXT("1인칭 시점 (끄면 위에서 본 평면)"),&Amsc_vrPlayerController::bAIViewFirstPerson);
	Check(TEXT("1인칭을 포크 쪽(전면)에서 보기 (끄면 차체 뒤쪽)"),&Amsc_vrPlayerController::bAIViewForkSide);
	Check(TEXT("평면 보기를 누적 미니맵으로 (끄면 지금 스캔만)"),&Amsc_vrPlayerController::bAIViewAccumulate);
	Check(TEXT("사전 지도 선도 함께 표시 (비교용)"),&Amsc_vrPlayerController::bAIViewMapLines);
	Panel->AddSlot().AutoHeight().Padding(8,4)[SNew(SButton).IsFocusable(false).ContentPadding(10).TextStyle(&ButtonText)
		.Text(FText::FromString(TEXT("저장 · 닫기"))).OnClicked_Lambda([this]() { CloseWarehouseMenu();return FReply::Handled(); })];
	ShowSettingsPanel(Panel,560.f,.45f);
}

void Amsc_vrPlayerController::ToggleObserverView()
{
	if (IsMainMenu()) return;
	if (const auto* Experiment=GetGameInstance() ? GetGameInstance()->GetSubsystem<UWarehouseExperimentSubsystem>() : nullptr;Experiment && (Experiment->bBatchRunning || Experiment->bLoading)) return;
	if (ExperimentWidget.IsValid()) CloseWarehouseExperiments();
	if (ComputerWidget.IsValid()) CloseWarehouseComputer();
	if (!GetPawn()) return;
	if (auto* OperatorCharacter=Cast<Amsc_vrCharacter>(GetPawn())) OperatorCharacter->EndRemoteControl();
	if (!bObserverView)
	{
		if (!IsValid(ObserverCamera)) ObserverCamera=GetWorld()->SpawnActor<ACameraActor>();
		if (!ObserverCamera) return;
		ObserverCamera->GetCameraComponent()->SetFieldOfView(ViewFOV);
		ObserverCamera->GetCameraComponent()->bConstrainAspectRatio=false;
        // An overview needs a neutral, sharp camera, independent of cinematic lens effects.
        auto& PP=ObserverCamera->GetCameraComponent()->PostProcessSettings;
        PP.bOverride_VignetteIntensity=true; PP.VignetteIntensity=0.f;
        PP.bOverride_FilmGrainIntensity=true; PP.FilmGrainIntensity=0.f;
        PP.bOverride_SceneFringeIntensity=true; PP.SceneFringeIntensity=0.f;
        PP.bOverride_MotionBlurAmount=true; PP.MotionBlurAmount=0.f;
        PP.bOverride_DepthOfFieldFstop=true; PP.DepthOfFieldFstop=32.f;
        PP.bOverride_BloomIntensity=true; PP.BloomIntensity=0.f;
        PP.bOverride_AutoExposureBias=true; PP.AutoExposureBias=-2.f;
        ObserverCamera->GetCameraComponent()->PostProcessBlendWeight=1.f;
		bObserverView=true;
		if (ObserverFloor<0) ObserverFloor=LastLayoutFloor;
		SetObserverRoofVisibility(true);
		FrameWarehouse();
		ObserverFocus.Z=ObserverFloor*400.f+100.f;
		UpdateObserverCamera();
		SetViewTarget(ObserverCamera);
		SetLayoutEditing(true);
	}
	else
	{
		SetLayoutEditing(false);
		bObserverView=false;
		if (ObserverWallFade) ObserverWallFade->Restore();
		SetObserverRoofVisibility(false);
		SetViewTarget(GetPawn());
	}
	if (auto* PlayerCharacter=Cast<Amsc_vrCharacter>(GetPawn())) PlayerCharacter->SetObserverPresentation(bObserverView);
	UpdateInputMode();
}

void Amsc_vrPlayerController::FrameWarehouse()
{
	if (!IsValid(ObserverCamera)) return;
	FBox Bounds(ForceInit);
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		if (It->ActorHasTag(TEXT("ObserverArea"))) Bounds+=It->GetComponentsBoundingBox(true);
	if (!Bounds.IsValid)
		for (TActorIterator<AWarehousePallet> It(GetWorld()); It; ++It) Bounds+=It->GetActorLocation();
	if (!Bounds.IsValid) Bounds=FBox(GetPawn()->GetActorLocation()-FVector(2000,2000,0),GetPawn()->GetActorLocation()+FVector(2000,2000,700));
	// Include building height so the raised racks and wall tops also fit the view.
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		if (It->ActorHasTag(TEXT("ObserverRoof")))
			Bounds.Max.Z=FMath::Max(Bounds.Max.Z,It->GetComponentsBoundingBox(true).Max.Z);
	ObserverFocus=Bounds.GetCenter();
	ObserverRotation=FRotator(-70,90,0);
	int32 Width=0,Height=0; GetViewportSize(Width,Height);
	const float Aspect=Height>0 ? float(Width)/Height : 16.f/9.f;
	const float TanHorizontal=FMath::Tan(FMath::DegreesToRadians(ViewFOV*.5f));
	const float TanVertical=TanHorizontal/Aspect;
	const FRotationMatrix Axes(ObserverRotation);
	ObserverDistance=700.f;
	// Fit each corner in camera space, rather than fitting an oversized bounding sphere.
	for (int32 Corner=0; Corner<8; ++Corner)
	{
		const FVector Point((Corner&1) ? Bounds.Max.X : Bounds.Min.X,
			(Corner&2) ? Bounds.Max.Y : Bounds.Min.Y,(Corner&4) ? Bounds.Max.Z : Bounds.Min.Z);
		const FVector Offset=Point-ObserverFocus;
		const float Depth=FVector::DotProduct(Offset,Axes.GetUnitAxis(EAxis::X));
		const float Horizontal=FMath::Abs(FVector::DotProduct(Offset,Axes.GetUnitAxis(EAxis::Y)))/TanHorizontal;
		const float Vertical=FMath::Abs(FVector::DotProduct(Offset,Axes.GetUnitAxis(EAxis::Z)))/TanVertical;
		ObserverDistance=FMath::Max(ObserverDistance,FMath::Max(Horizontal,Vertical)-Depth);
	}
	ObserverDistance=FMath::Clamp(ObserverDistance*1.1f,700.f,18000.f);
	UpdateObserverCamera();
}

void Amsc_vrPlayerController::SetObserverFloor(int32 Floor)
{
 if (Floor < -1 || Floor > 3) return;
 if (FSlateApplication::IsInitialized()) FSlateApplication::Get().DismissAllMenus();
 if (ConstructionEditor)
 {
  if (Floor!=ObserverFloor && (ConstructionEditor->bHasPendingTiles || ConstructionEditor->bDragging)) ConstructionEditor->CancelPendingTiles();
  else ConstructionEditor->EndGesture(false);
  if (Floor<0) ConstructionEditor->SetActive(false);
  else if (ConstructionEditor->bActive && ConstructionEditor->IsFloorTarget())
   ConstructionEditor->SetTarget(EWarehouseConstructionTarget(Floor));
  else if (ConstructionEditor->bActive && ConstructionEditor->Target==EWarehouseConstructionTarget::Stairs && Floor>0)
   ConstructionEditor->SetStairFloor(Floor);
 }
 if (!bObserverView) ToggleObserverView();
 SetObserverRoofVisibility(false);
 ObserverFloor=Floor;
 if (Floor>=0) LastLayoutFloor=Floor;
 if (LayoutEditor && LayoutEditor->bEditing) LayoutEditor->SetEditing(Floor>=0,Floor);
 SetObserverRoofVisibility(true);
 FrameWarehouse();
 if (Floor>=0) { ObserverFocus.Z=Floor*400.f+100.f; UpdateObserverCamera(); }
 UpdateInputMode();
}

bool Amsc_vrPlayerController::SetSimulationSpeed(int32 Multiplier)
{
 if (const auto* Experiment=GetGameInstance() ? GetGameInstance()->GetSubsystem<UWarehouseExperimentSubsystem>() : nullptr;Experiment && (Experiment->bBatchRunning || Experiment->bLoading)) return false;
 return SimulationClock && SimulationClock->SetSpeed(Multiplier);
}
void Amsc_vrPlayerController::OpenWarehouseExperiments()
{
 if (AWarehousePlayStage::Find(this)) return;
 if (!IsLocalController() || !GetWorld()->GetGameViewport() || ExperimentWidget.IsValid()) return;
 if (LayoutEditor && (LayoutEditor->bDragging || LayoutEditor->bMarqueeSelecting)) LayoutEditor->PointerUp(false);
 if (ConstructionEditor) ConstructionEditor->EndGesture(false);
 if (ComputerWidget.IsValid()) CloseWarehouseComputer();
 if (MenuWidget.IsValid()) CloseWarehouseMenu();
 ExperimentWidget=MakeWarehouseExperimentPanel(this,true);
 GetWorld()->GetGameViewport()->AddViewportWidgetContent(ExperimentWidget.ToSharedRef(),260);
 UpdateInputMode();
 if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetKeyboardFocus(ExperimentWidget);
}
void Amsc_vrPlayerController::CloseWarehouseExperiments()
{
 if (!ExperimentWidget.IsValid()) return;
 if (!bWarehouseEndingPlay)
  if (auto* Experiment=GetGameInstance() ? GetGameInstance()->GetSubsystem<UWarehouseExperimentSubsystem>() : nullptr;Experiment && (Experiment->bBatchRunning || Experiment->bLoading))
  { Experiment->LastMessage=TEXT("실험 중에는 '실험 중지' 버튼을 먼저 눌러야 일반 조작으로 돌아갈 수 있습니다.");return; }
 if (GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(ExperimentWidget.ToSharedRef());
 ExperimentWidget.Reset();UpdateInputMode();
}
void Amsc_vrPlayerController::ToggleLayoutEditing()
{ SetLayoutEditing(!IsLayoutEditing()); }
bool Amsc_vrPlayerController::IsLayoutEditing() const
{ return LayoutEditor && LayoutEditor->bEditing; }
void Amsc_vrPlayerController::SetLayoutEditing(bool Enabled)
{
 if (Enabled)
  if (const auto* Experiment=GetGameInstance() ? GetGameInstance()->GetSubsystem<UWarehouseExperimentSubsystem>() : nullptr;Experiment && (Experiment->bBatchRunning || Experiment->bLoading)) return;
 if (!LayoutEditor) return;
 if (Enabled && !bObserverView) { ToggleObserverView();return; }
 if (Enabled==LayoutEditor->bEditing) { UpdateInputMode();return; }
 if (FSlateApplication::IsInitialized()) FSlateApplication::Get().DismissAllMenus();
 if (ConstructionEditor) ConstructionEditor->SetActive(false);
 if (LayoutEditor->bDragging || LayoutEditor->bMarqueeSelecting) LayoutEditor->PointerUp(false);
 if (Enabled && ObserverFloor<0) SetObserverFloor(LastLayoutFloor);
 LayoutEditor->SetEditing(Enabled,ObserverFloor>=0 ? ObserverFloor : LastLayoutFloor);
 UpdateInputMode();
}
void Amsc_vrPlayerController::SetConstructionEditing(bool Enabled)
{
 if (Enabled && AWarehousePlayStage::Find(this)) return;
 if (Enabled)
  if (const auto* Experiment=GetGameInstance() ? GetGameInstance()->GetSubsystem<UWarehouseExperimentSubsystem>() : nullptr;Experiment && (Experiment->bBatchRunning || Experiment->bLoading)) return;
 if (!ConstructionEditor || !LayoutEditor) return;
 if (Enabled && !LayoutEditor->bEditing) ToggleLayoutEditing();
 if (LayoutEditor->bDragging || LayoutEditor->bMarqueeSelecting) LayoutEditor->PointerUp(false);
 if (Enabled) LayoutEditor->ClearSelection();
 ConstructionEditor->SetActive(Enabled);
 if (FSlateApplication::IsInitialized()) FSlateApplication::Get().DismissAllMenus();
 UpdateInputMode();
}
void Amsc_vrPlayerController::SetLayoutCategory(int32 CategoryIndex)
{ if (LayoutEditor && CategoryIndex>=0 && CategoryIndex<=int32(EWarehouseLayoutCategory::Conveyor)) { SetConstructionEditing(false);LayoutEditor->SetCategory(EWarehouseLayoutCategory(CategoryIndex)); } }
void Amsc_vrPlayerController::SetLayoutAction(int32 ActionIndex)
{ if (LayoutEditor && ActionIndex>=0 && ActionIndex<=int32(EWarehouseLayoutAction::Add)) { SetConstructionEditing(false);LayoutEditor->SetAction(EWarehouseLayoutAction(ActionIndex)); } }

bool Amsc_vrPlayerController::OpenLayoutRotationMenu(FVector2D ScreenPosition)
{
 if (!bObserverView || IsWarehouseMenuOpen() || (ConstructionEditor && ConstructionEditor->bActive) || !LayoutEditor || !LayoutEditor->CanRotateSelection() ||
     ScreenPosition.ContainsNaN() || !LayoutCanvas.IsValid() || !FSlateApplication::IsInitialized()) return false;
 auto Menu=SNew(SVerticalBox);
 const TWeakObjectPtr<Amsc_vrPlayerController> MenuOwner(this);
 for (int32 Side=0;Side<2;++Side)
  Menu->AddSlot().AutoHeight().Padding(2)[SNew(SButton).IsFocusable(true).ContentPadding(FMargin(16,10))
   .IsEnabled_Lambda([MenuOwner]() { return MenuOwner.IsValid() && MenuOwner->LayoutEditor && MenuOwner->LayoutEditor->CanRotateSelection(); })
   .OnClicked_Lambda([MenuOwner,Side]() { if (MenuOwner.IsValid()) MenuOwner->RotateLayoutSelection(Side==0 ? -90.f : 90.f);return FReply::Handled(); })
   [SNew(STextBlock).Font(WarehouseUIStyle::Font()).ColorAndOpacity(WarehouseUIStyle::Text)
    .Text(FText::FromString(Side==0 ? TEXT("좌측으로 90도 회전") : TEXT("우측으로 90도 회전")))]];
 Menu->AddSlot().AutoHeight().Padding(2,6,2,2)[SNew(SButton).IsFocusable(true).ContentPadding(FMargin(16,10))
  .IsEnabled_Lambda([MenuOwner]() { return MenuOwner.IsValid() && MenuOwner->LayoutEditor && MenuOwner->LayoutEditor->CanRotateSelection(); })
  .ToolTipText(FText::FromString(TEXT("선택한 요소를 삭제합니다. 상자는 보류된 물류에 보관됩니다.")))
  .OnClicked_Lambda([MenuOwner]() { if (MenuOwner.IsValid()) MenuOwner->DeleteLayoutSelection();return FReply::Handled(); })
  [SNew(STextBlock).Font(WarehouseUIStyle::Font()).ColorAndOpacity(WarehouseUIStyle::Warning)
   .Text(FText::FromString(TEXT("선택한 요소 삭제")))]];
 if (LayoutEditor->CanConnectSelectedConveyors())
  Menu->AddSlot().AutoHeight().Padding(2)[SNew(SButton).IsFocusable(true).ContentPadding(FMargin(16,10))
   .OnClicked_Lambda([MenuOwner]() { if (MenuOwner.IsValid() && MenuOwner->LayoutEditor) { MenuOwner->LayoutEditor->ConnectSelectedConveyors();FSlateApplication::Get().DismissAllMenus(); }return FReply::Handled(); })
   [SNew(STextBlock).Font(WarehouseUIStyle::Font()).ColorAndOpacity(WarehouseUIStyle::Accent).Text(FText::FromString(TEXT("컨베이어 연결 · 첫 출구 → 두 번째 입구")))]];
 const auto Content=SNew(SBorder).Padding(4).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
  .BorderBackgroundColor(WarehouseUIStyle::Panel)[Menu];
 FSlateApplication::Get().DismissAllMenus();
 return FSlateApplication::Get().PushMenu(LayoutCanvas.ToSharedRef(),FWidgetPath(),Content,ScreenPosition,
  FPopupTransitionEffect::ContextMenu,true,FVector2D::ZeroVector,EPopupMethod::UseCurrentWindow).IsValid();
}

bool Amsc_vrPlayerController::RotateLayoutSelection(float DeltaYawDegrees)
{
 if (FSlateApplication::IsInitialized()) FSlateApplication::Get().DismissAllMenus();
 if (!bObserverView || IsWarehouseMenuOpen() || !LayoutEditor) return false;
 const bool Accepted=LayoutEditor->RotateSelection(DeltaYawDegrees);
 SetObserverRoofVisibility(false);SetObserverRoofVisibility(true);
 return Accepted;
}

bool Amsc_vrPlayerController::DeleteLayoutSelection()
{
 if (FSlateApplication::IsInitialized()) FSlateApplication::Get().DismissAllMenus();
 if (!bObserverView || IsWarehouseMenuOpen() || !LayoutEditor || !LayoutEditor->CanRotateSelection()) return false;
 const bool Accepted=LayoutEditor->DeleteSelection();
 if (Accepted) { SetObserverRoofVisibility(false);SetObserverRoofVisibility(true); }
 return Accepted;
}
bool Amsc_vrPlayerController::ConfigureLayoutConveyor(int32 Field,float Value)
{
 if (!bObserverView || IsWarehouseMenuOpen() || !LayoutEditor || (ConstructionEditor && ConstructionEditor->bActive) || Field<0 || Field>5 || !FMath::IsFinite(Value)) return false;
 const auto* Conveyor=LayoutEditor->GetSelectedConveyor();if (!Conveyor) return false;
 float Values[]={Conveyor->GetActorRotation().Yaw,Conveyor->GetActorRotation().Pitch,float(Conveyor->GetActorLocation().Z),Conveyor->LengthCm,Conveyor->WidthCm,Conveyor->SpeedCm};
 Values[Field]=Value;const bool Accepted=LayoutEditor->ConfigureSelectedConveyor(Values[0],Values[1],Values[2],Values[3],Values[4],Values[5]);
 SetObserverRoofVisibility(false);SetObserverRoofVisibility(true);return Accepted;
}

void Amsc_vrPlayerController::SetObserverRoofVisibility(bool Hide)
{
	CSV_SCOPED_TIMING_STAT(Warehouse,ObserverVisibility);
	TSet<TWeakObjectPtr<AActor>> Owned;
	for (const auto& Actor:ObserverHiddenRoofs) Owned.Add(Actor);
	if (Hide)
	{
		TSet<TWeakObjectPtr<AActor>> Wanted;
		TSet<AActor*> AlreadyHidden;
		for (AActor* Actor:HiddenActors) AlreadyHidden.Add(Actor);
        for (TActorIterator<AActor> It(GetWorld()); It; ++It)
        {
            const bool Dynamic=It->IsA<AWarehouseForklift>() || It->IsA<AWarehousePallet>() || It->IsA<AWarehouseCargo>();
            bool Above=ObserverFloor>=0 && (Dynamic ? It->GetActorLocation().Z>=(ObserverFloor+1)*400.f-1.f :
                ((ObserverFloor<1 && It->ActorHasTag(TEXT("WarehouseFloor1"))) ||
                 (ObserverFloor<2 && It->ActorHasTag(TEXT("WarehouseFloor2"))) ||
                 (ObserverFloor<3 && It->ActorHasTag(TEXT("WarehouseFloor3")))));
            if (Above && !Dynamic)
            {
                FVector Center,Extent;It->GetActorBounds(false,Center,Extent);
                // Upper decks are hidden, but columns rooted in the observed
                // floor remain visible as the real obstacles they still are.
                if (Extent.Z>50.f && Center.Z-Extent.Z<=ObserverFloor*400.f+10.f) Above=false;
            }
            if (Above || It->ActorHasTag(TEXT("ObserverRoof")))
            {
                Wanted.Add(TWeakObjectPtr<AActor>(*It));
                if (!AlreadyHidden.Contains(*It))
                {
                    HiddenActors.Add(*It);
                    AlreadyHidden.Add(*It);
                    ObserverHiddenRoofs.Add(*It);
                }
            }
        }
		// A floor refresh changes only membership. Keep other systems' hidden
		// actors and avoid remove/re-add searches for every roof on every scan.
		HiddenActors.RemoveAll([&](const AActor* Actor)
		{
			const TWeakObjectPtr<AActor> Key(const_cast<AActor*>(Actor));
			return Owned.Contains(Key) && !Wanted.Contains(Key);
		});
		ObserverHiddenRoofs.RemoveAll([&](const TWeakObjectPtr<AActor>& Actor){return !Actor.IsValid() || !Wanted.Contains(Actor);});
	}
	else
	{
		HiddenActors.RemoveAll([&](const AActor* Actor){return Owned.Contains(TWeakObjectPtr<AActor>(const_cast<AActor*>(Actor)));});
		ObserverHiddenRoofs.Reset();
	}
}

void Amsc_vrPlayerController::UpdateObserverCamera()
{
	if (IsValid(ObserverCamera)) ObserverCamera->SetActorLocationAndRotation(
		ObserverFocus-ObserverRotation.Vector()*ObserverDistance,ObserverRotation);
}

void Amsc_vrPlayerController::PlayerTick(float Dt)
{
	Super::PlayerTick(Dt);
	if (ObserverWallFade) ObserverWallFade->Update(this,bObserverView);
	const double ObserverNow=FPlatformTime::Seconds();
	const float CameraDt=ObserverLastWall>0 ? float(FMath::Clamp(ObserverNow-ObserverLastWall,0.,.05)) : 1.f/60.f;
	ObserverLastWall=ObserverNow;
	if (IsLocalPlayerController() && ObserverNow>=NextTransportOutlineUpdate)
	{
		NextTransportOutlineUpdate=ObserverNow+.2;
		TransportVisualizer->Update();
	}
	if (ComputerWidget.IsValid() && (!IsValid(ActiveComputer) || !ActiveComputer->CanUse())) CloseWarehouseComputer();
	UpdateEmergencyAlerts(Dt);
	MouseSensitivity=FMath::Clamp(MouseSensitivity,.2f,3.f);
	ViewFOV=FMath::Clamp(ViewFOV,70.f,110.f);
	if (GetPawn()) if (auto* Camera=GetPawn()->FindComponentByClass<UCameraComponent>()) Camera->SetFieldOfView(ViewFOV);
	if (!bObserverView || !IsValid(ObserverCamera)) return;
    if (ObserverFloor>=0)
    {
        ObserverVisibilityElapsed+=Dt;
        if (ObserverVisibilityElapsed>=.25f)
        {
            ObserverVisibilityElapsed=0;
            SetObserverRoofVisibility(true);
        }
    }
	ObserverCamera->GetCameraComponent()->SetFieldOfView(ViewFOV);
	if (MenuWidget.IsValid() || !GetWorld()->GetGameViewport() || !GetWorld()->GetGameViewport()->Viewport || !GetWorld()->GetGameViewport()->Viewport->HasFocus()) return;
	// Layout gestures are handled by the Slate canvas, including while paused.
	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().AnyMenusVisible()) return;
	float X=0,Y=0; GetInputMouseDelta(X,Y);
	if (IsInputKeyDown(EKeys::RightMouseButton) && !(ConstructionEditor && ConstructionEditor->bActive) && !(LayoutEditor && LayoutEditor->bEditing && LayoutEditor->CanRotateSelection()))
	{
		ObserverRotation.Yaw+=X*MouseSensitivity*.2f;
		ObserverRotation.Pitch=FMath::Clamp(ObserverRotation.Pitch-Y*MouseSensitivity*.2f,-85.f,-45.f);
	}
	const float Forward=float(IsInputKeyDown(EKeys::W))-float(IsInputKeyDown(EKeys::S));
	const float Right=float(IsInputKeyDown(EKeys::D))-float(IsInputKeyDown(EKeys::A));
	const float Zoom=float(IsInputKeyDown(EKeys::SpaceBar))-float(IsInputKeyDown(EKeys::LeftControl));
	const float Speed=FMath::Clamp(ObserverDistance*.35f,450.f,3500.f)*(IsInputKeyDown(EKeys::LeftShift) ? 3.f : 1.f);
	const FRotator Flat(0,ObserverRotation.Yaw,0);
	const FVector Direction=Flat.Vector()*Forward+FRotationMatrix(Flat).GetUnitAxis(EAxis::Y)*Right;
	ObserverFocus+=Direction.GetClampedToMaxSize(1.f)*CameraDt*Speed;
	ObserverDistance=FMath::Clamp((ObserverDistance+Zoom*CameraDt*Speed)*FMath::Pow(.85f,GetInputAnalogKeyState(EKeys::MouseWheelAxis)),700.f,18000.f);
	UpdateObserverCamera();
}

FText Amsc_vrPlayerController::GetCargoReadout() const
{
 if (IsWarehouseMenuOpen() || (bObserverView && !IsLayoutEditing()) || !PlayerCameraManager || !GetPawn()) return FText::GetEmpty();
 if (auto* OperatorCharacter=Cast<Amsc_vrCharacter>(GetPawn()))
  if (OperatorCharacter->GetRemoteForklift())
   return FText::FromString(TEXT("W/S 전후진 · A/D 조향·제자리 회전 · 좌클릭 포크 올림 · 우클릭 내림\n마우스 둘러보기 · Space 제동 · G 원격 조작 종료"));
 if (auto* OperatorCharacter=Cast<Amsc_vrCharacter>(GetPawn()))
 {
  // E prioritizes the elevator panel even while carrying cargo.
  if (!bObserverView)
   if (auto* Elevator=Cast<AWarehouseElevator>(OperatorCharacter->GetInteractionTarget()))
    return FText::FromString(Elevator->GetHumanInteractionText(OperatorCharacter));
  if (auto* Cargo=Cast<AWarehouseCargo>(OperatorCharacter->GetHeldCargo()))
   return OperatorCharacter->IsPlacingCargo() ? FText::FromString(Cargo->GetCargoDescription().ToString()+TEXT("\n내려놓는 중 · E : 취소")) : Cargo->GetCargoDescription();
  if (auto* Pallet=Cast<AWarehousePallet>(OperatorCharacter->GetHeldCargo()))
   return FText::FromString(FString::Printf(TEXT("팔레트 · %.0f kg\n%s"),Pallet->PalletMassKg,
     OperatorCharacter->IsPlacingCargo() ? TEXT("팔레트 위에 내려놓는 중 · E : 취소") : TEXT("E : 가까운 팔레트 위에 쌓기 / 안전한 곳에 내려놓기")));
  if (!bObserverView)
   if (Cast<AWarehouseComputer>(OperatorCharacter->GetInteractionTarget()))
    return FText::FromString(AWarehouseFocusDirector::IsActive(this) ? TEXT("E : 지게차 명령\n운행 관리 · 팔레트 입고 / 출고 운반") : TEXT("E : 관제 컴퓨터 접속\n실시간 재고 · 운반 작업 · 지게차 관리"));
  if (!bObserverView)
   if (auto* Lift=Cast<AWarehousePalletLift>(OperatorCharacter->GetInteractionTarget()))
    return Lift->GetInteractionText(FMath::Clamp(FMath::FloorToInt((OperatorCharacter->GetActorLocation().Z-Lift->GetActorLocation().Z)/400.f),0,Lift->FloorCount-1));
  if (!bObserverView)
   if (auto* Vehicle=Cast<AWarehouseForklift>(OperatorCharacter->GetInteractionTarget()))
    return Vehicle->GetInteractionText();
 }
 const FVector Eye=PlayerCameraManager->GetCameraLocation();
 FHitResult Hit;
 FCollisionQueryParams Params(SCENE_QUERY_STAT(CargoReadout),true,GetPawn());
 for (AActor* Roof : HiddenActors) if (Roof) Params.AddIgnoredActor(Roof);
 if (GetWorld()->LineTraceSingleByChannel(Hit,Eye,Eye+PlayerCameraManager->GetCameraRotation().Vector()*(bObserverView ? 18000.f : 400.f),ECC_Visibility,Params))
 {
  if (!bObserverView && Hit.Distance<=300.f)
   if (auto* Pallet=AWarehousePallet::FindTornWrap(Hit.GetActor()))
    return FText::FromString(Pallet->GetReceiptDescription().ToString()+TEXT("\nE : 찢어진 랩 제거"));
  if (auto* Cargo=Cast<AWarehouseCargo>(Hit.GetActor())) return Cargo->GetCargoDescription();
  if (!bObserverView && Hit.Distance<=250.f)
   if (auto* Pallet=Cast<AWarehousePallet>(Hit.GetActor()))
    return FText::FromString(FString::Printf(TEXT("팔레트 · %.0f kg\n%s\nE : 팔레트와 적재물 함께 들기"),Pallet->PalletMassKg,*Pallet->GetReceiptDescription().ToString()));
 }
 return FText::GetEmpty();
}

void Amsc_vrPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
	ExposureView.Reset();
	if (PlayWidget.IsValid() && GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(PlayWidget.ToSharedRef());
	PlayWidget.Reset();
	bWarehouseEndingPlay=true;
	CloseWarehouseExperiments();
	if (ObserverWallFade) ObserverWallFade->Restore();
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().DismissAllMenus();
	if (ConstructionEditor) ConstructionEditor->SetActive(false);
	if (LayoutEditor && LayoutEditor->bEditing) LayoutEditor->SetEditing(false,ObserverFloor);
	if (LayoutToolbar.IsValid() && GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(LayoutToolbar.ToSharedRef());
	LayoutToolbar.Reset();
	if (LayoutCanvas.IsValid() && GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(LayoutCanvas.ToSharedRef());
	LayoutCanvas.Reset();
	CloseWarehouseComputer();
	if (EmergencyAudio) { EmergencyAudio->Stop(); EmergencyAudio->DestroyComponent(); }
	if (EmergencyAlertWidget.IsValid() && GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(EmergencyAlertWidget.ToSharedRef());
	EmergencyAlertWidget.Reset(); EmergencyAudio=nullptr; EmergencyTone=nullptr;
	if (auto* OperatorCharacter=Cast<Amsc_vrCharacter>(GetPawn())) OperatorCharacter->EndRemoteControl();
	SetObserverRoofVisibility(false);
	if (CargoReadoutWidget.IsValid() && GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(CargoReadoutWidget.ToSharedRef());
	CargoReadoutWidget.Reset();
	CargoReadoutBox.Reset();
	CloseWarehouseMenu();
	if (IsValid(ObserverCamera)) ObserverCamera->Destroy();
	Super::EndPlay(Reason);
}

void Amsc_vrPlayerController::DismissWarehouseAlert()
{
 DismissedAlertKeys.Append(ActiveAlertKeys);
 VisibleEmergencyAlertText.Empty(); VisibleResourceAlertText.Empty();
 EmergencyAlarmElapsed=0;
 if (EmergencyAudio) EmergencyAudio->Stop();
 if (bWarehouseAlertCursor) { bWarehouseAlertCursor=false; UpdateInputMode(); }
}

void Amsc_vrPlayerController::ToggleWarehouseAlertCursor()
{
 if (!IsWarehouseAlertVisible() && !bWarehouseAlertCursor) return;
 bWarehouseAlertCursor=!bWarehouseAlertCursor;
 UpdateInputMode();
}

void Amsc_vrPlayerController::UpdateEmergencyAlerts(float Dt)
{
 if (!IsLocalPlayerController()) return;
 EmergencyAlarmElapsed+=Dt; EmergencyToneElapsed+=Dt; EmergencyPollElapsed+=Dt;
 if (EmergencyAudio && EmergencyToneElapsed>.75f) EmergencyAudio->Stop();
 if (EmergencyPollElapsed>=.25f)
 {
  EmergencyPollElapsed=0;
  TSet<FString> CurrentKeys;
  TArray<FString> Notices, Resources, VisibleNotices, VisibleResources;
  const bool HadVisibleEmergency=!VisibleEmergencyAlertText.IsEmpty();
  auto AddNotice=[&](const FString& Key,const FString& Text,TArray<FString>& All,TArray<FString>& Visible)
  {
   CurrentKeys.Add(Key); All.Add(Text);
   if (!DismissedAlertKeys.Contains(Key)) Visible.Add(Text);
  };
  for (TActorIterator<AWarehouseForklift> It(GetWorld());It;++It)
  {
   if (It->bEmergencyBlocked)
   {
    const float Distance=GetPawn() ? FVector::Dist(GetPawn()->GetActorLocation(),It->GetActorLocation())*.01f : 0.f;
    const FString Job=It->ActiveJob.JobId.IsEmpty() ? FString() :
     FString::Printf(TEXT(" · %s 작업 #%s"),It->ActiveJob.SourceSystem==TEXT("FMS-COMPUTER") ? TEXT("출고") : TEXT("운반"),*It->ActiveJob.JobId.Right(6));
    // Identity excludes distance: walking away must not reopen an acknowledged alert.
    AddNotice(It->GetPathName()+TEXT("|Emergency|")+It->ActiveJob.JobId+TEXT("|")+It->EmergencyReason,
     FString::Printf(TEXT("%s%s · 거리 %.0fm\n%s"),*It->VehicleName,*Job,Distance,*It->EmergencyReason),Notices,VisibleNotices);
   }
   if (!It->LastErrorMessage.IsEmpty())
    AddNotice(It->GetPathName()+TEXT("|Error|")+It->ActiveJob.JobId+TEXT("|")+It->LastErrorMessage,
     It->VehicleName+TEXT(": ")+It->LastErrorMessage,Resources,VisibleResources);
  }
  for (TActorIterator<AWarehouseComputer> It(GetWorld());It;++It)
   if (It->LastWorkAlertUntil>=GetWorld()->GetTimeSeconds() && !It->LastWorkAlert.IsEmpty())
    AddNotice(FString::Printf(TEXT("%s|Work|%.9f|%s"),*It->GetPathName(),It->LastWorkAlertUntil,*It->LastWorkAlert),
     It->LastWorkAlert,Resources,VisibleResources);
  for (auto It=DismissedAlertKeys.CreateIterator();It;++It) if (!CurrentKeys.Contains(*It)) It.RemoveCurrent();
  ActiveAlertKeys=MoveTemp(CurrentKeys);
  // Preserve raw diagnostics for the computer/dashboard; dismissal only affects this HUD.
  EmergencyAlertText=FString::Join(Notices,TEXT("\n\n"));
  ResourceAlertText=FString::Join(Resources,TEXT("\n"));
  VisibleEmergencyAlertText=FString::Join(VisibleNotices,TEXT("\n\n"));
  VisibleResourceAlertText=FString::Join(VisibleResources,TEXT("\n"));
  if (!HadVisibleEmergency && !VisibleNotices.IsEmpty()) EmergencyAlarmElapsed=6.f;
  if (VisibleNotices.IsEmpty())
  {
   EmergencyAlarmElapsed=0;
   if (EmergencyAudio) EmergencyAudio->Stop();
  }
  if (!IsWarehouseAlertVisible() && bWarehouseAlertCursor) { bWarehouseAlertCursor=false; UpdateInputMode(); }
 }
 if (!VisibleEmergencyAlertText.IsEmpty() && EmergencyAlarmElapsed>=6.f) PlayEmergencyAlarm();
}

void Amsc_vrPlayerController::PlayEmergencyAlarm()
{
 EmergencyAlarmElapsed=0; EmergencyToneElapsed=0; ++EmergencyAlarmCount;
 if (!EmergencyTone)
 {
  EmergencyTone=NewObject<USoundWaveProcedural>(this);
  EmergencyTone->SetSampleRate(22050); EmergencyTone->NumChannels=1; EmergencyTone->Duration=.7f;
  EmergencyAudio=UGameplayStatics::CreateSound2D(this,EmergencyTone,.45f,1.f,0.f,nullptr,false,false);
  if (EmergencyAudio) EmergencyAudio->bIsUISound=true;
 }
 // A short two-tone PCM alarm needs no editor-only or third-party sound asset.
 if (EmergencyAudio)
 {
  EmergencyAudio->Stop(); EmergencyTone->ResetAudio();
  TArray<int16> Samples; Samples.SetNumZeroed(15435);
  for (int32 I=0;I<Samples.Num();++I)
  {
   const float T=float(I)/22050.f;
   const float Local=T<.3f ? T : T-.4f;
   if (Local<0 || Local>=.3f) continue;
   const float Envelope=FMath::Clamp(FMath::Min(Local,.3f-Local)*100.f,0.f,1.f);
   Samples[I]=int16(11000.f*Envelope*FMath::Sin(2.f*PI*(T<.3f ? 880.f : 1180.f)*T));
  }
  EmergencyTone->QueueAudio(reinterpret_cast<const uint8*>(Samples.GetData()),Samples.Num()*sizeof(int16));
  EmergencyAudio->Play();
 }
 UE_LOG(Logmsc_vr,Log,TEXT("AGV_EMERGENCY_ALARM_REQUEST %d: %s"),EmergencyAlarmCount,*EmergencyAlertText);
}

bool Amsc_vrPlayerController::IsEmergencyAlarmPlaying() const
{
 return EmergencyAudio && EmergencyAudio->IsPlaying();
}
