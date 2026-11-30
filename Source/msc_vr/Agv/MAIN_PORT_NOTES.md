# 메인 선별 반영 안내 (지게차 주행 브랜치)

메인 담당자(또는 메인 담당 AI)가 주행 브랜치의 변경을 **골라서 메인에 옮길 때** 보는 문서다. 항목마다 문제·원인·수정 위치·검증·주의점을 적었다. 항목끼리는 서로 독립이라 하나씩 따로 가져가도 된다. 메인이 최우선이며, 메인 쪽에서 다른 방식으로 다시 짜도 된다.

## 기준

| 항목 | 값 |
| --- | --- |
| 브랜치 | `feature/forklift-nav-1129` |
| 기준 메인 | `8c77cb00` (2026-11-29 지게차 집기 출발과 출고 하역 복구) |
| 이 변경 커밋 | `5aaa3823` (2026-11-30 틀어진 하중 안전 정지와 위층 승강기 복구 개선) |
| 바뀐 파일 | `WarehouseForklift.h`, `WarehouseForkliftAI.cpp`, `WarehouseForkliftRecovery.cpp` |
| 정보 경계 | 실제 위치를 읽지 않은 이동 물체 정보는 쓰지 않음. 원격 조작·`AgvNavigator`·타이어·안전 모듈은 건드리지 않음 |

이전 브랜치 `feature/forklift-nav-main`(`f1cf67eb`)은 메인 `33bd4c97`에 선별 반영이 끝나 참고용이다. 그 커밋의 "제자리 회전 후 직진 랙 접근"은 메인에 들어가지 않았다. 아래 1번 안전 정지가 들어가면 그 기능은 필요 없다.

## 1. 크게 틀어진 하중의 랙 하역 전 안전 정지

- **문제**: 팔레트가 포크 위에서 크게 틀어진 채(QA 7.4°, 시험 13°) 랙에 넣으려 하면, 30cm를 들어 올린 상태로 랙 옆판에 걸려 멈춘다. 들린 하중이라 자동 복구가 거부되어 운영자 고장(`RECOVERY REQUIRES SAFE FLOOR / LOW LOAD`)으로 끝난다. 7.4°에서는 랙과 실제로 접촉했다.
- **원인**: 지게차는 옆으로 움직일 수 없다. 틀어진 하중을 칸과 평행하게 넣으려면 차체가 칸 축과 같은 각도로 비스듬히 직진해야 하고, 그 동안 팔레트가 옆으로 밀린다. 랙 칸 폭은 옆판 사이 250cm(팔레트 2개)로, 팔레트 하나 기준 좌우 여유가 약 7.5cm다. 넣는 거리 약 110cm에 대해 약 4°가 한계다. 10° 하중은 칸에 들어가며 약 19cm 밀려 옆판(Y −1083~−1075)과 겹쳤다(`AGV_PERCEIVED_POSE_BLOCK kind=published-building part=PalletMesh`). 판정이 과도하게 엄격해서가 아니라 실제로 부딪히는 경로다.
- **수정**:
  - `WarehouseForkliftAI.cpp`의 `AlignUnload` 처리에서 기존 `PlannedRackLoadYaw` 재정렬 블록 **바로 앞**에 넣었다.
  - 조건은 랙 목적지, `DropHeight>5`, `!bRouteStarted`, 그리고 하중 상대 각도를 가장 가까운 90° 배수에서 뺀 값이 `RackLoadSkewLimitDeg`(4°)를 넘는 경우다.
  - 이때 `FaultAI("LOAD SKEWED ON FORKS - REPICK REQUIRED")`로 멈추고, 로그 `AGV_RACK_LOAD_SKEW_STOP`(skew, limit, load_yaw, lift)를 남긴다.
  - `WarehouseForklift.h`의 `RackRealignCount` 아래에 `static constexpr float RackLoadSkewLimitDeg=4.f;`를 추가했다.
- **효과**: 하중이 이동 높이(10.5cm)에 있는 채로 랙 앞에서 멈춘다. 운영자가 내려놓고 다시 집기 쉽다.
- **하지 않은 것**: 바닥에 내려놓고 자동으로 다시 집는 동작은 포크 삽입 코드(메인 담당)와 맞물려 넣지 않았다. 필요하면 이 고장 이유를 시작점으로 쓰면 된다.
- **검증 (2026-11-29, 헤드리스, `-nullrhi`, 기준 메인 `8c77cb00` + 이 변경)**:

  | 시험 | 결과 |
  | --- | --- |
  | h13 (자동, 시드 2, 13° 틀기) | skew 11.22° 정지, lift 10.5, 접촉 0 |
  | f7 (자동, 시드 1, 7.4° 틀기) | skew 7.42° 정지, lift 10.5, 접촉 0 |
  | 두 대 동시 운반 | 랙 하역 5, 고장 0 |
  | s2 · s3 · s12 (수동, 8분) | 잘못된 정지 0. 결과는 이전과 같음. s3 고장 1건은 아래 2번에서 해결한 위층 문제 |

## 2. 승강기 타기 전 단계의 복구 허용 (위층 고장)

