# Rotorflight Governor (Rotorflight RF Governor) 매뉴얼 — ELECTRIC 모드

**작성일**: 2026-11-13
**기준 코드**: `src/main/flight/governor.c`, `src/main/pg/governor.c`, `src/main/pg/pid.c`, `src/main/flight/mixer.c`
**대상**: Rotorflight 4.6.x 계열, RF Configurator, CLI
**전제**: BLHeli_32 / AM32 계열 ESC의 RPM(양방향 DShot 텔레메트리) 사용

---

## 목차

1. [개요](#1-개요)
2. [사전 준비: RPM 신호와 필수 설정](#2-사전-준비rpm-신호와-필수-설정)
3. [Governor 동작 원리](#3-governor-동작-원리)
4. [상태 머신](#4-상태-머신)
5. [Throttle 항목 — 동작 방법](#5-throttle-항목--동작-방법)
6. [Throttle 항목 — 세팅 방법](#6-throttle-항목--세팅-방법)
7. [Bypass 항목 — 동작 방법](#7-bypass-항목--동작-방법)
8. [Bypass 항목 — 세팅 방법](#8-bypass-항목--세팅-방법)
9. [ELECTRIC 모드 튜닝 절차](#9-electric-모드-튜닝-절차)
10. [CLI 전체 설정 예시](#10-cli-전체-설정-예시)
11. [트러블슈팅](#11-트러블슈팅)
12. [부록 A: 파라미터 레퍼런스](#12-부록-a-파라미터-레퍼런스)
13. [부록 B: 기본값 덤프](#13-부록-b-기본값-덤프)

---

## 1. 개요

Rotorflight Governor는 **헤드스피드(메인 로터 회전수)를 일정하게 유지**하는 소프트웨어 서보(governor)입니다.

- 명령(collective) 변화, 배터리 전압 강하, 부하 변화와 무관하게 목표 헤드스피드를 유지합니다.
- 스풀업/스풀다운 속도를 제한하여 ESC/모터/기어에 무리를 주지 않습니다.
- RPM 신호 상실, 모터 정지, 과전압 등 비정상 상황을 감지하고 안전하게 저하/복구합니다.
- **ELECTRIC / NITRO** 모드는 "완전한 governor"(PID 제어), **DIRECT** 모드는 "외부 governor + 소프트 스풀업", **LIMIT** 모드는 "스로틀 제한만" 동작합니다.

### ELECTRIC 모드가 다른 점

| 항목 | DIRECT / LIMIT | ELECTRIC / NITRO |
|---|---|---|
| 헤드스피드 제어 | 없음(스로틀 직접) | PID로 능동 제어 |
| RPM 신호 | 불필요 | **필수** (없으면 부팅 시 강제 OFF + arming 차단) |
| 프리컴(collective/cyclic/yaw) | 제한적 | 전 구간 적용 |
| TTA(Tail Torque Assist) | DIRECT ACTIVE에서 스로틀에 비례 적용 | ELECTRIC에서 오차 항으로 환산 적용 |
| 전압 보상 / 동적 최소 스로틀 | 불가 | 가능 |
| 스풀업 PID 제어 | 불가 | 가능 (`gov_use_pid_spoolup`) |

---

## 2. 사전 준비: RPM 신호와 필수 설정

### 2.1 Governor가 요구하는 RPM 소스

`governorInit()`은 다음 중 하나라도 "빠른 RPM 소스"로 인식되면 governor를 시작합니다.

| RPM 소스 | 조건 | governor 사용 |
|---|---|---|
| `RPM_SRC_DSHOT_TELEM` | `dshot_bidir = ON` + DShot 프로토콜 + `motor_poles` 설정 | **가능 (권장)** |
| `RPM_SRC_FREQ_SENSOR` | 외부 RPM 센서(광학/홀) + `feature FREQ_SENSOR` | 가능 |
| `RPM_SRC_ESC_SENSOR` | Castle Link, Hobbywing 등 ESC 시리얼 텔레메트리 | **불가** (속도가 느려 governor 미지원) |
| 없음 | — | 불가 |

> **BLHeli RPM**은 BLHeli_32 / AM32의 **양방향 DShot 텔레메트리(eRPM)**를 의미합니다. 이것은 `RPM_SRC_DSHOT_TELEM`이므로 ELECTRIC governor를 그대로 사용할 수 있습니다.
>
> 반대로 "ESC 시리얼 텔레메트리(Castle Link 등)"로 RPM을 받는 경우는 governor가 거부됩니다.

### 2.2 필수 CLI 설정

```text
feature GOVERNOR
dshot_bidir = ON
motor_poles = 12          # 모터 실제 극수(자석 수). 예: 12N14P 모터는 12
main_rotor_gear_ratio = 12,134   # [피니언, 메인기어] = 12/134 = 0.0896
gov_mode = ELECTRIC
```

- `motor_poles`가 0이면 RPM 소스가 `NONE`이 되어 governor가 동작하지 않습니다.
- `main_rotor_gear_ratio`는 `[분자, 분모]`이며 `mainGearRatio = N / D`입니다.
  - 헤드스피드 = 모터 RPM × (N / D)
  - 예: 12T 피니언 / 134T 메인기어 → 0.0896 → 모터 20,000 RPM → 헤드스피드 1,792 RPM
- 페일세이프에서 스로틀 채널이 최소값 이하로 떨어지도록 설정해야 합니다(→ THROTTLE_OFF).

### 2.3 스로틀 채널 활성 범위(Active Range)

`getThrottle()`은 스로틀 채널을 **0.0 ~ 1.0**으로 정규화합니다. 이때 기준이 되는 범위가 스로틀 활성 범위입니다.

| 설정 | 기본값 | 설명 |
|---|---|---|
| `rc_min_throttle` | 0(자동) | 활성 범위 하한(µs). 0이면 `rc_center - rc_deflection*0.9` |
| `rc_max_throttle` | 0(자동) | 활성 범위 상한(µs). 0이면 `rc_center + rc_deflection*0.9` |
| `rc_center` | 1500 | 중앙값 |
| `rc_deflection` | 510 | 편심량 |

- 기본 자동값: `1500 - 510*0.9 = 1041` ~ `1500 + 510*0.9 = 1959` µs
- **ELRS 1100~1900 µs**를 쓴다면 반드시 아래처럼 명시합니다.

```text
set rc_min_throttle = 1100
set rc_max_throttle = 1900
```

- 이 범위 **미만**이면 `isThrottleOff()`가 참이 되어 모터가 정지(THROTTLE_OFF)합니다.
- `offThrottle = rc_min_throttle - 5` µs (5 µs 데드밴드)
- **Arming 조건**: 스로틀이 이 범위보다 낮아야(즉 스로틀 OFF) ARM이 가능합니다.

---

## 3. Governor 동작 원리

### 3.1 전체 신호 흐름

```mermaid
flowchart LR
    A[RC 스로틀 채널] --> B[rc.throttle 0..1]
    B --> C{govGetInputThrottle}
    C -->|NORMAL| D[그대로 사용]
    C -->|SWITCH| E[헤드스피드 %로 변환]
    C -->|FUNCTION| F[IDLE/AUTO/MAX 3단]
    D --> G[상태 머신]
    E --> G
    F --> G
    H[RPM 텔레메트리] --> I[gov_rpm_filter LPF]
    I --> J[currentHeadSpeed = motorRPM × gear]
    J --> G
    G --> K[throttleOutput 0..1]
    K --> L[Mixer ST 입력]
    L --> M[Motor 출력]
    M --> N[min_throttle ~ max_throttle µs / DShot 48~2047]
```

- governor는 **PID 루프 레이트**(`mixerUpdate` → `governorUpdate`)로 매 루프 갱신됩니다.
- governor 출력은 0.0 ~ 1.0이며, 믹서 `MIXER_IN_STABILIZED_THROTTLE`에 입력됩니다.
- 믹서 출력 0~1은 모터 출력 단계에서 `min_throttle ~ max_throttle`(Motor 탭)로 환산됩니다.
  - **DShot 프로토콜에서는 `min_throttle`/`max_throttle`이 무시되고 항상 48~2047을 사용**합니다.
  - PWM/아날로그 프로토콜에서만 `min_throttle`/`max_throttle`이 유효합니다.
  - 스로틀 0 → `min_command`(기본 1000, DShot은 0 = 정지)

### 3.2 헤드스피드 계산

```text
motorRPM          = getMotorRawRPMf(0)            // DShot eRPM / (poleCount/2)
filteredRPM       = PT2 LPF(motorRPM, gov_rpm_filter)
currentHeadSpeed  = filteredRPM × mainGearRatio
fullHeadSpeedRatio= currentHeadSpeed / gov_headspeed
```

### 3.3 RPM 품질 판정

| 상수 | 값 | 의미 |
|---|---|---|
| `GOV_HS_DETECT_RATIO` | 0.05 | 목표 헤드스피드의 5% 이상 회전해야 "회전 중"으로 인정 |
| `GOV_HS_DETECT_DELAY` | 200 ms | 위 조건이 200 ms 이상 유지되어야 `motorRPMGood` |
| `GOV_RPM_ERROR_RATIO` | 0.01 | 1% 미만이면 RPM 에러 |
| `GOV_HS_INVALID_THROTTLE` | 0.10 | 스로틀 10% 초과 + RPM 1% 미만이면 에러 |
| `GOV_HS_GLITCH_DELTA` | 0.25 | 필터값과 원신호 차이가 목표의 25% 초과 시 글리치 |
| `GOV_HS_GLITCH_LIMIT` | 2.0 | 원신호가 목표의 200% 초과 시 글리치 |

- `motorRPMGood = true`가 되는 순간부터 SPOOLUP/RECOVERY 진행이 가능합니다.
- 글리치/에러가 발생하면 `motorRPMGood = false` → FALLBACK(또는 IDLE)로 이동합니다.

---

## 4. 상태 머신

ELECTRIC/NITRO 모드의 상태 전이는 다음과 같습니다.

| 상태 | 진입 조건 | 동작 | 종료 조건 |
|---|---|---|---|
| `THROTTLE_OFF` | Disarm, 스로틀 OFF | 출력 0 (min_command) | 스로틀 ON → IDLE |
| `THROTTLE_IDLE` | OFF에서 스로틀 ON | 입력 스로틀을 `idle~handover` 범위로 제한, `gov_startup_time` 상승 / `gov_spooldown_time` 하강 | 스로틀 > handover **그리고** RPM 정상 → SPOOLUP |
| `THROTTLE_HOLD` | ACTIVE에서 스로틀 OFF | 스풀다운, `gov_throttle_hold_timeout` 내 복귀 시 빠른 복구 | 스로틀 > handover + RPM 정상 → RECOVERY / 타임아웃 → OFF or IDLE |
| `SPOOLUP` | IDLE에서 스로틀 > handover + RPM 정상 | `gov_spoolup_time` 속도로 스로틀 상승(또는 PID 스풀업) | 헤드스피드 ≥ 요청의 99% 또는 스로틀 ≥ max의 95% → ACTIVE |
| `RECOVERY` | HOLD/FALLBACK/BYPASS에서 복귀 | `gov_recovery_time` 속도로 빠르게 상승 | 99% 도달 또는 95% 스로틀 → ACTIVE |
| `ACTIVE` | SPOOLUP/RECOVERY 완료 | **PID 제어**(P+I+C+D+F) | 스로틀 OFF → HOLD / 스로틀 < handover → AUTOROTATION or HOLD / RPM 상실 → FALLBACK |
| `FALLBACK` | ACTIVE에서 RPM 상실 | I-term + F(옵션) × `fallbackRatio`로 추정 스로틀 | RPM 정상 → RECOVERY / 스로틀 < handover → HOLD or AUTOROTATION |
| `AUTOROTATION` | ACTIVE에서 스로틀 < handover + auto 범위 | 스로틀 직접 전달(상승 제한) | 스로틀 > handover + RPM 정상 → BAILOUT / auto 미만 → IDLE / 타임아웃 → IDLE |
| `BAILOUT` | AUTOROTATION에서 스로틀 복귀 | `gov_recovery_time`으로 빠르게 상승 | 99% 도달 → ACTIVE |
| `BYPASS` | `BOXGOVBYPASS` 스위치 ON + 스로틀 > handover | collective → 스로틀 곡선 직접 전달(초기 1회 레이트 제한) | 스위치 OFF → RECOVERY(또는 IDLE) |

> **중요**: BYPASS는 스로틀이 handover보다 **높을 때만** 활성화됩니다. 스로틀이 낮으면 일반 governor 동작을 합니다.

---

## 5. Throttle 항목 — 동작 방법

Configurator의 **Governor → Throttle** 항목은 governor가 스로틀 채널을 해석하는 방식과 각 상태의 스로틀 속도/범위를 결정합니다.

### 5.1 Throttle Type (`gov_throttle_type`)

| 값 | 동작 |
|---|---|
| `NORMAL` | 스로틀 채널을 그대로 사용. handover 이상이면 "RUN", 미만이면 "IDLE". 헤드스피드는 프로파일의 `gov_headspeed` 고정 |
| `SWITCH` | handover 이상에서 **스로틀 스틱 위치 = 헤드스피드 %**. `requestedHeadSpeed = 스로틀 × fullHeadSpeed` (최소 100 RPM). 하한 미만은 IDLE |
| `FUNCTION` | 스로틀 스틱을 3단 스위치처럼 사용: `<33%` → IDLE, `33~66%` → AUTO(오토로테이션), `>66%` → MAX(RUN) |

- `SWITCH`는 **풀 레졸루션 스로틀 채널**이 필요합니다. ELRS 1100~1900처럼 3단 고정값이면 정확한 헤드스피드 선택이 어렵습니다.
- `gov_mode`가 `ELECTRIC` 미만이면 부팅 시 `SWITCH`가 `NORMAL`로 강제 변경됩니다.

**예시 (ELRS 1100/1500/1750, FUNCTION)**

| 스로틀 µs | 정규화 | 상태 |
|---|---|---|
| 1250 | 0.19 | IDLE |
| 1500 | 0.50 | AUTO |
| 1750 | 0.81 | RUN |

### 5.2 Handover Throttle (`gov_handover_throttle`)

- 범위: **10 ~ 100 %**, 기본값 25
- governor가 "RUN"으로 판단하는 최소 스로틀.
- 이 값 미만이면 IDLE(또는 AUTO)로 간주하고 PID 제어를 하지 않습니다.
- 이 값은 **다른 파라미터의 상한을 제한**합니다.
  - `gov_idle_throttle` ≤ `(handover × 10 - 1)` (0.1% 단위) → 즉 idle은 항상 handover보다 낮아야 합니다.
  - `gov_auto_throttle`도 동일한 상한을 공유하며, idle 이상이어야 합니다.
  - `gov_max_throttle` ≥ `handover`
  - `gov_min_throttle` ≥ 10%

### 5.3 Idle / Auto Throttle (`gov_idle_throttle`, `gov_auto_throttle`)

- 단위: **0.1 %** (0 ~ 250 = 0.0 ~ 25.0 %), 기본값 0
- `gov_idle_throttle`: IDLE 상태의 최소 스로틀. 스로틀이 낮아도 이 값 아래로 내려가지 않습니다.
- `gov_auto_throttle`: AUTOROTATION 상태의 최소 스로틀.
- 두 값 모두 handover보다 낮아야 하며, auto는 idle 이상이어야 합니다.

**동작 예 (idle = 8%, handover = 25%)**

```text
스로틀 입력  0% ──────── 8% ────────────── 25% ─────────── 100%
             │          │                 │                 │
          THROTTLE_OFF  IDLE             SPOOLUP           ACTIVE
          (출력 0)   (출력 8%유지)      (상승 제한)      (PID 제어)
```

- `gov_idle_throttle`을 0으로 두면 IDLE에서 출력이 0에 가까워집니다(모터 정지 위험).
- 일반적으로 **모터가 헬리콥터를 구동할 수 있는 최소 스로틀**을 idle로 설정합니다.

### 5.4 스로틀 속도 제한 파라미터

각 파라미터는 **0.1초 단위**이며, 값이 클수록 느립니다. 값이 0이면 제한 없음(즉시).

| 파라미터 | 기본값 | 적용 상태 | 의미 |
|---|---|---|---|
| `gov_startup_time` | 200 | IDLE, THROTTLE_HOLD | 스로틀 상승 속도 제한 |
| `gov_spoolup_time` | 100 | SPOOLUP | 스풀업 상승 속도 제한 |
| `gov_tracking_time` | 50 | ACTIVE | **헤드스피드 목표** 변화 속도 제한 (스로틀 자체는 PID) |
| `gov_recovery_time` | 30 | RECOVERY, BAILOUT, BYPASS 진입 | 빠른 복구 상승 속도 |
| `gov_spooldown_time` | 30 | IDLE, HOLD, AUTOROTATION | 스로틀 하강 속도 제한 |

계산식:

```text
rate = 10 × dt / param        // dt = PID 루프 주기(초)
```

- 전체 0~100% 이동 시간 = `param / 10` 초
- 예: `gov_spoolup_time = 100` → 10초에 0~100% 이동
- `gov_tracking_time`은 헤드스피드 목표 변화 속도이며, `fullHeadSpeed × rate`로 환산됩니다.
- 단, `DIRECT` 모드에서는 `gov_tracking_time`이 ACTIVE 상태의 **스로틀 자체** 변화 속도로 사용됩니다.

### 5.5 타임아웃

| 파라미터 | 단위 | 기본값 | 동작 |
|---|---|---|---|
| `gov_throttle_hold_timeout` | 100 ms | 50 (=5초) | ACTIVE에서 스로틀이 꺼진 뒤 복구 대기 시간. 내에 복귀하면 RECOVERY로 빠르게 재점화 |
| `gov_autorotation_timeout` | 초 | 15 | AUTOROTATION 최대 유지 시간. 0이면 오토로테이션 기능 비활성화 |

### 5.6 ACTIVE 상태의 스로틀 계산

```text
error = (targetHeadSpeed - currentHeadSpeed) / fullHeadSpeed + ttaAdd
P = K × Kp × error
C = K × Ki × error × dt          // 적분(속도형)
D = K × Kd × d(error)/dt
F = K × Kf × (collectiveFF + cyclicFF + yawFF)

throttle = (P + I + C + D + F) × voltageCompGain
throttle = constrain(throttle, minThrottle, maxThrottle)
```

- `gov_gain`는 전체 게인(K), `gov_p_gain`/`i_gain`/`d_gain`/`f_gain`는 각 항 게인입니다.
- `gov_*_limit`는 각 항의 상한(%)입니다.
- `gov_use_dyn_min_throttle` + `gov_dyn_min_throttle`를 켜면 목표 헤드스피드에 필요한 최소 스로틀 아래로 내려가지 않습니다.

### 5.7 Bypass가 아닌 "스로틀 직접 전달" 모드

- `LIMIT`: `constrain(getThrottle(), max(idle, minActive), maxThrottle)`
- `DIRECT`: 상태별로 스로틀을 직접 전달하되 상승/하강 속도 제한만 적용

---

## 6. Throttle 항목 — 세팅 방법

### 6.1 기본 권장값 (6S 전기 헬리콥터)

```text
# --- Throttle ---
set gov_throttle_type = NORMAL        # 스로틀 스틱을 스위치처럼 쓰는 경우
set gov_handover_throttle = 25        # RUN 진입 스로틀(%)
set gov_idle_throttle = 80            # 8.0%
set gov_auto_throttle = 0             # 오토로테이션 미사용 시 0
set gov_startup_time = 200            # 20초에 0~100%
set gov_spoolup_time = 100            # 10초에 0~100%
set gov_tracking_time = 50            # 5초에 헤드스피드 0~100%
set gov_recovery_time = 30            # 3초
set gov_spooldown_time = 30           # 3초
set gov_throttle_hold_timeout = 50    # 5초
set gov_autorotation_timeout = 0      # 오토로테이션 미사용
```

### 6.2 헤드스피드 선택 방식별 설정

**A) 스로틀 스틱을 ON/OFF 스위치처럼 (가장 일반적)**

- `gov_throttle_type = NORMAL`
- 송신기 스로틀 곡선: **handover 이상 구간은 100%로 평평하게**, handover 미만은 0 또는 idle
- 헤드스피드는 프로파일의 `gov_headspeed`에 고정

**B) 스로틀 스틱으로 헤드스피드 % 선택**

- `gov_throttle_type = SWITCH`
- 스로틀 스틱 0~100%가 헤드스피드 0~100%에 매핑
- **풀 레졸루션 채널 필요**(ELRS 1100~1900 µs 권장)
- 예: 50% 스틱 → 50% 헤드스피드

**C) 3단 스위치로 IDLE/AUTO/RUN**

- `gov_throttle_type = FUNCTION`
- 스틱 위치: <33% IDLE, 33~66% AUTO, >66% RUN

### 6.3 설정 절차

1. **RPM 확인**: CLI에서 `status` 입력 → DShot RPM 테이블에 eRPM/RPM/Hz가 표시되는지 확인.
2. **기어비 확인**: `main_rotor_gear_ratio`가 실제 기어비와 일치하는지 확인. CLI `status`의 RPM과 실제 헤드스피드(광학 타코)를 비교.
3. **헤드스피드 설정**: `gov_headspeed` (프로파일 단위, RPM).
4. **handover/idle 설정**: 지면에서 모터가 헛돌지 않는 최소 스로틀을 idle로 설정.
5. **스풀업 시간 설정**: ESC/모터가 견디는 속도로. 너무 빠르면 기어 충격, 너무 느리면 반응 지연.
6. **게인 튜닝**: `gov_gain` → `gov_p_gain` → `gov_i_gain` 순으로 조정.
7. **프리컴 튜닝**: collective/cyclic/yaw FF.
8. **비행 테스트**: 블랙박스 또는 `debug_mode = GOVERNOR`으로 확인.

### 6.4 게인 튜닝 가이드

| 증상 | 조정 |
|---|---|
| 스로틀이 과도하게 반응(진동/하울링) | `gov_gain`, `gov_p_gain` 하향 |
| 부하 걸림에도 헤드스피드가 회복되지 않음 | `gov_i_gain` 상향 |
| 스로틀 변동이 심하고 튀는 느낌 | `gov_d_gain` 소폭 상향, `gov_d_filter` 하향 |
| 헤드스피드가 목표에 도달하지 않음 | `gov_f_gain` 상향, `gov_headspeed` 확인 |
| collective 풀 when 헤드스피드가 과도하게 상승 | `gov_collective_ff_weight` 하향 |
| collective 풀 when 꼬리가 돌아감 | `gov_tta_gain` 상향 |

---

## 7. Bypass 항목 — 동작 방법

### 7.1 Bypass란?

- `BOXGOVBYPASS` 스위치가 ON이고 **스로틀이 handover보다 높을 때** governor가 완전히 해제됩니다.
- 출력은 **collective 위치 → 9점 곡선**으로 계산되어 ESC로 전달됩니다.
- 즉 "전통적인 스로틀 곡선"처럼 거동하며, governor PID/프리컴/레이트 제한이 적용되지 않습니다.

### 7.2 활성화 조건

```c
isGovBypass() = IS_RC_MODE_ACTIVE(BOXGOVBYPASS) && throttleInput > handoverThrottle
```

- 스로틀이 handover 미만이면 bypass가 해제되고 일반 governor 동작을 합니다.
- `LIMIT`/`OFF` 모드에서는 bypass가 무시됩니다.
- `DIRECT`/`ELECTRIC`/`NITRO`에서만 동작합니다.

### 7.3 곡선 매핑

- 곡선은 **9개 값**(`gov_bypass_throttle[0..8]`), 값 범위 0~200 = 0~100%(0.5% 단위).
- X축은 **collective 변위**입니다(`-100% ~ +100%`).

```text
collective  -100%  -75%  -50%  -25%   0%   +25%  +50%  +75%  +100%
x              0     1     2     3     4     5     6     7     8
curve index    0     1     2     3     4     5     6     7    (7+1=8)
```

- `x = (collective + 1) × 4` → 0 ~ 8
- `index = constrain(x, 0, 7)` (정수 인덱스)
- `output = curve[index] + (x - index) × (curve[index+1] - curve[index])`
- 즉 9개 값 중 앞 8개가 구간 시작점, 마지막 값이 +100% 지점입니다.
- 출력은 `max(idleThrottle, ~0)` ~ `maxThrottle` 범위로 클램프됩니다.

### 7.4 레이트 제한

- BYPASS 진입 직후에는 `gov_recovery_time` 속도로 목표 스로틀까지 이동합니다.
- 목표에 도달하면 `bypassActive = true`가 되어 이후에는 **레이트 제한 없이 직접 전달**됩니다.
- 스로틀 OFF가 되면 출력이 즉시 0이 됩니다.

### 7.5 적용되는 것 / 적용되지 않는 것

| 항목 | BYPASS |
|---|---|
| governor PID | ✕ |
| 프리컴(collective/cyclic/yaw) | ✕ |
| TTA | ✕ (현재 코드 기준 미적용) |
| RPM 감시/FALLBACK | ✕ |
| 전압 보상 | ✕ |
| dyn min throttle | ✕ |
| 레이트 제한 | 진입 시 1회만 |
| `gov_max_throttle` 클램프 | ○ |
| `gov_idle_throttle` 하한 클램프 | ○ |

### 7.6 종료 동작

- 스위치 OFF + 스로틀 > handover + RPM 정상 → `RECOVERY` (빠른 재점화)
- 그 외 → `THROTTLE_IDLE`
- 스로틀 OFF → `THROTTLE_OFF`

### 7.7 사용 목적

- 외부 governor(ESC 내장 governor)를 사용할 때
- 스로틀 곡선을 직접 시험할 때
- RPM 신호가 불안정할 때 비상용으로 governor를 우회할 때

---

## 8. Bypass 항목 — 세팅 방법

### 8.1 CLI 설정

`gov_bypass_throttle`은 **9개 값을 콤마로 구분**하여 설정합니다.

```text
set gov_bypass_throttle = 0, 20, 50, 80, 100, 130, 160, 184, 200
```

- 값 200 = 100%
- 값 100 = 50%
- 값 0 = 0%

### 8.2 곡선 설계 예시

**예시 A: 리니어(선형) 스로틀 곡선**

| collective | -100% | -75% | -50% | -25% | 0% | +25% | +50% | +75% | +100% |
|---|---|---|---|---|---|---|---|---|---|
| 값 | 0 | 25 | 50 | 75 | 100 | 125 | 150 | 175 | 200 |
| % | 0 | 12.5 | 25 | 37.5 | 50 | 62.5 | 75 | 87.5 | 100 |

**예시 B: 호버 중심의 완만한 곡선 (일반적인 헬리콥터)**

| collective | -100% | -75% | -50% | -25% | 0% | +25% | +50% | +75% | +100% |
|---|---|---|---|---|---|---|---|---|---|
| 값 | 0 | 20 | 50 | 80 | 100 | 130 | 160 | 184 | 200 |
| % | 0 | 10 | 25 | 40 | 50 | 65 | 80 | 92 | 100 |

**예시 C: 저 RPM에서 고 스로틀 (토크형)**

| collective | -100% | -75% | -50% | -25% | 0% | +25% | +50% | +75% | +100% |
|---|---|---|---|---|---|---|---|---|---|
| 값 | 0 | 40 | 80 | 120 | 150 | 170 | 185 | 195 | 200 |
| % | 0 | 20 | 40 | 60 | 75 | 85 | 92.5 | 97.5 | 100 |

### 8.3 설정 절차

1. **목적 확인**: bypass를 언제 사용할지(외부 governor, 테스트, 비상) 결정.
2. **곡선 값 결정**: collective 풀 when 모터가 목표 스로틀에 도달하도록 값을 설정.
3. **스위치 배정**: Modes 탭에서 `GOVERNOR BYPASS` 스위치를 AUX 채널에 배정.
4. **지상 테스트**:
   - 스로틀 ON + bypass 스위치 ON → collective을 움직여 스로틀 변화 확인
   - 스로틀 OFF → 즉시 정지 확인
5. **비행 테스트**: bypass 진입/이탈 시 헤드스피드 변화 확인.

### 8.4 주의사항

- bypass 중에는 **RPM 보호가 없습니다**. RPM이 과도하게 올라가거나 내려가도 governor가 개입하지 않습니다.
- bypass 해제 시 RECOVERY로 진입하면서 스로틀이 빠르게 상승할 수 있습니다. 스위치 조작에 주의하십시오.
- `gov_bypass_throttle`은 **프로파일 단위가 아니라 전역(global)** 설정입니다.
- 곡선의 최소값은 `gov_idle_throttle`로 클램프됩니다. idle을 0으로 두면 bypass 저 RPM에서 모터가 정지할 수 있습니다.

---

## 9. ELECTRIC 모드 튜닝 절차

### 9.1 단계별 절차

**1단계: RPM 신호 정상화**

```text
status
```

- DShot RPM 테이블에 값이 표시되는지 확인
- `motor_poles`가 실제 극수와 일치하는지 확인
- 헤드스피드 = 모터 RPM × gear ratio 계산이 실제와 일치하는지 확인

**2단계: 헤드스피드 설정**

```text
set gov_headspeed = 1800
```

- 프로파일 단위(각 PID 프로파일마다 별도)
- 실제 측정 가능한 헤드스피드로 설정

**3단계: Throttle 설정**

```text
set gov_mode = ELECTRIC
set gov_throttle_type = NORMAL
set gov_handover_throttle = 25
set gov_idle_throttle = 80
set gov_startup_time = 200
set gov_spoolup_time = 100
set gov_tracking_time = 50
set gov_recovery_time = 30
```

**4단계: PID 게인**

기본값에서 시작:

```text
set gov_gain = 40
set gov_p_gain = 40
set gov_i_gain = 50
set gov_d_gain = 0
set gov_f_gain = 10
set gov_p_limit = 20
set gov_i_limit = 95
set gov_d_limit = 20
set gov_f_limit = 100
```

**5단계: 프리컴**

```text
set gov_yaw_ff_weight = 10
set gov_cyclic_ff_weight = 10
set gov_collective_ff_weight = 50
set gov_collective_curve = 20
set gov_ff_filter = 5
```

- `gov_collective_curve`는 5~40(÷10). 20이면 제곱 곡선.

**6단계: 필터**

```text
set gov_pwr_filter = 5     # 전압 필터 (Hz)
set gov_rpm_filter = 10    # RPM 필터 (Hz)
set gov_tta_filter = 0     # TTA 필터 (Hz)
set gov_d_filter = 50      # D-term 필터 (÷10 Hz)
```

**7단계: TTA (선택)**

```text
set gov_tta_gain = 20
set gov_tta_limit = 30
```

- `tta_gain`, `tta_limit` 둘 다 0보다 커야 활성화됩니다.
- DIRECT에서는 `ttaAdd`가 ACTIVE 상태의 스로틀에 비례 적용됩니다.
- ELECTRIC에서는 `ttaGain /= K × Kp`로 환산되어 오차 항에 더해집니다.
- `LIMIT`/`OFF` 모드와 BYPASS 상태에서는 TTA가 적용되지 않습니다.

**8단계: 플래그**

```text
set gov_use_voltage_comp = ON        # ADC 전압계가 있을 때
set gov_use_dyn_min_throttle = ON    # 원웨이 베어링 사용 시
set gov_use_pid_spoolup = OFF        # 필요 시 ON
set gov_use_fallback_precomp = ON    # RPM 상실 시 프리컴 유지
set gov_fallback_drop = 10           # FALLBACK 시 스로틀 10% 감소
set gov_dyn_min_throttle = 80        # 80%
```

### 9.2 검증 방법

**A) CLI 디버그**

```text
set debug_mode = GOVERNOR
```

| debug | 값 |
|---|---|
| 0 | requestedHeadSpeed |
| 1 | targetHeadSpeed |
| 2 | currentHeadSpeed |
| 3 | pidSum × 1000 |
| 4 | P × 1000 |
| 5 | I × 1000 |
| 6 | D × 1000 |
| 7 | F × 1000 |

**B) 블랙박스**

- `govP`, `govI`, `govD`, `govF`, `govSum`, `govTarget`, `govRequest` 필드
- `debug_mode = GOVERNOR`과 함께 사용

**C) 텔레메트리**

- 헤드스피드 센서(`TELEM_HEADSPEED`)를 송신기에 표시
- governor 상태(`TELEM_GOVERNOR_STATE`)를 표시하면 상태 전이 확인 가능

---

## 10. CLI 전체 설정 예시

```text
# ===== 필수 =====
feature GOVERNOR
dshot_bidir = ON
motor_poles = 12
main_rotor_gear_ratio = 12,134

# ===== Throttle =====
set gov_mode = ELECTRIC
set gov_throttle_type = NORMAL
set gov_handover_throttle = 25
set gov_idle_throttle = 80
set gov_auto_throttle = 0
set gov_startup_time = 200
set gov_spoolup_time = 100
set gov_tracking_time = 50
set gov_recovery_time = 30
set gov_spooldown_time = 30
set gov_throttle_hold_timeout = 50
set gov_autorotation_timeout = 0

# ===== Bypass =====
set gov_bypass_throttle = 0, 20, 50, 80, 100, 130, 160, 184, 200

# ===== 필터 =====
set gov_pwr_filter = 5
set gov_rpm_filter = 10
set gov_tta_filter = 0
set gov_ff_filter = 5
set gov_d_filter = 50

# ===== 프로파일 (PID 프로파일 단위) =====
set gov_headspeed = 1800
set gov_gain = 40
set gov_p_gain = 40
set gov_i_gain = 50
set gov_d_gain = 0
set gov_f_gain = 10
set gov_p_limit = 20
set gov_i_limit = 95
set gov_d_limit = 20
set gov_f_limit = 100
set gov_yaw_ff_weight = 10
set gov_cyclic_ff_weight = 10
set gov_collective_ff_weight = 50
set gov_collective_curve = 20
set gov_max_throttle = 100
set gov_min_throttle = 10
set gov_fallback_drop = 10
set gov_dyn_min_throttle = 80
set gov_tta_gain = 0
set gov_tta_limit = 20
set gov_use_fallback_precomp = ON
set gov_use_pid_spoolup = OFF
set gov_use_voltage_comp = ON
set gov_use_dyn_min_throttle = ON

save
```

---

## 11. 트러블슈팅

| 증상 | 원인 | 해결 |
|---|---|---|
| ARM 불가 + `GOVERNOR`/`RPM_SIGNAL` 표시 | 빠른 RPM 소스 없음 | `dshot_bidir = ON`, `motor_poles` 설정, DShot 프로토콜 확인 |
| ARM 불가 + `RPMFILTER` | `feature RPM_FILTER` but RPM 소스 없음 | `feature -RPM_FILTER` 또는 RPM 소스 확보 |
| 헤드스피드가 목표보다 낮음 | `gov_headspeed` 또는 기어비 오류 | 기어비/헤드스피드 재확인, `gov_f_gain` 상향 |
| 헤드스피드가 목표보다 높음 | PID 오차, 전압 보상 | `gov_gain` 하향, `gov_use_voltage_comp` 확인 |
| 스풀업 중 모터가 정지 | `gov_idle_throttle` 0, RPM 미검출 | idle 상향, RPM 신호 확인 |
| FALLBACK 빈번 | RPM 글리치/노이즈 | `gov_rpm_filter` 상향(더 강한 필터), 배선/차폐 확인 |
| 스로틀이 튐 | `gov_gain`/`gov_p_gain` 과다 | 게인 하향 |
| 스로틀 반응 없음 | `gov_throttle_type` 오설정, handover 과다 | type/handover 확인 |
| Bypass가 동작하지 않음 | 스로틀 < handover, `LIMIT`/`OFF` 모드 | 스로틀 상향, `ELECTRIC` 모드 확인 |
| Bypass 해제 시 스로틀 급상승 | RECOVERY 진입 | `gov_recovery_time` 상향(느리게) |

---

## 12. 부록 A: 파라미터 레퍼런스

### 전역(모든 프로파일 공통)

| CLI | 범위 | 단위 | 기본값 | 설명 |
|---|---|---|---|---|
| `gov_mode` | OFF/LIMIT/DIRECT/ELECTRIC/NITRO | — | OFF | Governor 모드 |
| `gov_throttle_type` | NORMAL/SWITCH/FUNCTION | — | NORMAL | 스로틀 채널 타입 |
| `gov_startup_time` | 0~600 | 0.1 s | 200 | IDLE 상승 속도 |
| `gov_spoolup_time` | 0~600 | 0.1 s | 100 | SPOOLUP 상승 속도 |
| `gov_tracking_time` | 0~600 | 0.1 s | 50 | ACTIVE 헤드스피드 변화 속도 |
| `gov_recovery_time` | 0~600 | 0.1 s | 30 | RECOVERY/BAILOUT 상승 속도 |
| `gov_spooldown_time` | 0~600 | 0.1 s | 30 | 하강 속도 |
| `gov_throttle_hold_timeout` | 0~250 | 100 ms | 50 | HOLD 타임아웃 |
| `gov_autorotation_timeout` | 0~250 | s | 15 | AUTOROTATION 타임아웃(0=비활성) |
| `gov_handover_throttle` | 10~100 | % | 25 | RUN 진입 스로틀 |
| `gov_idle_throttle` | 0~250 | 0.1 % | 0 | IDLE 최소 스로틀 |
| `gov_auto_throttle` | 0~250 | 0.1 % | 0 | AUTO 최소 스로틀 |
| `gov_bypass_throttle` | 9 × (0~200) | 0.5 % | 0 | BYPASS 곡선 |
| `gov_pwr_filter` | 0~250 | Hz | 5 | 전압 필터 |
| `gov_rpm_filter` | 0~250 | Hz | 10 | RPM 필터 |
| `gov_tta_filter` | 0~250 | Hz | 0 | TTA 필터 |
| `gov_ff_filter` | 0~250 | Hz | 5 | 프리컴 필터 |
| `gov_d_filter` | 0~250 | 0.1 Hz | 50 | D-term 필터 |

### 프로파일(PID 프로파일별)

| CLI | 범위 | 단위 | 기본값 | 설명 |
|---|---|---|---|---|
| `gov_headspeed` | 0~50000 | RPM | 1000 | 목표 헤드스피드 |
| `gov_gain` | 0~250 | ÷100 | 40 | 마스터 게인 |
| `gov_p_gain` | 0~250 | ÷10 | 40 | P 게인 |
| `gov_i_gain` | 0~250 | ÷10 | 50 | I 게인 |
| `gov_d_gain` | 0~250 | ÷1000 | 0 | D 게인 |
| `gov_f_gain` | 0~250 | ÷100 | 10 | F 게인 |
| `gov_p_limit` | 0~100 | % | 20 | P 제한 |
| `gov_i_limit` | 0~100 | % | 95 | I 제한 |
| `gov_d_limit` | 0~100 | % | 20 | D 제한 |
| `gov_f_limit` | 0~100 | % | 100 | F 제한 |
| `gov_yaw_ff_weight` | 0~250 | ÷100 | 10 | Yaw 프리컴 가중치 |
| `gov_cyclic_ff_weight` | 0~250 | ÷100 | 10 | Cyclic 프리컴 가중치 |
| `gov_collective_ff_weight` | 0~250 | ÷100 | 50 | Collective 프리컴 가중치 |
| `gov_collective_curve` | 5~40 | ÷10 | 20 | Collective 곡선 지수 |
| `gov_max_throttle` | 10~100 | % | 100 | 최대 스로틀 |
| `gov_min_throttle` | 10~100 | % | 10 | 최소 스로틀 |
| `gov_fallback_drop` | 0~50 | % | 10 | FALLBACK 스로틀 감소 |
| `gov_dyn_min_throttle` | 0~100 | % | 80 | 동적 최소 스로틀 |
| `gov_tta_gain` | 0~250 | — | 0 | TTA 게인 |
| `gov_tta_limit` | 0~250 | % | 20 | TTA 제한 |
| `gov_use_fallback_precomp` | OFF/ON | — | OFF | FALLBACK 프리컴 |
| `gov_use_pid_spoolup` | OFF/ON | — | OFF | PID 스풀업 |
| `gov_use_voltage_comp` | OFF/ON | — | OFF | 전압 보상 |
| `gov_use_dyn_min_throttle` | OFF/ON | — | OFF | 동적 최소 스로틀 |

---

## 13. 부록 B: 기본값 덤프

```text
# Global
gov_mode = OFF
gov_throttle_type = NORMAL
gov_startup_time = 200
gov_spoolup_time = 100
gov_tracking_time = 50
gov_recovery_time = 30
gov_spooldown_time = 30
gov_throttle_hold_timeout = 50
gov_autorotation_timeout = 15
gov_idle_throttle = 0
gov_auto_throttle = 0
gov_handover_throttle = 25
gov_bypass_throttle = 0, 0, 0, 0, 0, 0, 0, 0, 0
gov_pwr_filter = 5
gov_rpm_filter = 10
gov_tta_filter = 0
gov_ff_filter = 5
gov_d_filter = 50

# Profile
gov_headspeed = 1000
gov_gain = 40
gov_p_gain = 40
gov_i_gain = 50
gov_d_gain = 0
gov_f_gain = 10
gov_p_limit = 20
gov_i_limit = 95
gov_d_limit = 20
gov_f_limit = 100
gov_tta_gain = 0
gov_tta_limit = 20
gov_yaw_ff_weight = 10
gov_cyclic_ff_weight = 10
gov_collective_ff_weight = 50
gov_collective_curve = 20
gov_max_throttle = 100
gov_min_throttle = 10
gov_fallback_drop = 10
gov_dyn_min_throttle = 80
gov_use_fallback_precomp = OFF
gov_use_pid_spoolup = OFF
gov_use_voltage_comp = OFF
gov_use_dyn_min_throttle = OFF
```

---

## 요약

- **ELECTRIC governor**는 RPM 신호가 필수이며, `dshot_bidir = ON` + `motor_poles` + `main_rotor_gear_ratio`가 정확해야 합니다.
- **Throttle 항목**은 `gov_throttle_type`(NORMAL/SWITCH/FUNCTION), handover, idle, auto, 그리고 각 상태의 속도 제한/타임아웃으로 구성됩니다.
- **Bypass 항목**은 `BOXGOVBYPASS` 스위치 + 스로틀 > handover일 때만 활성화되며, collective → 9점 곡선으로 스로틀을 직접 전달합니다. governor PID/프리컴/TTA/RPM 보호가 모두 해제됩니다.
- Bypass는 외부 governor 사용, 스로틀 곡선 테스트, 비상 우회용이며, 해제 시 RECOVERY로 빠르게 재점화되므로 주의해야 합니다.