# 프로젝트 구조 요약

## 목적과 현재 단계

Unreal Engine 5.8 기반 PC용 무인 지게차 교육 시뮬레이션이다. 센서 인식 이상, 충돌, 포크와 팔레트/적재물 결합 실패 같은 상황을 재현하고, 창고 운영 조건별 효율을 비교하는 것이 목표다. 향후 물리 거동은 질량·관성·마찰·접촉·하중을 실제 장비에 맞춰 검증해야 한다.

**현재 맵:** 3층 복층·승강기, 트럭 적재함과 외부 환경, 양손 화물 운반, 1층 지게차 2대의 자율 작업·G 스마트폰 원격 조작, 센서/충돌/하중 검사와 자동 충전이 있다. 지게차·작업자 NPC·일반 화물은 Chaos 강체와 유한 구동력을 사용한다. 플레이어는 즉시 반응하는 CharacterMovement와 질량 무제한 손 운반을 사용한다. 실행 검증·계수·한계는 `PHYSICS.md`, 맵은 `WAREHOUSE.md`, 장비 사양은 `VNSL14_SPEC.md`를 확인한다. 기존 `WarehouseForklift`에 `Agv`의 센서·위치 추정을 연결하며, 별도 타이어·내비게이터는 연결하지 않는다.

## 실행 구조 한눈에 보기

메인 메뉴는 `Content/Warehouse/Play/Maps/MainMenu`다. 기존 3층 창고는 지게차 명령·직접 조작·재배치에 집중하는 자동 운영이 기본이며, 설정의 **모든 작업 수동으로 처리**로 기존 전체 관제를 연다. **이어하기**는 저장된 진행을 불러온다. 별도의 플레이 모드 스테이지는 개발 검사에서 사용한다. 시작 화면과 모드 경계는 [PLAY_MODE.md](PLAY_MODE.md)에서 관리한다.

시작 화면과 모드 선택 UI는 `WarehousePlayMode.cpp`가 구성한다. 시작 화면용 생성 이미지는 `Art/UI/MainMenu`, 게임 텍스처는 `Content/Warehouse/UI/MainMenu`에 있다.

2026-10-25 로컬 `main`의 `391c5f8b`에서 구조 정리를 시작하고, 초기 배치 저장·반복 실험·운영 성과 기능을 반영했다. 아래는 현재 실행 경계이며, 추가 제안·우선순위는 [시뮬레이션 개선안](SIMULATION_ROADMAP.md)에서 별도로 관리한다. 기능별 실제 검증 범위는 담당 문서에서 확인한다.

| 담당 | 현재 진입점 | 연결되는 영역 |
| --- | --- | --- |
| 조작·관찰·명령 화면 | `msc_vrCharacter`, `msc_vrPlayerController`, `WarehouseComputerDashboard`, `WarehouseComputerUILegacy` | 플레이어 상호작용, 배치 도구, 관제의 명령 API |
| 재고·작업·배송편 | `WarehouseComputer`, `WarehouseInboundZone`, `WarehouseShippingSystem`, `WarehouseShippingOperations`, `WarehouseOperationsUI`, `WarehouseLayoutInventory` | 팔레트 작업 제출·완료 보고, 입고 검수·격리, 트럭 인계·반복 입고, 보류 물류 |
| 차량별 자율 운반 | `WarehouseForkliftAI`, `WarehouseForkliftRecovery`, `WarehouseForkliftParking`, `WarehouseForkliftPerception` | 작업 상태·경로·복구·충전, 고정 지도와 센서 관측 |
| 다중 차량 교통 | `WarehouseFleetCoordinator` | 차량 경로의 공간 예약·양보·우회·폐쇄, 공유 충전 배정 |
| 접촉·설비 | `WarehousePhysics`, `WarehouseDamageSystem`, `WarehouseForkliftPhysics`, `WarehouseElevator`, `WarehousePalletLift`, `WarehouseConveyor` | Chaos 구동·받침·손상, 범용/화물용 승강기와 컨베이어 인계 |
| 공간 편집·시간 | `WarehouseLayoutEditor`, `WarehouseLayoutSnap`, `WarehouseBuildingLayout`, `WarehouseConstructionEditor`, `WarehouseSimulationClock` | 세션 내 재배치·건물 편집, 지도 갱신, 1/2/4배 시계 |
| 배치 보관·반복 실험·성과 | `WarehouseExperimentStorage`, `WarehouseExperimentSubsystem`, `WarehouseExperimentMetrics`, `WarehouseExperimentUI` | 초기 배치 JSON 복원, 공통 주문·새 레벨 반복, 완료·대기 시간과 CSV/JSON 비교 |
| 게임 진행 저장·이어하기 | `WarehouseExperimentSubsystem::SaveSessionAndExit`/`ContinueSession`, `WarehouseExperimentStorage::SaveSession`, `WarehousePlayMode` | 진행용 JSON 및 운영 상태 복원, `Scripts/verify_warehouse_session_pie.py` |
| 승강기 문턱에서 저장·이어하기 및 두 차량 층간 운반 | `WarehouseElevator::MayApproach`/`ApplyDoorDriveTargets`, `WarehouseExperimentStorage`의 `ResumeServices`, `Scripts/verify_dual_elevator_session_pie.py` | 기본 맵 2층의 좌우 랙에서 1층까지 운반. `-WarehouseSessionTest -QA12Reload`로 하차 중 저장 및 이어하기. 검증 범위는 `MEZZANINE.md` |
| 검증·모델·맵 | `Scripts/verify_*`, `Art/`, `Content/`, `Config/` | 회귀 검사·적용 도구, 자체 모델 원본, Unreal 에셋·맵, 실행 설정 |

관제·차량·설비는 현재 같은 게임 프로세스 안에서 연결된다. `Source/msc_vr/Agv/`의 센서·위치 추정과 `AgvHybridPlanner.cpp`의 경로 검색을 기존 운용 차량에 연결하며 독립 타이어·내비게이터·안전 제어는 활성화하지 않는다. 자세한 상태 흐름과 정보 경계는 [알고리즘 도식](FLEET_ALGORITHM_COMPARISON.md)과 [자율 운반 기준](AUTONOMY.md)을 따른다.

## 작업별 첫 탐색 경로


