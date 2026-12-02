# 메인 선별 반영 안내 (지게차 주행 브랜치)

메인 담당자(또는 메인 담당 AI)가 주행 브랜치의 변경을 **골라서 메인에 옮길 때** 보는 문서다. 항목마다 문제·원인·수정 위치·검증·주의점을 적었다. 항목끼리는 서로 독립이라 하나씩 따로 가져가도 된다. 메인이 최우선이며, 메인 쪽에서 다른 방식으로 다시 짜도 된다.

## 기준

| 항목 | 값 |
| --- | --- |
| 브랜치 | `feature/forklift-nav` |
| 기준 메인 | `1f534836` (2026-12-01 플레이 모드 잠금과 진행 저장 추가) |
| 바뀐 파일 | `WarehouseForklift.h`, `WarehouseForklift.cpp`, `WarehouseForkliftAI.cpp`, `WarehouseForkliftRecovery.cpp`, `WarehouseFleetCoordinator.cpp` |
| 정보 경계 | 실제 위치를 읽지 않은 이동 물체 정보는 쓰지 않음. 높이 여유는 공개된 건물·고정 랙 지도(`SensorKit->FindKnownCandidates`)만 사용. 원격 조작·`AgvNavigator`·타이어·안전 모듈은 건드리지 않음 |
| 건드리지 않은 파일 | `WarehouseElevator.cpp`·`.h`, 맵(.umap) |

**아직 메인에 없는 이전 항목**: 크게 틀어진 하중(4° 초과)의 랙 하역 전 안전 정지는 커밋 `5aaa3823`에 있다(태그 `archive/forklift-nav-1129`, 이전 브랜치 `feature/forklift-nav-1129`는 정리함). 설명은 그 태그의 같은 이름 문서 1번 항목을 본다. 같은 문서의 2·3번 승강기 항목은 메인 `da67e6b1`에 반영되었다.

## 1. 랙 위쪽 보 아래에 꽉 찬 화물: 들기 높이 제한과 빈 포크 철수

- **문제** (s9, 2026-11-26·12-01): 위쪽 보(Z 238cm) 바로 아래 1.5cm에 화물 윗면(236.5cm)이 있는 칸에서 평소처럼 10.5cm를 들었다. 화물이 보에 닿아 팔레트에서 밀려났다(`LOAD SLIPPED`). 들린 하중이라 복구도 거부되어 고장으로 끝났다.
- **수정**:
  - `WarehouseForkliftAI.cpp`의 `LiftLoad`, 들기를 시작하는 첫 프레임에서 여유 높이를 잰다. 대상은 하중 윗면부터 뒤로 160cm 빠져나갈 길까지이고, 공개된 건물 지도에서 위쪽 구조물과의 높이 차를 구한다.
  - 2cm를 남기고 그만큼만 든다(`PickupLiftCm`, 최대 10.5cm). 로그는 `AGV_PICKUP_LIFT_HEADROOM`이다.
  - 들 수 있는 높이가 4cm 미만이면(팔레트가 받침에서 떨어질 수 없음) 아무것도 들지 않는다. 대신 `bAbandonPickup`을 켜고 `DepartPickup`으로 빈 포크를 뺀다. 로그는 `AGV_PICKUP_HEADROOM_ABANDON`이다.
  - `TravelHeight`에서 `bAbandonPickup`이면 `TryDeferCurrentWork`로 작업을 넘기고, 그 팔레트를 600초 보류한다. 보류할 수 없으면 `LOAD TOO TALL FOR SLOT HEADROOM - OPERATOR REQUIRED` 고장이다.
  - `WarehouseForklift.cpp`의 `ClearToMove` 대상 접촉 목록에 `DepartPickup && bAbandonPickup`을 추가했다. 빈 포크가 그 팔레트에서 빠지는 접촉만 허용한다. 이게 없으면 `AGV_PERCEIVED_PART_BLOCK`으로 못 빠졌다.
  - `WarehouseForkliftRecovery.cpp`의 `BeginRecovery`: `DepartPickup` 중 `bAbandonPickup`이면 경로 없이 `TravelHeight`로 재개한다. 그 밖의 `DepartPickup`은 기존 운반 복구와 같다.
  - `WarehouseForklift.h`: `PickupLiftCm`, `bAbandonPickup`을 추가했다. 두 값은 `LiftLoad` 첫 프레임마다 초기화된다.

## 2. 고장 난 차량이 통로를 막을 때 뒤 차량의 연쇄 고장 방지