- **문제**: 2·3층에서 고장이 반복됐다. 시드 1·2·3·6·17 시험에서 4건이 났다.
  - s1: 승강기로 출발하자마자 `DRIVE COMMANDED BUT NO PHYSICAL PROGRESS`.
  - s3: 승강기 앞에서 5cm 어긋나 `ROUTE MISALIGNED`.
  - s2 (2회, 같은 지점 −1010, 727, 799): 짐을 집은 뒤 막혀 `OBSTACLE TIMEOUT`.
- **원인**: 다른 층 작업을 받으면 승강기 앞까지 **바닥을 달리는 동안에도** `bFloorTransfer`가 켜져 있다. 그래서 1층에서는 되는 일반 복구(후진 후 재경로)가 막혔다.
  - `BeginRecovery`는 즉시 운영자 고장을 냈다.
  - `WaitingObstacle`은 `RECHECK PATH`와 `OBSTACLE / NO CLEAR ROUTE`만 30초 반복했다.
- **수정**:
  - `WarehouseForkliftRecovery.cpp`의 `BeginRecovery`:
    - `From`이 `ElevatorApproach` 또는 `ElevatorCall`이면 `bFloorTransfer` 거부에서 뺐다. 들린 하중(`LiftOffset>20`) 거부는 그대로다.
    - 복구 목표 `switch`에 두 상태를 추가했다. 목표는 `ElevatorQueuePose`가 있으면 그것, 없으면 `Elevator->WaitingPose(TransferFromFloor)`이고, 복구 후 `ElevatorApproach`로 돌아간다.
    - `#include "WarehouseElevator.h"`를 추가했다.
  - `WarehouseForkliftAI.cpp`의 `WaitingObstacle`:
    - 재개 상태가 위 두 단계이면 **처음 10초는 예전처럼 재확인하며 대기**하고, 그 뒤에는 일반 복구로 넘어간다.
    - 10초 대기를 넣은 이유: 승강기 앞을 막는 것은 대개 승강기를 쓰는 다른 차량이다. 바로 후진하니 뒤에 막혀 `RECOVERY WITHDRAW BLOCKED`가 났다(s6, 수정 중 1차 시험).
  - 승강기 안·탑승 중·하차 중(`ElevatorWait`·`ElevatorBoard`·`ElevatorRide`·`ElevatorExit`)은 예전처럼 복구하지 않는다.
- **주의**: `TryHybridReplanHere`는 처음부터 승강기 상태를 걸러내므로 바꾸지 않았다. 목표가 `IdlePose`로 가는 일은 없다.

## 3. 승강기 호출 전 차체 방향 정렬

- **문제**: 2번 수정 뒤 s3에서 승강기 앞까지는 복구됐지만, 차체가 5.6° 틀어진 채 서서 타는 도중 옆으로 5cm를 넘게 벗어났다(`ElevatorBoard`의 `ROUTE MISALIGNED`, 승강기 안이라 복구 불가).
- **원인**: `ElevatorCall`의 `MovePrecise(Landing)`은 옆 오차만 확인하고 방향 오차는 그대로 둔다. 탑승 직선은 길어서 작은 방향 오차가 옆 오차로 커진다.
- **수정**:
  - `WarehouseForkliftAI.cpp`의 `ElevatorCall`에서 `MovePrecise` 성공 뒤, `RequestTransfer` 앞에 넣었다.
  - 승강기 축(`Elevator` 회전 yaw 또는 그 반대 방향 중 가까운 쪽)과 1° 넘게 어긋나면 정지 후 `CommandTurn`으로 제자리에서 맞춘다. 바닥 도크 정렬과 같은 방식이다.

## 2·3번 검증 (2026-11-30, 헤드리스, 수동 시드 1·2·3·6·17 각 8분)

| 항목 | 수정 전 (메인 기준) | 수정 후 |
| --- | --- | --- |
| 위층(높이 800) 고장 | 4건 | 0건 |
| 승강기 층간 이동 / 하차 | — | 11 / 11 |
| 들린 하중 복구 거부 | 2건 이상 | 0건 |

- s2의 같은 지점은 이제 `OBSTACLE / NO CLEAR ROUTE` 복구 후 계속 진행한다.
- s17의 승강기 앞 5cm 어긋남도 복구됐다.
- s6의 1층 고장 2건(`PALLET APPROACH SPACE BLOCKED`, `RECOVERY WITHDRAW BLOCKED`)은 위층과 무관하며, 이전에도 있던 1층 문제다. 이번 범위가 아니다.
- 확인 범위는 헤드리스 무작위 시험뿐이다. 렌더링을 켠 Lvl_FirstPerson 실행 확인은 아직 하지 않았다.

## 남은 문제 (미구현)

- 크게 틀어진 하중의 자동 재집기 (1번 참고)
- 1층 s6 후진 막힘, s9 하중 미끄러짐과 두 차량 비켜나기 실패 (이전부터 있던 문제)
- 위치 추정 최대 오차가 일부 구간에서 38cm까지 순간적으로 커지는 문제