| 요청 유형 | 먼저 확인할 곳 | 필요할 때만 넓힐 곳 |
| --- | --- | --- |
| 상단 오류·비상 알림 닫기·커서·재알림 | `msc_vrPlayerController::UpdateEmergencyAlerts`/`DismissWarehouseAlert`/`ToggleWarehouseAlertCursor`, `Scripts/verify_alert_dismiss_pie.py` | 관제용 원본 오류는 유지하고 HUD 확인 상태만 분리한다. 원격 커서 중 입력 보류는 `msc_vrCharacter::UpdateRemoteControl`, 사용법·검증은 `WAREHOUSE.md` |
| 랙 삽입 중 이웃 팔레트 접촉·상자 돌출·하역 공간 확인 | `WarehouseForkliftAI::DestinationClear`/`RackLoadAligned`/`FloorBase`, `WarehouseForkliftPerception::UpdateSensorSnapshot`/`PerceivedMotionClear`, `Scripts/verify_rack_neighbor_insertion_pie.py` | 카메라로 실제 확인한 표준 팔레트 모델의 스냅샷과 운반물 전체 외곽 검사. `-RackCase=normal/intrusion/oversize -RackLevel=20/140 -RackRun=name`; 승강기 없는 바닥 기준과 상한 정착·검증은 `AUTONOMY.md` |
| 동승자가 가만히 있어도 지게차 먼저 하차·경로 방해 시 정지 | `WarehouseElevator::CanExit`/`GetExitPassengers`, `WarehouseForklift::ClearToMove`, `Scripts/verify_elevator_passenger_exit_pie.py` | 목적층에서 문/정렬/예약이 유효한 직선 후진 하차만 동승자에 대한 넓은 사람 영역을 제외한다. 실제 관측된 사람에 대한 부품/화물 이동 범위 검사는 유지. 기준·검증은 `MEZZANINE.md` |
| 상단 랙 팔레트 감지·리프트 높이 거부 원인 조사 | `WarehouseForkliftAI`의 `ValidateJob`/`CorrectFork`/`LiftLoad`, `Scripts/diagnose_upper_rack_pickup_pie.py` | 기존10부품 랙과 차량의 실제 운반 및 높이를 바꾼 대조 검사. `-UpperShelfHeight=140.1/143.1 -UpperShelfRun=name`; 결과는 `Saved/Testing/UpperRackPickup_20261105/`, 센서 경계와 현재 제한은 `AUTONOMY.md` |
| 짧은 수동 A/D 제자리 회전 응답·좌우 지속 회전 | `WarehouseForkliftPhysics::UpdatePhysicalRig`, `Scripts/verify_remote_drive_continuity_pie.py` | `-RemotePivotPulse`는0.5초 입력, `-RemotePivotOnly`는좌우8초 입력, `-RemoteRun=name`으로 보존. 실제 강체·조향/제동 검사이며 OS 키 검사와 구분. 기준은 `AUTONOMY.md` |
| 지게차 손상도 자연 회복·50% 하한·재충격 대기 | `WarehouseDamageSystem::AdvanceStrength`/`ApplyImpact`, `Scripts/verify_vehicle_damage_recovery_pie.py` | 차량 손상 수치만 회복하며 고장/관절은 E 수리로 복구. 설정·검증은 `PHYSICS.md` |
| 팔레트 앞뒤·좌우 진입·접근면 선택·적재 방향 유지 | `WarehousePallet::CanEngage`/`GetSupportLiftOffset`, `WarehouseForkliftAI::PalletApproach`/`PlanPickupApproach`/`PlanDeliveryApproach`/`RackApproachClear`, `WarehouseForklift::PalletOnForks`, `Scripts/verify_four_way_pallet_pie.py` | 기존 `SM_Pallet_110` 실제 옆면 구멍은 `build_four_way_pallet.py`/`configure_four_way_pallet.py`로 편집·검증. 랙 양방향 왕복은 `verify_rack_neighbor_insertion_pie.py -RackSide=front/back -RackRoundTrip`. 기준은 `AUTONOMY.md`, 물리·출처는 `PHYSICS.md`/`RUNTIME_ASSETS.md` |
| 출차 트럭 뒷문 닫힘·재접안 시 열림 | `WarehouseLogisticsTruck::Depart`/`SetRearDoorsClosed`, `Scripts/configure_truck_departure_doors.py`, `Scripts/verify_truck_departure_doors_pie.py` | 기존 문·잠금장치 8부품의 닫힘 자세를 차량별 데이터로 저장. `configure_shipping_system.py` 재생성도 같은 설정 사용. 운영 기준은 `TRUCK_LOGISTICS_DESIGN.md` |
| 고장 차량 E 수리·처음 위치 복귀·부품/관절 복원 | `WarehouseForkliftWorkControl::RepairAndReset`/`RepairPlacementClear`/`GetInteractionText`, `WarehouseForkliftPhysics::CaptureRepairPose`, `Scripts/verify_forklift_repair_pie.py` | 선택·E 연결은 `msc_vrCharacter`/`msc_vrPlayerController`, 차량 손상만 `WarehouseDamageSystem::RepairMachine`, 승강기 예약 해제는 `WarehouseElevator::ReleaseRecoveredVehicle`. 정책·검증은 `AUTONOMY.md`, 조작은 `WAREHOUSE.md` |
| 하중별 위치 추정 신뢰도·LiDAR 보정과 오차 비교 | `AgvForkliftLocalizer::StepOdometry`/`CollectAndMatchScan`, `Scripts/verify_load_aware_localization_pie.py` | `Warehouse.Localization.LoadAware`로 실제 지지 하중의 반영을 비교. `-LoadAwareModes=0,1 -WorkLoads=50,200,500 -BenchRepeats=2 -LoadRun=name`; 실제 바퀴 거리·물리·센서 주기·원격 제외 유지. 기준·검증은 `AUTONOMY.md`, 결과는 `Saved/Testing/LoadAwareLocalization_20261103/` |
| Hybrid A* 경로·기존 차선 대체·관측 장애물 기억 | `Agv/AgvHybridPlanner.cpp`, `WarehouseForkliftNavQuery.h`, `WarehouseForkliftAI::TryPlanAutonomousRoute`/`BenchRoutePlan`, `WarehouseFleetCoordinator::SeenObstacles` | `Warehouse.Nav.HybridPlanner`로 비교하며 고정 지도·실제 관측·관제 최근 관측만 사용. 작업 지시는 미관측 물류의 실제 충돌 형상을 제공하지 않는다. 병합 경계·검증은 `AUTONOMY.md` |
| 옵션 맨 위 실시간 센서 화면·차량별 표시·평면/1인칭/누적 지도 | `msc_vrPlayerController::ToggleWarehouseMenu`/`OpenAIViewSettings`/`ApplyAIViewSettings`, `AgvForkliftLocalizer`의 `UAgvLocalizationSubsystem::DrawPanel`, `Scripts/verify_sensor_view_ui_pie.py` | 기존 스냅샷·경로 표시만 사용하고 별도 스캔을 만들지 않는다. 조작은 `WAREHOUSE.md`, 센서 정보 경계는 `AUTONOMY.md` |
| 추정 위치 주행·지도 변경/층간 이동 후 위치 초기화 | `Agv/AgvForkliftLocalizer.h/.cpp`, `Agv/AgvScanMatching.h/.cpp`, `WarehouseForkliftAI::PlanAutonomousRoute`/`FollowRoute`/`RefreshAfterLayout`, `Scripts/verify_estimated_navigation_pie.py`, `Scripts/verify_localization_improvements_pie.py` | 후자는 `-LocStages=0,1,2,3`로 같은 실제 운반의 보정·신뢰도·제한 재탐색을 비교하며 결과는 `Saved/Testing/LocalizationImprovements_20261031/`에 보관. 현재 통합 경계는 `AUTONOMY.md`. `-EstimatedCase=shipping/remote/layout/elevator`로 기존 실제 운행 검사를 재사용하며, 이동 추정에는 공통1초 스냅샷만 사용. 원격은 위치 추정도 중단. `Agv`의 인계·설계 문서는 개발 이력 |
| 이동 예측 주기·프레임 상한·원격 중단과 렉 비교 | `Agv/AgvForkliftLocalizer::CaptureOdometry`/`StepOdometry`/`TickComponent`, `Scripts/verify_prediction_interval_pie.py`, `profile_periodic_hitches_pie.py` | `Warehouse.Localization.PredictionHz` 기본50Hz 목표(월드30Hz 상한), 센서 관측은 기존1초. `-PredictionRates=2,50 -PredictionCase=transport/remote/layout/elevator`; 렌더링은 `-HitchPredictionHz=2/50`. 현재 기준은 `AUTONOMY.md`, 성능 해석은 `PHYSICS.md`, 결과는 `Saved/Testing/PredictionRate_20261101/`. 이전0.5/1초 결과는 각각 `PredictionHalfSecond_20261101/`·`PredictionInterval_20261101/` |
| 센서·오도메트리·리프트·하중 동시 계측 | `Scripts/verify_sensor_calibration_pie.py`, `verify_transport_benchmark_pie.py` | 운용 설정을 바꾸지 않고 광선/반환점/자체 가림·지도 매칭·바퀴 회전·기울기·화물 바닥 여유를 기록. `-BenchGroup=flat -BenchRepeats=2 -CalibrationRun=name`, 선택 하중은 `-CalibrationLoads=50`. 폐기 후보와 한계는 `AUTONOMY.md`, 실행 기록은 `Saved/Testing/SensorCalibration_20261031/` |
| 접근·삽입·후진·회전 작업 속도 비교 | `WarehouseForkliftAI.cpp`의 `Warehouse.WorkSpeed`, `Scripts/verify_work_speed_pie.py` | 동일 형상/시드의 실제 Chaos 운반·손상·지지·최종 안착 검사 재사용. `-SpeedProfiles=0,6 -BenchGroup=flat -WorkLoads=50,100,200 -BenchRepeats=2 -WorkTopChannels=16,32 -WorkTopRangeCm=3000 -WorkGraceCm=0 -SpeedRun=name`; 차량 수/통로는 기존 `-StressCases`/`-NarrowWidth`. 센서 생성 전에 설정하며 관측 비용도 계측. 채택·폐기와 검증은 `AUTONOMY.md`, 결과는 `Saved/Testing/WorkSpeed_20261031/` |
| 자동 일반 주행의 연속 조향·정밀 작업/자리 회전 후 출발 구분 | `WarehouseForkliftPhysics::UpdatePhysicalRig`, `Scripts/verify_autonomous_rolling_steering_pie.py` | 기존 물리/지도 운반 검사로50/200kg 두 시드·대치 양보·주차 차량 우회·탈출 불가를 같은 조건으로 비교. `-RollingRun=Before/After`와 파일 상단의 공통 인자 사용. 결과는 `Saved/Testing/AutonomousRollingSteering_20261103/`, 운용 경계는 `AUTONOMY.md`, 구동 가정은 `PHYSICS.md` |
| 지도 측위를 유지한 빈 차량·적재 차량의 연속 층간 운반 | `Scripts/verify_mapped_elevator_transport_pie.py`, `verify_elevator_route_visuals_pie.py` | 실제 저장 차량 리그·공개 승강기 개구부 규격·고정 벽 지도에서1→3층 후37kg 적재3→2층·하역/포크 인출을 검사. `-SkipCapture -nullrhi`는 물리/API 전용. 현재 검증과 한계는 `AUTONOMY.md`, 출력은 `Saved/Testing/WorkSpeed_20261031/LoadedFloor32Final/` |
| 실제 운반 속도·중량별/교통별 시간 측정·제조사 사양 비교 | `Scripts/verify_transport_benchmark_pie.py`, `verify_forklift_handling_pie.py` | 기존 실물 리그/Chaos 운반 검사를 재사용해 실제 경로 거리·주행/정렬/승강·대기·재시도와 속도를 기록. `-BenchGroup=flat -BenchSeed=202 -BenchRepeats=2`는 같은 형상의50/500/1000kg, `-StressCases`/`-NarrowWidth`는 다중 차량/문 폭. 결과 `Saved/Testing/TransportBenchmark_20261031/`, 운용 검증은 `AUTONOMY.md`, 사양은 `VNSL14_SPEC.md` |
| 좁은 통로 계획 여유·실제 화물 기준 바닥 하역·운반 시간 비교 | `WarehouseForkliftAI::PlanAutonomousRoute`/`TryPlanAutonomousRoute`/`FollowRoute`/`AlignUnload`, `Scripts/verify_forklift_handling_pie.py` | 기본25cm 계획 실패 때10/3cm 재계획·좁은 구간 요청30cm/s, 실제 접촉/1초 관측/원격 제외 유지. 기준은 `AUTONOMY.md`, 같은 배치 A/B·좁은 문 검사는 `Saved/Testing/HandlingImprovements_20261031/` |
| 팔레트 접근점 재선정·막힌 객체 이름·기둥 앞 재정렬·포크 진입 허용치 | `WarehouseForkliftAI::PlanPickupApproach`/`AlignVehicle`/`InsertFork`, `WarehouseForklift::MoveToLine`, `WarehouseForkliftPerception::PerceivedBoxClear`/`NavigationClearForDiagnostics`, `WarehouseForkliftRecovery` | `Scripts/diagnose_pickup_approach_pie.py`는 저장 맵의 로그 좌표에서 외곽/실제 부품을 비교하는 진단이며 반대 방향 포즈가 실제 삽입 가능하다는 뜻은 아님. `verify_pickup_reposition_pie.py -ForkCaptureComparison`은50/200kg·좁은 접근·벽 보류·회전 팔레트 집기와 실제 구멍 판정을 비교한다. 회전 사례는 기존 바닥 하역 문제와 분리하여 집기/인출까지만 검사. 기준은 `AUTONOMY.md`, 결과는 `Saved/Testing/PickupApproach_20261103/` |
| 로그의 기둥 옆 상단 랙 집기·적재 출발·출고 | `WarehouseForkliftAI::PlanPickupTravelTo`/`PlanDeliveryApproach`, `AgvHybridPlanner::PlanHybridRoute`, `Scripts/verify_logged_column_pickup_pie.py` | 저장 맵의 지게차 2호·상단 팔레트·기둥으로 `-ColumnLogCase=2/4 -ColumnLogRun=name`은 인출까지, `-ColumnLogCase=3/6`은 출고 하역까지 검사. 실행 기록과 범위는 `AUTONOMY.md` |
| 작업 완전 중지·기존 짐 하역 후 새 지시·운반 불가 보류·입출고 탭/차량 스크롤 | `WarehouseForkliftWorkControl.cpp`, `WarehouseForkliftAI`, `WarehouseInboundZone`, `WarehouseShippingSystem`, `WarehouseFocusDirector`, `WarehouseFocusUI` | 중지/물리 정리와 보류 기준은 `AUTONOMY.md`, 조작은 `WAREHOUSE.md`; 검사 `verify_forklift_work_control_pie.py`(기본 바닥/원격, `-RetainedInsertOnly`, `-RetainedRackLoad`, `-RetainedBlockedDrop`), `verify_work_control_dispatch_pie.py`, `verify_focus_ui_pie.py` |
| 랙 팔레트 즉시 집기·랙 E 즉시 적재·바닥/선반 즉시 안착 | `msc_vrCharacter::FindCarryTarget`/`CanPlaceHeldGroup`/`TryPlaceOnRack`/`TryPlaceOnSurface`/`TryPlaceOnPallet`, `WarehouseLayoutInventory::RackSlotsFor`, `verify_instant_rack_carry_pie.py` | 플레이어만 최종 실형상·수평 받침을 검사해 즉시 이동. 현재 적재 자리·미등록 랙의 실제 데크 형상을 사용하며 빈 공간이 없으면 손에 유지. `-RackGeometryOnly`는 후자의 검사. 보행 중 스윕과 놓은 뒤 물리는 유지. 기존 경계 검사는 `verify_arcade_carry_placement_pie.py`, 기준은 `PHYSICS.md` |
| 바닥 비충돌 충전기 전선·실내 작업자 외부 배치 | `WarehouseChargerWiring`, `WarehouseWorker::RelocateIndoorWorkers`, `relocate_warehouse_workers_outside.py`, `verify_floor_wiring_workers_pie.py` | 전선 공통 기준은 `COLLISION_POLICY.md`, 배선은 `WAREHOUSE_SERVICES_MODEL.md`, 역할/배치는 `WAREHOUSE.md`; 시작·건물 편집 시 현재 외곽·실제 지지와 빈 공간을 확인 |
| 기본 간소화·NPC 업무 자동 조정·수동 처리 옵션·지게차 전용 화면 | `WarehouseFocusDirector.h/.cpp`, `WarehouseOperationsSettings.h/.cpp`, `WarehouseFocusUI.h/.cpp`, `msc_vrGameMode`, `msc_vrPlayerController` | 기존 검수/배송편/운반 API만 호출. 정책은 `TRUCK_LOGISTICS_DESIGN.md`, 모드 경계는 `PLAY_MODE.md`, 조작은 `WAREHOUSE.md`. 검사 `Scripts/verify_forklift_focus_pie.py`, `verify_focus_ui_pie.py`; 새 공급은 최초 운행 전·편집/실험 중 대기. 설정은 로컬 Config이며 배치 스냅샷에서 업무 조정자는 제외 |
| 로컬 용량·미사용 팩·생성 캐시 정리와 필수 에셋 재검사 | `Scripts/optimize_project_storage.py`, `Scripts/audit_runtime_assets.py`, `Scripts/verify_runtime_storage.py` | 정리·원본 복원은 `TEAM_ASSETS.md`의 로컬 용량 정리 절; 최신 참조·크기·경로 검증, 원본 ZIP 보관/무결성 검사, Git 추적 파일·사용자 저장·캡처 보존. 게임 사용 에셋 제거는 별도 Git 검토 |
| 씬 시작·전환·배치 복원·건물 확정 로딩 화면 | `WarehouseLoading.h/.cpp`, `Scripts/verify_warehouse_loading_pie.py` | `WarehouseBuildingLayout::ApplySettings`, `WarehouseExperimentSubsystem` 복원 단계, `msc_vr.Build.cs`; 사용·표시 범위는 `WAREHOUSE.md`, 실제 건물 성공/실패 검사는 `verify_building_services_pie.py -BuildingLoadingChecks` |
| 게임 사용 에셋 선별·Git/LFS·출처와 전체 참조 목록 | `RUNTIME_ASSETS.md`, `Config/RuntimeAssets.json`, `Scripts/audit_runtime_assets.py` | 기본 맵5개·C++/설정 직접 경로와 동적 접두어의 의존성을 수집; 설치/재생성은 `TEAM_ASSETS.md`, 사용 에셋·필수 의존 파일만 Git에 포함하고 전체 원본 팩은 제외 |
| 배치 도구 모델 PNG·종류 아이콘·추가 모델 미리보기 | `WarehouseLayoutIcons.h/.cpp`, `msc_vrPlayerController`, `Scripts/render_warehouse_layout_icons.py`, `Art/UI/LayoutIcons/`, `Content/Warehouse/UI/Icons/` | 실제 프로젝트 모델의 오프라인 512px 렌더, 세부 규칙은 `PLAY_MODE.md`의 아이콘 절; 런타임 캡처 없음 |
| 시작 메뉴·관리자/플레이·스테이지·구매 예산·해금·스테이지 장식 | `PLAY_MODE.md`, `WarehousePlayMode.h/.cpp`, `Scripts/build_warehouse_play_stages.py`, `Content/Warehouse/Play/Maps/` | 화면/진입은 `msc_vrPlayerController`, 편집 제한/결제는 `WarehouseLayoutEditor`; 기존 입고/물리 운반 사용. 실제 캠페인은 `Scripts/verify_warehouse_play_pie.py`; 관리자 원본 맵은 생성 시 저장하지 않음 |
| 현재 구조 평가·추가 개발 우선순위 | `SIMULATION_ROADMAP.md`, 이 문서의 실행 구조 표 | 구현된 1·2번 범위는 `WAREHOUSE.md`, 운용 기준은 `AUTONOMY.md`, 물리 가정은 `PHYSICS.md`, 입출고 계획은 `TRUCK_LOGISTICS_DESIGN.md` |
| 초기 배치 저장·불러오기·같은 주문 반복·성과 대시보드 | `WarehouseExperimentSubsystem.h/.cpp`, `WarehouseExperimentStorage.h/.cpp`, `WarehouseExperimentMetrics.h/.cpp`, `WarehouseExperimentUI.cpp`, `WAREHOUSE.md`의 실험 절 | 저장은 새 레벨 BeginPlay 전 복원, 계측은 기존 보고 관측; `Scripts/verify_warehouse_experiments_pie.py`, `verify_warehouse_experiment_transport.py`, `verify_warehouse_experiment_ui.py`; 목적지 예약·주문 순서·재시작 기록은 `verify_warehouse_experiment_guards.py`, native `Warehouse.Experiments.MetricsAccounting`; 결과는 Git 제외 `Saved/WarehouseExperiments/` |
| 충돌/비충돌 공통 기준·선택 전용 판·모든 판정의 대상 분류 | `COLLISION_POLICY.md`, `WarehousePhysics.h/.cpp`, `Scripts/verify_collision_policy_pie.py` | `WarehouseWaitingBay`, `WarehouseDamageSystem`, `WarehouseLayoutEditor`, `WarehouseForklift*`, `WarehouseElevator`, `Config/DefaultEngine.ini` |
| 배치 모드 재배치·추가·삭제·다중 선택·스냅 적재·시설 누락 | `WarehouseLayoutEditor.h/.cpp`, `WarehouseLayoutInventory.h/.cpp`, `WarehouseLayoutSnap.h/.cpp`, `Scripts/verify_layout_inventory_pie.py`, `Scripts/verify_layout_editor_pie.py` | 하단 Slate 도구·렌더링 검사는 `msc_vrPlayerController`, `Scripts/verify_layout_editing_ui_pie.py`, 승강기 개구부는 `WarehouseElevatorLayout`, 슬롯은 `WarehouseInboundZone`, 사용 기준은 `WAREHOUSE.md` |
| 배치 모두 범주·혼합 선택·우클릭 좌우90도·공통 축 회전·삭제 | `WarehouseLayoutEditor::RotateSelection`/`CanRotateSelection`, `msc_vrPlayerController::OpenLayoutRotationMenu`/`RotateLayoutSelection`/`DeleteLayoutSelection` | 실제 부품·참조·물리 복원은 `WarehouseLayoutEditor`, 층별 개구부는 `WarehouseElevatorLayout`, 검사는 위 배치 native/UI 스크립트 |
| 전지적 진입 시 기본 재배치·깨끗한 관찰·하단 층 선택·컨베이어 도구 | `msc_vrPlayerController::ToggleObserverView`/`SetLayoutEditing`/`SetObserverFloor`, `Scripts/verify_layout_editing_ui_pie.py` | 관찰 진입은 이미 편집을 켜므로 검사·외부 호출은 `SetLayoutEditing(bool)`로 의도를 명시한다. 도구 표시와 입력은 같은 컨트롤러, 일시정지·취소 복원은 `WarehouseLayoutEditor::SetEditing`, 사용법은 `WAREHOUSE.md` |
| 전지적1m 타일 건물·복층·계단 편집·최대4층·간섭 물류 보관/차량 일시정지·안전 재배치 | `WarehouseBuildingLayout.h/.cpp`, `WarehouseConstructionEditor.h/.cpp`, `Scripts/verify_construction_editor_pie.py`, `Scripts/verify_building_tiles_pie.py` | 하단 도구와 격자 표시 `msc_vrPlayerController`, 타일 초안·확정과 ㄱ/ㄷ/구멍 바닥·난간·장식 회귀는 `verify_building_tiles_pie.py`; 기존 구조 캡처·실패 복원은 `WarehouseBuildingLayout`, 현재 세션 사용법은 `WAREHOUSE.md`, 승강기 층수·개구부는 `WarehouseElevator`·`WarehousePalletLift`·`WarehouseElevatorLayout`, 실제4층 회귀는 `verify_building_lift_four_floors_pie.py` |
| 자동 팔레트/상자 컨베이어·90도 회전·끝단 픽업·화물용 승강기 인계 | `WarehouseConveyor.h/.cpp`, `WarehousePalletLift.h/.cpp`, `Scripts/verify_conveyor_transport_pie.py`, `Scripts/verify_conveyor_turntable_pie.py` | 장비별 고정 지도 태그·충돌은 `WarehousePhysics`·`AgvShadowSensors`, 자유 각도·직결·승강기 공급/수신 포트 UI·물리 복원은 `WarehouseLayoutEditor`·`msc_vrPlayerController`와 `verify_conveyor_layout_pie.py`, 원본·FBX·미리보기는 `Art/Equipment/Conveyor/`와 `build_conveyor_model.py`, 전용 샤프트는 `build_pallet_lift.py`의 powered 변형. 설치는 `install_warehouse_transport_lab.py`, 사용·설치·물리 계수는 각각 `WAREHOUSE.md`·`TEAM_ASSETS.md`·`PHYSICS.md` |
| 건물 변경 후 승강기 재배치·삭제·개구부 복원과 기본 맵 보존 | `Scripts/verify_building_shaft_layout_pie.py`, `Scripts/verify_building_saved_map_pie.py`, `WarehouseBuildingLayout`·`WarehouseElevatorLayout` | 최초 구조와 기존 화물 유지 검사는 `verify_construction_editor_pie.py`, 실제4층 왕복과 문 가이드 검사는 `verify_building_lift_four_floors_pie.py`; 검사는 원본 맵을 저장하지 않음 |
| 충전기→가장 가까운 배전함 자동 배선·벽면 경로 | `WarehouseChargerWiring.h/.cpp`, `WarehouseChargingStation`, `Scripts/verify_charger_wiring_pie.py` | 재배치 확정/취소는 `WarehouseLayoutEditor`, 건물·배전함 재생성은 `WarehouseBuildingLayout`, 불러오기는 `WarehouseExperimentStorage`; 전선은 파생 설비이며 조작·검증은 `WAREHOUSE.md`·`WAREHOUSE_SERVICES_MODEL.md` |
| 건물 크기별 배관·케이블·지지대 자동 재배치와 장식 밀도 | `WarehouseBuildingLayout::ApplySettings`, `Scripts/verify_building_services_pie.py` | 건물 확정 시 연결망 재생성·복층 개구부 회피·충돌/고정 지도 유지; 사용은 `WAREHOUSE.md`, 모델은 `WAREHOUSE_SERVICES_MODEL.md` |
| 보류된 물류 FIFO·품목/질량/크기/재질 보존·컴퓨터 데이터 입력/삭제 | `WarehouseLayoutInventory.h/.cpp`, `WarehouseComputer.h/.cpp`, `WarehouseComputerUI.cpp`, `Scripts/verify_layout_inventory_pie.py` | 접촉/손상 참조는 `WarehouseDamageSystem`, 상품 생성 규칙은 `CARGO_RULES.md`, 사용자 조작은 `WAREHOUSE.md` |
| 공유 충전소·일반 대기 자리·낮은 배터리 우선·기회 충전·작업 선점 | `WarehouseForkliftParking.cpp`, `WarehouseWaitingBay.h/.cpp`, `WarehouseChargingStation.h/.cpp`, `WarehouseFleetCoordinator`, `Scripts/verify_shared_charging_pie.py`, `Scripts/configure_warehouse_waiting_bays.py` | 작업 상태 전환은 `WarehouseForkliftAI`, 운영 정책은 `AUTONOMY.md`, 배터리 수치는 `VNSL14_SPEC.md` |
| 충전기 상상 이미지 외형·Blender/Unreal 캡처·맵 적용·FBX 전달 | `CHARGER_MODEL.md`, `Art/Equipment/AGVCharger/agv_charger.blend`, 같은 폴더의 `Delivery/AGV_ChargingStation.fbx`, `Content/Warehouse/ChargingStation/` | `Scripts/build_agv_charger.py`, `Scripts/export_agv_charger.py`, `Scripts/apply_agv_charger.py`, 접점 기준은 `WarehouseChargingStation.cpp` |
| 창고 천장·벽면 설비 조사·모델링 전 구상도 | `Art/Planning/WarehouseServices/CONCEPT.md`, 같은 폴더의 `warehouse_services_concept.png` | 현재 공간은 `WAREHOUSE.md`, 복층은 `MEZZANINE.md` |
| 창고 설비 모듈·밀도/벽·천장 장착·장식 충돌·Blender/Unreal 렌더 | `WAREHOUSE_SERVICES_MODEL.md`, `Art/Environment/WarehouseServices/`, `Content/Warehouse/Services/`, `Scripts/configure_warehouse_services_collision.py` | 모델은 `build_warehouse_services.py`·`preview_warehouse_services.py`·`export_warehouse_services.py`, 최신 배치는 `refine_warehouse_services_layout.py`, 검증/캡처는 `capture_dense_warehouse_services.py` |
| 고무 기둥 코너·평판·전체 보호대 모델·FBX | `WAREHOUSE_SERVICES_MODEL.md`의 추가 기둥 보호대, `Art/Environment/WarehouseServices/ColumnProtection/` | `Scripts/build_column_protectors.py` |
| 기존 지게차 2대·충전기 벽면 초기 배치 | `Scripts/configure_charger_start_positions.py`, `WarehouseChargingStation.h/.cpp` | 직접 실행 시 동쪽 벽 실제 면·캐비닛 뒤끝으로5cm 여유를 계산하고 랙 사이 빈자리에 배치. 차량과 분리된 부품까지 상대 자세·크기를 보존. 실행 중 재배치는 `WarehouseLayoutEditor`, 사용·검증 범위는 `WAREHOUSE.md` |
| 옮긴 충전기로 실제 주행·도킹·배터리 증가·출차 검사 | `Scripts/verify_native_charger_layout_pie.py` | 저장 원본 리그·충전기를 복사한 미저장 Entry PIE. 실제 저장 맵의 선택·그룹/물리 복원은 `verify_layout_editor_pie.py`, 충전 정책은 `VNSL14_SPEC.md` |
| 1/2/4배 시뮬레이션·같은 물리 간격·실효 배속 | `WarehouseSimulationClock.h/.cpp`, `msc_vrPlayerController`, `Scripts/verify_simulation_speed_pie.py` | 물리/시간 기준은 `PHYSICS.md`, 작업 시간 UI는 `WarehouseComputerUI.cpp` |
| 창고 CPU/GPU 병목·native CSV 성능 측정·받침 스냅샷·경로 질의 최적화 | `WarehousePerformance.h`, `Scripts/profile_periodic_hitches_pie.py` (저장 맵 1인칭/관찰의 주기 지연), `Scripts/profile_warehouse_pie.py` (운반 회귀), `Scripts/analyze_warehouse_profile.py`, `Scripts/compare_prediction_profiles.py`, `Scripts/verify_support_snapshot_pie.py` | 비교 분석은 기록된 구간으로 워밍업/시점 전환을 구분하고 FPS·p95/p99·최대 프레임·예측/센서 실제 빈도·호출당 예측 비용을 집계한다. 하중/재고는 `WarehouseDamageSystem`·`WarehouseComputer`·`WarehouseInboundZone`, 계획은 `WarehouseForkliftAI`, 센서는 `AgvShadowSensors`, 측정값과 실행 기준은 `PHYSICS.md` |
| 트럭 3대 동시 접안·도크 확대 | `Scripts/configure_multi_truck_docks.py`, `Scripts/verify_multi_truck_docks.py` | 기존 트럭 내부·외부 설치는 `WAREHOUSE.md`, 자동 트럭 교대는 미구현 계획 |
| 배송편 명세·출고 실제 인계·한 묶음씩 트럭 상차/입고 하역·출발 | `WarehouseShippingSystem.h/.cpp`, `WarehouseLogisticsTruck.h/.cpp`, `Scripts/configure_shipping_system.py`, `Scripts/verify_shipping_workflow_pie.py`, `Scripts/verify_shipping_saved_map_pie.py` | 관제 UI는 `WarehouseComputerUI.cpp`, 기존 운반 검증·지시는 `WarehouseComputer`; 운영 기준과 남은 계획은 `TRUCK_LOGISTICS_DESIGN.md`, 화면 사용은 `WAREHOUSE.md` |
| 현재 이동 알고리즘 도식·실제 산업 AGV/FMS 비교 | `FLEET_ALGORITHM_COMPARISON.md` | 구현은 `WarehouseForkliftAI`, `WarehouseFleetCoordinator`, 실행 검증은 `AUTONOMY.md` |
| 중앙 관제 통로 예약·우회·후퇴·양보·구간 폐쇄·운반 시간 측정 | `WarehouseFleetCoordinator.h/.cpp`, `WarehouseForkliftAI.cpp`, `WarehouseForkliftRecovery.cpp`, `Scripts/configure_fleet_corridors.py`, `Scripts/verify_fleet_workflow_pie.py`, `Scripts/verify_fleet_traffic_pie.py` | 물리 주행은 `WarehouseForkliftPhysics.cpp`, 중앙 관제 설계·검증은 `AUTONOMY.md` |
| 입구 관제 컴퓨터·새 대시보드/레거시·E 접속/복귀·실시간 재고·작업 지시 | `WarehouseComputer.h/.cpp`, `WarehouseComputerUI.cpp`, `WarehouseComputerDashboard.cpp`, `WarehouseComputerUILegacy.cpp`, `Scripts/verify_computer_dashboard_pie.py`, `Scripts/configure_warehouse_computer.py`, `Scripts/verify_warehouse_computer_pie.py` | 화면/입력 연결은 `msc_vrPlayerController`·`msc_vrCharacter`, 실제 지시는 `WarehouseForkliftAI.cpp`의 `SubmitJob`, 접촉 재고는 `WarehouseDamageSystem::GetSupportedActors`, 사용·한계는 `WAREHOUSE.md` |
| 간소화 창고 공정·검수/격리·출고 검품/라벨·도크 준비·선택형 반복 입고 | `WarehouseInboundZone.h/.cpp`, `WarehouseShippingSystem.h/.cpp`, `WarehouseShippingOperations.cpp`, `WarehouseLogisticsTruck.h/.cpp`, `WarehouseOperationsUI.h/.cpp` | 관제 대시보드의 창고 공정 탭은1초 캐시 조회. 사용법은 `WAREHOUSE.md`, 공정 기본값·범위·검증은 `TRUCK_LOGISTICS_DESIGN.md`, 후속 과제는 `SIMULATION_ROADMAP.md` |
| 작은 박스·최소 크기 유지, 큰 박스 상한 확대 | `Scripts/expand_large_cargo.py`, `Scripts/verify_large_cargo_pie.py`, `WarehouseCargo.cpp`의 수량별 상한 | `CARGO_RULES.md`, 적용 전후 기록 `Saved/Testing/LargeCargoExpansion.json`; 전체 물품 재생성은 `configure_cargo_variety.py` |
| 구석의 색상별1000kg 중량 시험 상자4개·2단 적재 | `Scripts/configure_heavy_test_cargo.py`, `Scripts/verify_heavy_test_cargo_pie.py` | 맵·재생성·실제 검증 범위는 `WAREHOUSE.md`, `ExceptionCargo` 보존은 `configure_cargo_variety.py`, 파생 Fab 재질은 `Content/Warehouse/Cargo/BoxesPalletsPack/HeavyTest/Materials/` (사용 파생 에셋 Git 포함, `RUNTIME_ASSETS.md`) |
| 구역 위치 한글 UI·층별 표시·메뉴/이름표/안내의 공통 스타일 | `WarehouseAreaLabel.h/.cpp`, `WarehouseUIStyle.h`, `Scripts/configure_area_labels.py`, `Scripts/verify_area_labels_pie.py` | 작업자 이름표는 `WarehouseWorker.h/.cpp`, HUD·설정·비상 안내는 `msc_vrPlayerController.cpp`, 배치와 사용 규칙은 `WAREHOUSE.md` |
| 원격 지게차 후방 TPS·마우스 둘러보기·카메라 벽 충돌·1인칭 복귀·하단 조작 안내 | `msc_vrCameraManager.h/.cpp`의 `UpdateViewTarget`, `msc_vrCharacter.cpp`의 원격 연결/해제·`DoAim`, `msc_vrPlayerController.cpp`의 `GetCargoReadout`/`BeginPlay`, `verify_interaction_movement_pie.py`의 `-RemoteTPSChecks` | 원격 조작은 `AUTONOMY.md`, UI 표시는 `WAREHOUSE.md`, 화면 캡처는 `-RemoteTPSCapture` |
| 지게차 E/G·안내문 인식·보행 정지·방향 전환 | `msc_vrCharacter.cpp`의 `GetInteractionTarget`, `WarehousePlayerMovement`, `Scripts/verify_arcade_player_pie.py` | `msc_vrPlayerController.cpp`의 `GetCargoReadout`, `AUTONOMY.md`, `PHYSICS.md` |
| 입구 입고/출고 대기 구역·노란 선·팔레트/충전소 재배치·적재 자동 배정 | `Scripts/warehouse_staging_layout.py`, `Scripts/configure_inbound_area.py`, `Scripts/verify_shipping_staging_pie.py`, `WarehouseInboundZone.h/.cpp` | 한글 표지는 `configure_area_labels.py`, 맵은 `WAREHOUSE.md`, 예약은 `AUTONOMY.md`, 전체 운반 검사는 `verify_inbound_area_pie.py`, 경로·지지는 `WarehouseForkliftAI.cpp` |
| 초기 랙 재고 랩핑·NPC 입고 확정·1초 흰 포장 표시·파손 가능한 랩·팔레트 묶음 보관 | `msc_vrGameMode::StartPlay`, `WarehousePallet::InitializeRackWrapping`, `WarehouseInboundZone.h/.cpp`, `WarehousePalletWrapping.cpp`, `Scripts/verify_startup_rack_wrapping_pie.py`, `Scripts/verify_wrapping_white_pie.py` | 시작 시 랙의 실제 받침 관계로 초기 묶음을 생성하며 저장 배치의 상태는 덮어쓰지 않음. 재질 생성은 `Scripts/prepare_pallet_wrap.py`, 재고 UI는 `WarehouseComputer`, 하중은 `WarehouseDamageSystem`, 배치 그룹은 `WarehouseLayoutEditor`; 사용은 `WAREHOUSE.md`, 물리 가정은 `PHYSICS.md` |
| 공통 충돌·마찰·관성·실제 강체 구동 | `PHYSICS.md`, `WarehousePhysics.h/.cpp`, `WarehouseForkliftPhysics.cpp`, `WarehouseWorker.cpp` | `WarehouseDamageSystem`, `WarehouseElevator`, `Config/DefaultEngine.ini`, `Scripts/prepare_warehouse_dynamics.py`, `Scripts/verify_warehouse_contact_physics.py` |
| 실제 Chaos 물리·주행·운반·손상 검증 | `PHYSICS.md`의 검증 표, `Scripts/verify_native_forklift_motion_pie.py`, `Scripts/verify_warehouse_contact_physics.py`, `Scripts/verify_native_damage_pie.py` | 승강기 호출은 `Scripts/verify_native_elevator_pie.py`, 저장된 창고 시작 상태는 `Scripts/verify_dynamic_warehouse_startup.py`; 과거 동기식 검사는 현재 강체 검증에 쓰지 않음 |
| 점프 착지·바닥·앉기/일어서기 충돌체 | `WarehousePlayerMovement`, `msc_vrCharacter.cpp`의 `DoJumpStart`/`SetLocomotionInput`, `Scripts/verify_arcade_player_pie.py` | CharacterMovement의 바닥·계단·경사·머리 여유 검사; 이전 동적 사람 검사는 `PHYSICS.md`의 날짜별 이력 |
| 랙·화물 재배치와 지게차 2/3/4대 스트레스 검사 | `Scripts/verify_fleet_layout_stress_pie.py` | 실제 저장 창고의 재배치·운반 및 별도 교차·후퇴·우회·안전 정지 사례; 결과는 `Saved/Testing/FleetLayoutStress/Report.json` |
| 창고 작업자·역할 이름표·배치 | `Source/msc_vr/WarehouseWorker.h/.cpp`, `Scripts/configure_warehouse_workers.py`, `Scripts/verify_warehouse_workers.py` | `WAREHOUSE.md`의 역할별 작업자, 기본 플레이어 전신 메시 |
| 3층 복층·승강기·층간 운반 | `Scripts/configure_mezzanine.py`, `Source/msc_vr/WarehouseElevator.h/.cpp`, `WarehouseForkliftAI.cpp` | `MEZZANINE.md`, `Scripts/verify_mezzanine.py`, `Scripts/verify_mezzanine_pie.py`, `Scripts/verify_dynamic_forklift_transfer_pie.py`; 관찰 층 선택은 PlayerController |
| 팀원 범용 승강기 모델·4층 호출대·문닫힘·물리 문턱 | `ELEVATOR_MODEL.md`, `WarehouseElevator.h/.cpp`, `Scripts/apply_cargo_elevator.py`, `Scripts/extend_cargo_elevator_fourth_floor.py` | 모델은 `Art/Equipment/CargoElevator`·`Content/Warehouse/Elevator`; native 운행은 `verify_cargo_elevator_pie.py`, 문틀/콜스탠드 추가·삭제·층수 검사는 `verify_elevator_model_layout_pie.py` |
| 범용 승강기 실제 층 버튼·공통 호출등·현재층·사람/지게차 동승과 중간 정차 | `WarehouseElevator::RequestHumanCall`/`RequestHumanDestination`/`QueueStop`/`CanExit`, `msc_vrCharacter::ToggleCarry`, `Scripts/verify_kinematic_human_elevator_pie.py` (플레이어), `Scripts/verify_human_elevator_pie.py` (이전 동적 사람 이력) | 공통 층 대기열과 차량 고유 목적층을 분리하고 실제 문·데크·합산 하중을 유지한다. 사용 기준은 `MEZZANINE.md`; 사용 중 편집 제한은 `WarehouseBuildingLayout`·`WarehouseLayoutEditor` |
| 범용/화물용 승강기 구분·팔레트 한 개 전용 타워 모델·E 호출/발송 | `MEZZANINE.md`, `WarehousePalletLift.h/.cpp`, `Scripts/build_pallet_lift.py`, `Scripts/apply_pallet_lift.py`, `Art/Equipment/PalletLift/` | `Content/Warehouse/PalletLift/`, `Scripts/verify_native_pallet_lift_pie.py`; 배치 공용 개구부는 `WarehouseElevatorLayout`, 기존 AGV 운반은 `WarehouseElevator`만 사용 |
| 창고 배치·랙·화물·조명 | `WAREHOUSE.md`, `Scripts/build_first_person_warehouse.py`, `Content/FirstPerson/Lvl_FirstPerson.umap` | `Content/__ExternalActors__/FirstPerson/Lvl_FirstPerson/` (엔진이 생성한 액터 데이터). F1 물품 초기화는 `WarehouseLayoutEditor::ResetScatteredCargo`와 기존 배치·받침 검사 사용 |
| 빈 랙·구석 빈 팔레트 더미·손으로 팔레트 쌓기 | `Scripts/configure_empty_storage.py`, `msc_vrCharacter.cpp`의 `FindPlacement`/`TryPlaceOnPallet`, `Scripts/verify_arcade_carry_placement_pie.py` | `Scripts/configure_warehouse_strength.py`, `WAREHOUSE.md`의 양손 운반과 적재; 플레이어 예외는 `PHYSICS.md` |
| 전 층 공통 팔레트 보관 랙·단일 추가 원형·피킹 추후 계획 | `Scripts/configure_unified_racks.py`, `WarehouseLayoutInventory::CapturePrototypes`, `Scripts/verify_layout_inventory_pie.py` | 주랙 프레임8부품·안전 데크2개와 하중은 `configure_warehouse_strength.py`; 기존 주소·그룹과 화물 보존, 재생성은 `apply_real_world_scale.py`·`configure_empty_storage.py`; 사용·검증은 `WAREHOUSE.md` |
| 지게차 기준 실측 크기·공통 보관 랙·통로·팔레트·트럭 | `Scripts/apply_real_world_scale.py`, `Scripts/verify_real_world_scale.py`, `WAREHOUSE.md`의 실제 크기 기준 | `VNSL14_SPEC.md`, 창고/외부 에셋 배치 스크립트 |
| 트럭 후면 개방·적재함 내부·택배 적재·착석 운전기사 | `Scripts/configure_truck_interior.py`, `Scripts/verify_truck_interior_pie.py`, `WarehouseLogisticsTruck.h/.cpp`, `Scripts/verify_truck_driver_pie.py`, `WAREHOUSE.md`의 트럭 내부 절 | 맵의 `TRK_` 액터, `Content/Warehouse/Exterior/TruckInterior/` (사용 파생 메시 Git 포함, `RUNTIME_ASSETS.md`); 운전자 연출·검증은 `TRUCK_LOGISTICS_DESIGN.md` |
| 건물 외관·트럭 진입로·하역장 | `WAREHOUSE.md`의 외부 에셋 선정/설치 상태, `Scripts/build_warehouse_exterior.py`, `Scripts/verify_warehouse_exterior.py` | 맵의 `EXT_` 액터, `Content/Warehouse/Exterior/Materials/` |
| 그래픽 설정·밝기·자동 노출 | `msc_vrPlayerController::OpenGraphicsSettings`와 `FWarehouseExposureView`, `Config/DefaultEngine.ini`의 AutoExposure | F1 하위 메뉴, 로컬 설정 저장, 인게임 시야의 후처리 |
| 배치·충돌 검증 | `Scripts/verify_first_person_warehouse.py`, `Scripts/verify_forklift_training.py` | 실제 에디터의 충돌 뷰/플레이 테스트 |
| 화물 품목·밀도/부피별 무게·상자 크기·향후 트럭 입고 규칙 | `CARGO_RULES.md`, `Source/msc_vr/WarehouseCargo.h/.cpp`, `Scripts/configure_cargo_variety.py`, `Scripts/verify_cargo_rules.py` | `Scripts/import_boxes_pallets_pack.py`, `Content/Warehouse/Cargo/BoxesPalletsPack/` (사용 파생 에셋 Git 포함, `RUNTIME_ASSETS.md`), `SourceAssets/Cargo/BoxesPalletsPack/` (원본 팩 Git 제외), `Scripts/download_cargo_assets.ps1`, `Scripts/import_cargo_assets.py`, `Content/Warehouse/Cargo/PolyHaven/`, `SourceAssets/Cargo/PolyHaven/`, `Scripts/verify_cargo_variety_pie.py`; 화면 표시는 PlayerController, 하중은 DamageSystem |
| 상자·적재 팔레트 집기·즉시 손 제어·막힘 취소 | `msc_vrCharacter.h/.cpp`의 `GetHeldCargoGroup`/`MoveHeldGroup`/`DropCargo`, `Scripts/verify_arcade_carry_placement_pie.py`, `WarehouseCargo`, `WarehousePallet` | 운반 묶음은 `PlayerHeldCargo` 태그로 편집을 차단; 사용은 `WAREHOUSE.md`, 물리 경계는 `PHYSICS.md` |
| 온전한 상자·낙하 안정성·팔레트 동적 물리 | `Scripts/prepare_intact_cargo_physics.py`, `Scripts/apply_intact_cargo_physics.py`, `Scripts/verify_cargo_pallet_physics_pie.py` | `WarehouseCargo.cpp`의 `ConfigureCarryPhysics`, `msc_vrCharacter.cpp`의 `DropCargo`, `WarehousePallet.cpp`; 로컬 파생 메시 `SM_Carton_Intact_1/2`, `SM_Pallet_110` |
| 캐릭터 즉시 이동·카메라 동기화·보행 애니메이션 | `WarehousePlayerMovement`, `msc_vrCharacter.cpp`의 `UpdatePlayerMovement`, `WarehouseLocomotionAnimInstance`, `Scripts/verify_arcade_player_pie.py` | `PHYSICS.md`, 모션 설치는 `TEAM_ASSETS.md`, 1인칭 복사는 `Content/FirstPerson/Anims/` |
| Game Animation Sample 모션 교체·리타게팅·방향/속도별 보행·앉기·점프/착지 | `Scripts/import_game_animation_sample.py`, `Scripts/configure_game_animation_sample.py`, `WarehouseLocomotionAnimInstance.h/.cpp`, `Content/Warehouse/AnimationSample/` (사용32개 에셋 Git 포함) | `TEAM_ASSETS.md`의 Git/LFS 받기·선택적 모션 재생성, `RUNTIME_ASSETS.md`의 정확한 목록, `WAREHOUSE.md`의 적용 범위, 플레이어 이동은 `WarehousePlayerMovement`/`msc_vrCharacter`, NPC 물리는 `WarehouseWorker`, 운반·스마트폰은 `WarehouseCarryAnimInstance`, `verify_arcade_player_pie.py` |
| 양손 운반 자세·걷기 연결·뒤통수 가림·외부 시점 손 접촉 | `Source/msc_vr/WarehouseCarryAnimInstance.h/.cpp`, `msc_vrCharacter.cpp`의 `InitializeCarryPresentation`/`InitializeCarryMesh`/`UpdateCarryPose` | `Scripts/verify_view_and_wheel_fixes_pie.py`, `Scripts/verify_character_drive_response_pie.py`, `Scripts/verify_two_hand_carry.py`, `Content/FirstPerson/Anims/`; 외부 운반/스마트폰은 `RemoteOperatorWorldMesh`를 공유 |
| 지게차 가속·제동·자리 회전·1.8m/s·수동 입력 지연/주기적 정지 | `WarehouseForkliftPhysics.cpp`, `WarehouseForkliftRemote.cpp`, `Scripts/verify_remote_drive_continuity_pie.py` | `msc_vrCharacter::UpdateRemoteControl`, `apply_forklift_drive_tuning.py`, 기존 보행/운전자 외형은 `verify_character_drive_response_pie.py`, `VNSL14_SPEC.md`, `PHYSICS.md` |
| 운반 물체 반투명·시야 확보 | `msc_vrCharacter.cpp`의 `TryPickupCargo`/`DropCargo`, `msc_vrCharacter.h`의 `CarryOpacity` | `Scripts/prepare_carry_material.py`, `Content/Warehouse/Materials/M_CarryTransparent.uasset`, `Scripts/verify_two_hand_carry.py` |
| 차량별 운반 대상 외곽선·남은 경로/승강기 진입·하차 바닥 화살표 | `WarehouseTransportVisualizer.h/.cpp`, `WarehouseForklift::GetDisplayRoute`, `msc_vrPlayerController::PlayerTick` | `Scripts/prepare_transport_outline.py`, `Scripts/verify_transport_visuals_pie.py`, `Scripts/verify_elevator_route_visuals_pie.py`, `Content/Warehouse/Materials/M_TransportOutline.uasset`, `M_RouteArrow.uasset`; 표시 규칙은 `WAREHOUSE.md` |
| 자율 작업·자체 점검·경로·팔레트 인식·작업 큐/보고 | `AUTONOMY.md`, `Source/msc_vr/WarehouseForkliftAI.cpp`, `WarehouseAutonomyTypes.h`, `Scripts/configure_forklift_autonomy.py` | `Scripts/verify_forklift_autonomy.py`, `Scripts/verify_forklift_autonomy_pie.py`, `WarehouseForklift.h/.cpp` |
| 자율 운행 1초 장애물 확인·수동에서는 탐색/예측 정지 제외 | `WarehouseForklift.cpp`의 `RefreshObstacleChecks`/`ClearToMove`, `WarehouseForkliftAI.cpp`의 `FollowRoute`, `WarehouseForkliftRemote.cpp`의 `RemotePoseClear` | `AUTONOMY.md`, `Scripts/verify_obstacle_interval_pie.py`는 `verify_remote_drive_continuity_pie.py`의 호환 진입점; 실제 물리 충돌은 `WarehousePhysics`/`WarehouseForkliftPhysics` |
| 포크 끼임·후진 재삽입·접촉 탈출·우회 | `WarehouseForkliftRecovery.cpp`, `WarehouseForkliftAI.cpp`, `WarehouseForklift.cpp`의 `StopFor`/`ClearToMove`, `Scripts/verify_forklift_recovery_pie.py` | `AUTONOMY.md`, 구동력은 `WarehouseForkliftPhysics.cpp`와 `PHYSICS.md` |
| 지게차 끼임 비상 UI·경고음 | `WarehouseForkliftRecovery.cpp`의 `RecoveryFault`, `msc_vrPlayerController.cpp`의 `UpdateEmergencyAlerts`/`PlayEmergencyAlarm` | `AUTONOMY.md`, `Scripts/verify_forklift_recovery_pie.py`의 `-RecoveryCapture` |
| 지게차 E 시작·운반·사람 감지·충돌 | `Source/msc_vr/WarehouseForklift.h/.cpp`, `msc_vrCharacter.cpp` | `Scripts/verify_forklift_training.py`, 맵 생성 스크립트의 지게차 배치 |
| 1층 지게차 2대·개별 작업·G 스마트폰 원격 조작 | `Source/msc_vr/WarehouseForkliftRemote.cpp`, `msc_vrCharacter.h/.cpp`, `Scripts/configure_dual_forklifts.py` | `AUTONOMY.md`, `Scripts/verify_dual_forklifts_remote_pie.py`; 양손 자세는 `WarehouseCarryAnimInstance`, 안내창은 `msc_vrPlayerController`, 중복 배정은 `WarehouseForkliftAI` |
| 원격 연속 주행·동시 전후진/조향·포크와 바닥 접촉 진단 | `Scripts/verify_remote_drive_continuity_pie.py`, `Scripts/verify_remote_floor_contact_pie.py`, `WarehouseForkliftRemote.cpp`, `WarehouseForkliftPhysics.cpp` | 전자는 `-RemoteCombinedSteering -RemoteRun=name`으로 최대 입력의 전후진/좌우 회전·반복 조향·제동을 검사하며 결과는 `Saved/Testing/RemoteCombined_20261103/`에 보존. 후자는 저장된 바닥 메시/이음새와 원본 리그의 낮은/높은 포크 전후진 비교다. native 입력 API 검사이며 성능과 검증 범위는 `PHYSICS.md` |
| 원격 조작 캐릭터·스마트폰 30% 반투명·종료 시 비활성화 | `msc_vrCharacter.cpp`의 `SetRemoteCharacterFade`/`BeginRemoteControl`/`EndRemoteControl`, `Scripts/prepare_remote_character_fade.py` | `Content/Warehouse/Materials/RemoteCharacter/`, `Scripts/verify_character_drive_response_pie.py`; 조작 규칙은 `AUTONOMY.md` |
| 질량·과적·충격 손상·랙 붕괴 | `Source/msc_vr/WarehouseDamageSystem.h/.cpp`, `Scripts/configure_warehouse_strength.py`, `Scripts/verify_warehouse_strength.py`, `Scripts/verify_warehouse_strength_pie.py`, `WAREHOUSE.md`의 하중·손상 절 | `WarehouseForklift.cpp`의 접촉/고장 처리, `prepare_warehouse_assets.py`의 볼록 충돌 복사본 |
| VNSL14 사양·하중·속도·배터리·충전 | `VNSL14_SPEC.md`, `Source/msc_vr/WarehouseForklift.h/.cpp`, `WarehouseChargingStation.h/.cpp` | `WarehousePallet.h/.cpp`, `Scripts/apply_orange_agv.py`, `Scripts/verify_forklift_training.py` |
| 주황 AGV 모델·바퀴·기계 리그·PBR 재질 | `REFINED_AGV.md`, `Scripts/prepare_refined_agv.py`, `Scripts/apply_refined_agv.py`, `Source/msc_vr/WarehouseForklift.cpp` | 바퀴 위치만 복원은 `Scripts/restore_front_wheel_mounts.py`; `SourceAssets/OrangeAGV/orange_agv_refined.fbx`, `Content/Warehouse/AGV/Meshes/`, `Content/Warehouse/AGV/Materials/`, `Scripts/verify_refined_agv.py`, `Scripts/verify_view_and_wheel_fixes_pie.py`, `Scripts/verify_refined_agv_pie.py`; 기존 prepare/apply Orange AGV 스크립트는 과거 모델 복원용 |
| 팔레트 구멍·포크 정렬·삽입 조건 | `Source/msc_vr/WarehousePallet.h/.cpp`, `WarehouseForklift.cpp` | `Scripts/verify_forklift_training.py` |
| 공통 목재 팔레트 모델·재질 | `WarehousePallet.cpp`, `Scripts/apply_real_world_scale.py`, `Scripts/prepare_warehouse_assets.py` | 원본 `Content/Scene_Warehouse/Assets/MS/3D/Ind_War_Storage_Pallet_Wood_Worn_01/`; 공통 실측 물리 복사본 `Content/Warehouse/Physics/SM_Pallet_110.uasset` (준비 스크립트로 재생성) |
| 정적 삼각형·동적 볼록 충돌 에셋 | `Scripts/prepare_warehouse_assets.py`, `Source/msc_vr/WarehouseCargo.cpp` | `Content/Warehouse/Collision/`, `Content/Warehouse/Physics/` (사용 파생 에셋 Git 포함) |
| 물리 실측·LiDAR·경로 계획 확장 | `PHYSICS.md`의 실측 전 가정, `AUTONOMY.md`의 경로·인식 범위 | `WarehouseForkliftPhysics.cpp`, `Config/DefaultEngine.ini`, 관련 레벨/블루프린트 |
| 별도 Agv 동역학·LiDAR·내비게이션 모듈 | `Source/msc_vr/Agv/FORKLIFT_NAVIGATION.md`, 같은 폴더의 관련 컴포넌트 | `Scripts/verify_agv_*.py`; 현재 맵 지게차의 자율 작업은 `WarehouseForkliftAI.cpp` |
| 센서·고정 건물 지도·관측 정보 경계·1초 검사·원격 분리 | `AUTONOMY.md`, `WarehouseForkliftPerception.cpp`, `Agv/AgvShadowSensors.h/.cpp`, `Scripts/verify_forklift_sensors_pie.py` | `-HybridKnowledgeChecks`는 입고 등록만 된 미관측 팔레트가 Hybrid 경로를 막지 않는지도 검사한다. 지도 태그·독립 시험 차량의 운용 맵 제외는 `Scripts/configure_sensor_structure_tags.py`, 경로 연결은 `WarehouseForkliftAI`, 원격은 `WarehouseForkliftRemote`. 별도 타이어/주행 AI는 연결하지 않음 |
| 즉시 이동·카메라 동기화·무게 제한 없는 집기·팔레트 적재 | `Source/msc_vr/WarehousePlayerMovement.h/.cpp`, `msc_vrCharacter.h/.cpp`, `WarehouseCargo.h/.cpp`, `Scripts/verify_arcade_player_pie.py` | `WAREHOUSE.md`의 플레이어 조작, 기존 운반/파손 검사 |
| 설정 메뉴·전지적 관찰 카메라·지붕 숨김·F1 와이어프레임 충돌 | `Source/msc_vr/msc_vrPlayerController.h/.cpp`, `Config/DefaultInput.ini`의 `DebugExecBindings`, `Scripts/configure_observer_view.py` | `Scripts/verify_view_and_wheel_fixes_pie.py`, `Scripts/verify_observer_view_pie.py`, `Scripts/verify_warehouse_interaction_pie.py`, `Saved/Config/WindowsEditor/Game.ini` (로컬 설정) |
| 전지적 카메라 앞 가까운 벽 페이드·원본 재질 복원 | `WarehouseObserverWallFade.h/.cpp`, `msc_vrPlayerController::PlayerTick`, `Scripts/prepare_observer_wall_fade.py`, `Scripts/verify_observer_wall_fade_pie.py` | 대상 `ObserverFadeWall` 태그도 준비 스크립트가 저장. 로컬 팔레트·파생 재질은 `Content/Warehouse/Materials/ObserverWalls/`, 설치는 `TEAM_ASSETS.md`, 동작은 `WAREHOUSE.md` |
| 1인칭 조작·카메라 | `Source/msc_vr/msc_vrCharacter.*`, `msc_vrPlayerController.*`, `msc_vrCameraManager.*` | `Content/FirstPerson/Blueprints/`, `Content/Input/`, `Config/DefaultInput.ini` |
| 시작 맵·게임 모드 | `Config/DefaultEngine.ini`, `Source/msc_vr/msc_vrGameMode.*`, `Content/FirstPerson/Blueprints/` | `msc_vr.uproject` |
| Fab 창고 에셋·팀원 설치 | `TEAM_ASSETS.md` (Git/LFS·누락 진단·선택적 원본 재생성), `WAREHOUSE.md`, `Scripts/prepare_warehouse_assets.py`, `.gitignore` | `Content/Scene_Warehouse/` 원본 팩 |
| 외부 간소화·트럭·도로·녹지 | `Scripts/simplify_warehouse_exterior.py`, `Scripts/verify_simple_exterior_pie.py`, `WAREHOUSE.md`의 외부 절 | 현재 식생20개만 제거·손상 프로필 정리·생존 액터 보존 검사. 트럭은 `Content/VehicleVarietyPack/`; 전체 외부 재생성은 `build_warehouse_exterior.py`·`apply_exterior_fab_assets.py`(현재 배치를 재생성하므로 간소화에 사용하지 않음). 미사용 식생 팩은 `TEAM_ASSETS.md`의 과거 출처 |
| 구조 문서 갱신 | `AGENTS.md`, `Scripts/update_structure_summary.ps1`, 이 문서 | 없음 |
| Unreal MCP 연결·공식 도구 조회·자동 시작 복구 | `MCP_SETUP.md`, `.codex/config.toml`, `msc_vr.uproject`, `Config/DefaultEditorPerProjectUserSettings.ini` | 연결 검사는 `Scripts/verify_mcp.py`; 에셋 설치는 `TEAM_ASSETS.md` |