- **문제** (s9): 1호가 고장 나자, 1호의 통로 점유를 기다리던 2호가 10초 뒤 `TRAFFIC NO SAFE ESCAPE - OPERATOR REQUIRED`로 같이 고장 났다. 고장 차량은 비켜 줄 수 없으므로 기다려도 풀리지 않는다.
- **수정**:
  - `WarehouseFleetCoordinator.cpp`의 `Permit`, 기존 `"관제: 통로 점유 · 안전 공간 확인 중"` 대기 바로 앞에 분기를 넣었다.
  - 막은 차량이 `Fault`이거나 `bEmergencyBlocked`이면 `"관제: <차량> 고장 · 작업자 복구 대기"`로 기다린다.
  - 10초 뒤에는 `TryDeferCurrentWork`로 다른 작업을 먼저 하게 한다. 로그는 `FLEET_FAULTED_BLOCKER_DEFER`이다. 보류할 수 없으면(하중을 든 상태 등) 고장 내지 않고 계속 기다린다.

## 3. 승강기 6cm 문턱에 걸친 바퀴의 접촉 방향 보정

- **문제** (s2, 메인 `93f5094d` 이후): 3층 승강기 탑승(`ElevatorBoard`) 중 `LoadWheelR`가 승강장 슬래브 모서리에 닿아 `OBSTACLE / CONTACT`가 30초 반복됐다. 그 뒤 `OBSTACLE TIMEOUT - CLEAR ROUTE` 고장이 났고, 같은 시드에서 3번 모두 재현됐다. 문턱 간격을 6cm로 넓히기 전(11-29)에는 같은 시나리오가 통과했다.
- **원인** (진단 로그로 확인):
  - 반지름 7.99cm 바퀴가 틈에 걸쳐 0.64cm 내려앉는다. 허용치 0.785cm 안이라 물리적으로는 정상이다.
  - 다음 이동 검사(sweep)가 슬래브 모서리 안 0.1mm에서 시작한다. 이때 Chaos는 겹침 해소 방향을 normal로 준다(Z 0.483). 원통 바퀴가 모서리에 닿는 실제 방향은 Z 0.92다.
  - `AWarehouseElevator::IsCertifiedLandingSeam`은 normal Z 0.90 이상을 요구하므로 문턱을 장애물로 판정했다.
- **수정**:
  - `WarehouseForklift.cpp`의 `ClearToMove`에서 `IsCertifiedLandingSeam`을 부르기 직전에 처리한다. 대상은 `Hit.bStartPenetrating`인 바퀴 접촉뿐이다.
  - 그 경우 "모서리 접점 → 바퀴 중심" 벡터에서 차축(차체 오른쪽) 성분을 뺀 회전면 normal로 바꿔 넘긴다.
  - 승강기 쪽 검사 조건(간격·내려앉음·양쪽 지지면·PLC 허가)은 그대로다. `WarehouseElevator.cpp`는 바꾸지 않았다.
- **주의**: 이 보정은 문턱 통과 판정에 넘기는 값에만 쓴다. 통과로 인정되지 않으면 원래 `Hit`으로 기존 접촉 판정을 한다.

## 검증 (2026-12-02, 헤드리스 `-nullrhi`, 기준 메인 `1f534836` + 이 변경)

| 시험 | 결과 |
| --- | --- |
| s2 (수동 무작위, 시드 2, 8분, 2대) | 고장 0, 완료 4. 3층 탑승·하차 정상 (수정 전: 승강기 `OBSTACLE TIMEOUT` 고장) |
| s3 (시드 3) | 고장 0, 완료 3 |
| s9 (시드 9) | 완료 3. 보 여유 1.5cm 칸에서 빈 포크 철수, 화물 접촉 0, 2호 연쇄 고장 없음. 남은 고장 1건은 아래 미해결 2번 |
| s12 (시드 12) | 고장 0, 완료 4 |
| s6 (시드 6) | 완료 2. 남은 고장 1건은 아래 미해결 1번 |
| 두 대 동시 운반 (`play_two_forklifts.py`) | 2대 모두 입고·출고 완료, 448초, 고장 0, 접촉 0 |

## 미해결 (이 변경과 무관, 기존부터 있음)

1. **s6 짐 실은 뒤 갇힘**: (5,−203) 랙에서 짐을 실은 뒤 앞은 랙, 뒤는 바닥 팔레트(X≈250)에 막힌다. `PlanDelivery`의 출발 경로가 없어 `PALLET APPROACH SPACE BLOCKED` 고장이 난다. 집기 전에 실은 상태의 출구를 먼저 확인하거나, 배치를 조정해야 한다.
2. **s9 남쪽 벽 옆 바닥 칸**: 약 13° 돌아간 바닥 칸(벽 `WH_Wall_S_Left` 옆)에 경로를 다시 짜서 도착하면 옆으로 46cm, 방향으로 9° 어긋난다. 벽 때문에 다시 맞출 자리가 없어 `NO CLEAR PRECISE RACK APPROACH` 등으로 고장 난다.