`Scripts/build_first_person_warehouse.py`를 다시 실행하면 `WH_` 액터를 재생성하고 기존 템플릿 장애물을 제거하며 `EXT_` 외부 환경은 유지한다. `Scripts/build_warehouse_exterior.py`는 `EXT_` 액터만 재생성한다. 다른 작업자의 레벨 변경이 있으면 실행 전 확인한다. 바이너리 `.umap`/`.uasset`과 World Partition 외부 액터 파일은 텍스트처럼 직접 편집하지 않는다.

## 현재 경로 구조

아래 구역은 `AGENTS.md`의 PowerShell 명령으로 갱신한다. 대용량 에셋 파일과 엔진 생성 캐시는 개별 열거하지 않는다.

<!-- STRUCTURE:START -->
```text
msc_vr/
  AGENTS.md
  AUTONOMY.md
  CARGO_RULES.md
  CHARGER_MODEL.md
  COLLISION_POLICY.md
  ELEVATOR_MODEL.md
  FLEET_ALGORITHM_COMPARISON.md
  MCP_SETUP.md
  MEZZANINE.md
  msc_vr.uproject
  PHYSICS.md
  PLAY_MODE.md
  PROJECT_STRUCTURE.md
  README.md
  REFINED_AGV.md
  RUNTIME_ASSETS.md
  SIMULATION_ROADMAP.md
  TEAM_ASSETS.md
  TRUCK_LOGISTICS_DESIGN.md
  VNSL14_SPEC.md
  WAREHOUSE.md
  WAREHOUSE_SERVICES_MODEL.md
  Config/
    DefaultEditor.ini
    DefaultEditorPerProjectUserSettings.ini
    DefaultEngine.ini
    DefaultGame.ini
    DefaultInput.ini
  Scripts/
    analyze_warehouse_profile.py
    apply_agv_charger.py
    apply_cargo_elevator.py
    apply_exterior_fab_assets.py
    apply_forklift_drive_tuning.py
    apply_intact_cargo_physics.py
    apply_orange_agv.py
    apply_pallet_lift.py
    apply_real_world_scale.py
    apply_refined_agv.py
    apply_visual_fixes.py
    apply_warehouse_services.py
    audit_runtime_assets.py
    build_agv_charger.py
    build_agv_motion_test.py
    build_cargo_elevator.py
    build_cat_accessory.py
    build_column_protectors.py
    build_conveyor_model.py
    build_first_person_warehouse.py
    build_four_way_pallet.py
    build_orange_agv.py
    build_pallet_lift.py
    build_warehouse_exterior.py
    build_warehouse_play_stages.py
    build_warehouse_services.py
    capture_dense_warehouse_services.py
    capture_warehouse_play_ui.py
    capture_warehouse_services.py
    compare_prediction_profiles.py
    configure_area_labels.py
    configure_cargo_variety.py
    configure_carryable_cargo.py
    configure_charger_start_positions.py
    configure_dual_forklifts.py
    configure_empty_storage.py
    configure_fleet_corridors.py
    configure_forklift_autonomy.py
    configure_four_way_pallet.py
    configure_game_animation_sample.py
    configure_heavy_test_cargo.py
    configure_inbound_area.py
    configure_mezzanine.py
    configure_multi_truck_docks.py
    configure_observer_view.py
    configure_sensor_structure_tags.py
    configure_shipping_system.py
    configure_truck_departure_doors.py
    configure_truck_interior.py
    configure_unified_racks.py
    configure_warehouse_computer.py
    configure_warehouse_layout.py
    configure_warehouse_services_collision.py
    configure_warehouse_strength.py
    configure_warehouse_waiting_bays.py
    configure_warehouse_workers.py
    convert_agv_original5_cm.py
    convert_agv_refined_cm.py
    diagnose_pickup_approach_pie.py
    diagnose_upper_rack_pickup_pie.py
    download_cargo_assets.ps1
    expand_large_cargo.py
    export_agv_charger.py
    export_agv_counterbalance.py
    export_agv_refined.py
    export_cargo_elevator.py
    export_orange_agv_unreal.py
    export_warehouse_services.py
    extend_cargo_elevator_fourth_floor.py
    import_agv_original5.py
    import_agv_refined.py
    import_boxes_pallets_pack.py
    import_cargo_assets.py
    import_game_animation_sample.py
    install_warehouse_transport_lab.py
    optimize_project_storage.py
    place_agv_in_warehouse.py
    prepare_carry_material.py
    prepare_intact_cargo_physics.py
    prepare_observer_wall_fade.py
    prepare_orange_agv.py
    prepare_orange_agv_unreal.py
    prepare_original_body.py
    prepare_pallet_wrap.py
    prepare_refined_agv.py
    prepare_remote_character_fade.py
    prepare_transport_outline.py
    prepare_warehouse_assets.py
    prepare_warehouse_dynamics.py
    preview_warehouse_services.py
    profile_periodic_hitches_pie.py
    profile_warehouse_pie.py
    refine_agv_original_proportions.py
    refine_cargo_elevator_call_stands.py
    refine_warehouse_services_layout.py
    relocate_warehouse_workers_outside.py
    render_cargo_elevator.py
    render_warehouse_layout_icons.py
    restore_front_wheel_mounts.py
    revise_agv_counterbalance.py
    simplify_warehouse_exterior.py
    update_structure_summary.ps1
    verify_agv_dynamics.py
    verify_agv_hazards.py
    verify_agv_localization.py
    verify_agv_navigation.py
    verify_agv_safety.py
    verify_agv_safety_pie.py
    verify_agv_warehouse.py
    verify_agv_warehouse_pie.py
    verify_alert_dismiss_pie.py
    verify_arcade_carry_placement_pie.py
    verify_arcade_player_pie.py
    verify_area_labels_pie.py
    verify_autonomous_rolling_steering_pie.py
    verify_building_lift_four_floors_pie.py
    verify_building_saved_map_pie.py
    verify_building_services_pie.py
    verify_building_shaft_layout_pie.py
    verify_building_tiles_pie.py
    verify_cargo_elevator_pie.py
    verify_cargo_pallet_physics_pie.py
    verify_cargo_rules.py
    verify_cargo_variety_pie.py
    verify_carry_regression_suite.py
    verify_carry_response_pie.py
    verify_character_drive_response_pie.py
    verify_charger_wiring_pie.py
    verify_collision_policy_pie.py
    verify_computer_dashboard_pie.py
    verify_construction_editor_pie.py
    verify_conveyor_layout_pie.py
    verify_conveyor_transport_pie.py
    verify_conveyor_turntable_pie.py
    verify_dual_elevator_session_pie.py
    verify_dual_forklifts_remote_pie.py
    verify_dynamic_forklift_transfer_pie.py
    verify_dynamic_warehouse_startup.py
    verify_elevator_model_layout_pie.py
    verify_elevator_passenger_exit_pie.py
    verify_elevator_route_visuals_pie.py
    verify_empty_storage_pie.py
    verify_estimated_navigation_pie.py
    verify_first_person_warehouse.py
    verify_fleet_layout_stress_pie.py
    verify_fleet_traffic_pie.py
    verify_fleet_workflow_pie.py
    verify_floor_wiring_workers_pie.py
    verify_focus_ui_pie.py
    verify_forklift_autonomy.py
    verify_forklift_autonomy_pie.py
    verify_forklift_focus_pie.py
    verify_forklift_handling_pie.py
    verify_forklift_recovery_pie.py
    verify_forklift_repair_pie.py
    verify_forklift_sensors_pie.py
    verify_forklift_training.py
    verify_forklift_work_control_pie.py
    verify_four_way_pallet_pie.py
    verify_heavy_test_cargo_pie.py
    verify_human_elevator_pie.py
    verify_human_landing_pie.py
    verify_inbound_area_pie.py
    verify_inbound_wrap_pie.py
    verify_instant_rack_carry_pie.py
    verify_interaction_movement_pie.py
    verify_kinematic_human_elevator_pie.py
    verify_large_cargo_pie.py
    verify_layout_editing_ui_pie.py
    verify_layout_editor_pie.py
    verify_layout_inventory_pie.py
    verify_load_aware_localization_pie.py
    verify_localization_improvements_pie.py
    verify_logged_column_pickup_pie.py
    verify_mapped_elevator_transport_pie.py
    verify_mcp.py
    verify_mezzanine.py
    verify_mezzanine_pie.py
    verify_multi_truck_docks.py
    verify_native_charger_layout_pie.py
    verify_native_damage_pie.py
    verify_native_elevator_pie.py
    verify_native_forklift_motion_pie.py
    verify_native_pallet_lift_pie.py
    verify_observer_view_pie.py
    verify_observer_wall_fade_pie.py
    verify_obstacle_interval_pie.py
    verify_orange_agv_export.py
    verify_pickup_reposition_pie.py
    verify_prediction_interval_pie.py
    verify_rack_neighbor_insertion_pie.py
    verify_real_world_scale.py
    verify_receiving_inspection_pie.py
    verify_refined_agv.py
    verify_refined_agv_pie.py
    verify_remote_drive_continuity_pie.py
    verify_remote_floor_contact_pie.py
    verify_repeating_inbound_pie.py
    verify_runtime_storage.py
    verify_sensor_calibration_pie.py
    verify_sensor_view_ui_pie.py
    verify_shared_charging_pie.py
    verify_shipping_saved_map_pie.py
    verify_shipping_staging_pie.py
    verify_shipping_workflow_pie.py
    verify_simple_exterior_pie.py
    verify_simulation_speed_pie.py
    verify_startup_rack_wrapping_pie.py
    verify_support_snapshot_pie.py
    verify_transport_benchmark_pie.py
    verify_transport_visuals_pie.py
    verify_truck_departure_doors_pie.py
    verify_truck_driver_pie.py
    verify_truck_interior_pie.py
    verify_two_hand_carry.py
    verify_vehicle_damage_recovery_pie.py
    verify_view_and_wheel_fixes_pie.py
    verify_warehouse_computer_pie.py
    verify_warehouse_contact_physics.py
    verify_warehouse_experiment_building.py
    verify_warehouse_experiment_guards.py
    verify_warehouse_experiment_transport.py
    verify_warehouse_experiment_ui.py
    verify_warehouse_experiments_pie.py
    verify_warehouse_exterior.py
    verify_warehouse_interaction_pie.py
    verify_warehouse_loading_pie.py
    verify_warehouse_play_pie.py
    verify_warehouse_session_pie.py
    verify_warehouse_strength.py
    verify_warehouse_strength_pie.py
    verify_warehouse_workers.py
    verify_work_control_dispatch_pie.py
    verify_work_speed_pie.py
    verify_wrapping_white_pie.py
    warehouse_staging_layout.py
    wrap_orange_agv_labels.py
  Source/
    msc_vr.Target.cs
    msc_vrEditor.Target.cs
    msc_vr/
      msc_vr.Build.cs
      msc_vr.cpp
      msc_vr.h
      msc_vrCameraManager.cpp
      msc_vrCameraManager.h
      msc_vrCharacter.cpp
      msc_vrCharacter.h
      msc_vrGameMode.cpp
      msc_vrGameMode.h
      msc_vrPlayerController.cpp
      msc_vrPlayerController.h
      WarehouseAreaLabel.cpp
      WarehouseAreaLabel.h
      WarehouseAutonomyTypes.h
      WarehouseBuildingLayout.cpp
      WarehouseBuildingLayout.h
      WarehouseCargo.cpp
      WarehouseCargo.h
      WarehouseCarryAnimInstance.cpp
      WarehouseCarryAnimInstance.h
      WarehouseChargerWiring.cpp
      WarehouseChargerWiring.h
      WarehouseChargingStation.cpp
      WarehouseChargingStation.h
      WarehouseComputer.cpp
      WarehouseComputer.h
      WarehouseComputerDashboard.cpp
      WarehouseComputerDashboard.h
      WarehouseComputerUI.cpp
      WarehouseComputerUILegacy.cpp
      WarehouseConstructionEditor.cpp
      WarehouseConstructionEditor.h
      WarehouseConveyor.cpp
      WarehouseConveyor.h
      WarehouseDamageSystem.cpp
      WarehouseDamageSystem.h
      WarehouseElevator.cpp
      WarehouseElevator.h
      WarehouseElevatorLayout.cpp
      WarehouseElevatorLayout.h
      WarehouseExperimentMetrics.cpp
      WarehouseExperimentMetrics.h
      WarehouseExperimentStorage.cpp
      WarehouseExperimentStorage.h
      WarehouseExperimentSubsystem.cpp
      WarehouseExperimentSubsystem.h
      WarehouseExperimentUI.cpp
      WarehouseExperimentUI.h
      WarehouseFleetCoordinator.cpp
      WarehouseFleetCoordinator.h
      WarehouseFocusDirector.cpp
      WarehouseFocusDirector.h
      WarehouseFocusUI.cpp
      WarehouseFocusUI.h
      WarehouseForklift.cpp
      WarehouseForklift.h
      WarehouseForkliftAI.cpp
      WarehouseForkliftNavQuery.h
      WarehouseForkliftParking.cpp
      WarehouseForkliftPerception.cpp
      WarehouseForkliftPhysics.cpp
      WarehouseForkliftRecovery.cpp
      WarehouseForkliftRemote.cpp
      WarehouseForkliftWorkControl.cpp
      WarehouseInboundZone.cpp
      WarehouseInboundZone.h
      WarehouseLayoutEditor.cpp
      WarehouseLayoutEditor.h
      WarehouseLayoutIcons.cpp
      WarehouseLayoutIcons.h
      WarehouseLayoutInventory.cpp
      WarehouseLayoutInventory.h
      WarehouseLayoutSnap.cpp
      WarehouseLayoutSnap.h
      WarehouseLoading.cpp
      WarehouseLoading.h
      WarehouseLocomotionAnimInstance.cpp
      WarehouseLocomotionAnimInstance.h
      WarehouseLogisticsTruck.cpp
      WarehouseLogisticsTruck.h
      WarehouseObserverWallFade.cpp
      WarehouseObserverWallFade.h
      WarehouseOperationsSettings.cpp
      WarehouseOperationsSettings.h
      WarehouseOperationsUI.cpp
      WarehouseOperationsUI.h
      WarehousePallet.cpp
      WarehousePallet.h
      WarehousePalletLift.cpp
      WarehousePalletLift.h
      WarehousePalletWrapping.cpp
      WarehousePerformance.h
      WarehousePhysics.cpp
      WarehousePhysics.h
      WarehousePlayerMovement.cpp
      WarehousePlayerMovement.h
      WarehousePlayMode.cpp
      WarehousePlayMode.h
      WarehouseShippingOperations.cpp
      WarehouseShippingSystem.cpp
      WarehouseShippingSystem.h
      WarehouseSimulationClock.cpp
      WarehouseSimulationClock.h
      WarehouseTransportVisualizer.cpp
      WarehouseTransportVisualizer.h
      WarehouseUIStyle.h
      WarehouseWaitingBay.cpp
      WarehouseWaitingBay.h
      WarehouseWorker.cpp
      WarehouseWorker.h
      Agv/
      Variant_Horror/
        UI/
      Variant_Shooter/
        AI/
        UI/
        Weapons/
  Content/
    __ExperimentTests/
    __ExternalActors__/
    __ExternalObjects__/
    AgvTest/
    Characters/
      Mannequins/
    Collections/
    Developers/
    EuropeanBeech/
      Foliage/
      Geometry/
      Maps/
      Materials/
      Textures/
    FirstPerson/
      Lvl_FirstPerson.umap
      Anims/
      Blueprints/
    GV_FreeShrubsPack/
      Demo/
      GlobalFoliageActor/
      Maps/
      Materials/
      Meshes/
      Textures/
    Input/
      Actions/
      Touch/
    LevelPrototyping/
      Interactable/
      Materials/
      Meshes/
      Textures/
    MSPresets/
      MS_Foliage_Material/
    Python/
      __pycache__/
    Scene_Warehouse/
    Variant_Horror/
      Lvl_Horror.umap
      Blueprints/
      Input/
      UI/
    Variant_Shooter/
      Lvl_Shooter.umap
      Anims/
      Blueprints/
      Input/
      UI/
    VehicleVarietyPack/
      Blueprints/
      Maps/
      Materials/
      Meshes/
      Skeletons/
      Textures/
    Warehouse/
      AGV/
      AnimationSample/
      Cargo/
      ChargingStation/
      Collision/
      Conveyor/
      Elevator/
      Exterior/
      Maps/
      Materials/
      PalletLift/
      Physics/
      Play/
      Services/
      UI/
    Weapons/
      GrenadeLauncher/
      Pistol/
      Rifle/
  Art/
  Build/
  SourceAssets/
```
<!-- STRUCTURE:END -->

`Content/Scene_Warehouse/`는 Fab 팩이며 게임이 참조하는 파일만 기존 경로로 Git에 포함한다. 정확한 범위는 `Config/RuntimeAssets.json`, 받는 방법과 출처는 `TEAM_ASSETS.md`·`RUNTIME_ASSETS.md`를 따른다. `Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/`, `.vs/`는 생성물/캐시이므로 보통 탐색 대상이 아니다. `Variant_Horror`, `Variant_Shooter`, `Characters`, `Weapons`, `LevelPrototyping`은 현재 창고 기능의 핵심이 아닌 템플릿 콘텐츠다.
