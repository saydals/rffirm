# Rotorflight Tail Rotor "Collective Impulse Feedforward" 분석 및 복원 방안 보고서

**작성일**: 2026-09-26 (보강: 2026-09-26, 추가 실측 검증 포함)
**검증 브랜치/커밋**: `RF-4.6.x` (`0fc4b6b9` 시점), 구 코드 대조용 `61879f99d^` (삭제 직전)
**관련 펌웨어 버전 표기**: RF Configurator 2.3.x = 펌웨어 4.6.x = MSP API 12.9 (본문 하단 §부록 A 참조)
**문서 목적**: rfcap-apk Profiles 탭 내 Tail Rotor Settings 박스에 존재하는 2개 옵션(`Collective Impulse Feedforward Gain`, `Collective Impulse Feedforward Decay time`)이 최신 Rotorflight 4.6 펌웨어에서 무응답인 원인 규명, 소스코드 삭제 여부 확인, 그리고 최신 코드에서 이를 복원하거나 최적 대안을 적용하는 방법 연구. **본 문서는 분석 전용이며 코드 수정은 포함하지 않는다.**

**용어 정리 (본문 전체 공통)**:
- `Impulse` = 구 `yaw_collective_dynamic_gain/decay` (스틱 미분/HPF 기반, 앱 ID `yawFFImpulseGain/Decay`)
- `Inertia` = 신 `yaw_inertia_precomp_gain/cutoff` (헤드스피드 미분 기반, API 12.8+ 표준)
- `FF` = Feedforward. `yaw_collective_ff_gain`(정상 동작, 정적 항력 보상)과 Impulse(동적 미분 보상)는 서로 다른 파라미터임에 유의

---

## 1. 개요 및 요약

### 1-1. 조사 대상 옵션 항목
1. **Collective Impulse Feedforward Gain** (과거 CLI: `yaw_collective_dynamic_gain`, 앱 ID: `yawFFImpulseGain`)
2. **Collective Impulse Feedforward Decay time** (과거 CLI: `yaw_collective_dynamic_decay`, 앱 ID: `yawFFImpulseDecay`)

### 1-2. 핵심 결론 요약
1. **무응답 원인 (확정)**:  
   - 최신 RF 4.6 펌웨어의 MSP 프로토콜(`MSP_PID_PROFILE` [94], `MSP_SET_PID_PROFILE` [95]) 송수신 버퍼에서 해당 2바이트 위치가 **더미 처리(송신 시 `0` 전송, 수신 시 버림)**되어 있습니다.
   - 따라서 앱이 값을 읽어도 항상 `0`으로 표시되거나 저장을 요청해도 펌웨어가 이를 파싱만 하고 내부 변수에 저장하지 않아 무응답처럼 동작합니다.
   - 실측 위치: `src/main/msp/msp.c` OUT 1944~1945행 / IN 2959~2960행. OUT 패킷 총 43바이트 중 24~25번째이며, 이후 `pitch_collective_ff_gain`부터 Angle/Horizon/Acro/CrossCoupling/Offset/B-term/Inertia(끝 2바이트, `sbufBytesRemaining>=2` 가드)가 이어지므로 **더미 2바이트를 건너뛰어야 후속 필드가 깨지지 않는다**는 점이 하위 호환 설계의 핵심입니다.
2. **코드 삭제 여부 (확정: 완전 삭제)**:  
   - **완전 삭제(Fully Removed) 상태**입니다. `git show 61879f99d --stat` 실측 11개 파일 변경(`blackbox.c`, `settings.c`, `rc_adjustments.c/.h`, `mixer.c`, `flight/pid.c/.h`, `msp.c`, `pg/governor.c`, `pg/pid.c/.h`)으로 MSP 2줄이 아니라 제어기+설정+로깅+조정기능 전반의 리팩토링이었습니다.
   - 타입 정정: 삭제 직전(`61879f99d^` `pg/pid.h` 169~170행) 두 필드는 **모두 `uint8_t`**였고, CLI에서만 gain이 `VAR_INT8 [-125,125]` signed로 해석됐습니다. MSP는 구 펌웨어에서도 U8 바이트였고 Configurator JS는 `read8()` signed로 읽어 `min=-125`를 지원했습니다. 즉 "펌웨어 저장=U8, CLI/Configurator 표현=S8" 이중 해석 구조였으며 복원 시 동일하게 유지해야 합니다.
   - 원문(삭제 전 근거) 유지: 단순히 MSP만 막아둔 것이 아니라, 펌웨어 내부의 매개변수 구조체(`pidProfile_t`), CLI 파라미터 매핑(`settings.c`), 필터 초기화, PID 제어기 내 연산 로직(`pidApplyPrecomp`), 블랙박스 헤더까지 모두 커밋 `61879f99d`("Refactor yaw precomp (#186)") 시점에 완전히 제거되었습니다.
3. **삭제된 이유 (물리 배경 보강)**:  
   - 콜렉티브 급격한 조작 시 발생하는 요 킥(Yaw Kick)을 억제하기 위해 과거 4.4/4.5 초기에는 콜렉티브의 1차 고역통과 필터(High Pass Filter) 기반 **Collective Dynamic Precomp(임펄스 피드포워드)**를 사용했으나,
   - Rotorflight 개발팀(Petri Mattila 등)은 실제 메인 로터의 토크 반작용이 콜렉티브 스틱의 변화율(미분)보다는 **헤드스피드/RPM의 급격한 변화(관성 토크 change of momentum)**와 비선형 항력 계수($\text{Drag} \propto \text{Deflection}^2$)에 의해 지배된다는 점에 착안하여,
   - 해당 알고리즘을 폐기하고 **Inertia Precomp(관성 프리컴펜세이션: `yaw_inertia_precomp_gain`, `yaw_inertia_precomp_cutoff`)**와 **Quadratic Drag Model**로 전면 리팩토링(교체)하였습니다.
   - 후속 `#274`(`c06382ebc`, 2025-03-29): headspeed에 PT2 20Hz 프리필터 추가 + Inertia 게인 스케일 `/100 → /200` 절반 리스케일. 구 Impulse 기본값을 Inertia에 그대로 대입하면 안 됩니다.
   - 같은 커밋의 부수 변경: motorized/bidirectional 테일 믹서에 sqrt 법칙 적용, 거버너 `gov_ff_filter` 10→5. Impulse 삭제와 직접 인과는 없으나 동일 릴리즈 라인의 테일 선형성 개선 맥락으로 기록합니다.
4. **해결 및 대응 방안**:
   - **방안 A (펌웨어 복원)**: 펌웨어(`pidProfile_t`, `pid.c`, `msp.c`)에 이전 Impulse 필터/수식을 직접 다시 코딩하여 2가지 옵션을 살리는 방법.
   - **방안 B (공식 표준 동기화, 권장)**: 원본 `rfconfigurator`처럼 4.6(API 12.8 이상)에서는 구형 Impulse 2개 항목을 숨기고 현재 펌웨어에서 공식 지원하는 **Inertia Precomp Gain / Cutoff**를 사용하도록 앱을 맞추는 방법.
   - **방안 C (더미 슬롯을 활용한 펌웨어 맞춤 복원)**: 현재 4.6의 MSP 패킷에 남아있는 2바이트 빈 슬롯(`0` 더미 바이트)을 그대로 살려 Impulse 로직을 다시 실행시키는 방법. 단 MSP 2줄만으로는 불충분하고 **구조체+CLI+필터+연산 최소 6파일**이 필요하다는 점을 제4장에서 명확화합니다. C는 "프로토콜을 깨지 않는다"는 의미이지 "2줄 패치"라는 의미가 아닙니다.

---

## 2. 세부 원인 규명

### 2-1. 소스코드 변경 이력 (Git 히스토리 추적, 실측 검증)
Rotorflight 펌웨어 저장소의 커밋 히스토리를 추적한 결과:
* **커밋 해시**: `61879f99d7fed349be7ae128988a6e71f078d87a`
* **작성자/일시**: Petri Mattila / 2025-01-20 13:30:21 +0000
* **커밋 메시지**: `Refactor yaw precomp (#186)`
  - *Add new parameters yaw_inertia_precomp_gain and yaw_inertia_precomp_cutoff.*
  - *Remove yaw_collective_dynamic parameters.*
  - *Use quadratic drag coefficient in yaw precomp.*
* **태그 위치**: `git describe` → `snapshot/4.4.0-20240929-48-g61879f99d`, `git tag --contains` → `release/4.5.0` 이후 포함. 즉 Impulse 삭제는 **4.5.0 릴리즈 라인에서 최초 반영**됐고 4.6까지 유지됩니다. 기존 문서의 "4.5에서 리팩토링" 표현은 유지하되, 정확히는 4.4 스냅샷→4.5.0 사이에 merged된 변경입니다.
* **버전 표기 주의**: 기존 문서의 "Rotorflight 2.1 개발팀"은 오기이며 **Rotorflight 펌웨어 개발팀**으로 정정합니다. 펌웨어 4.6.x = Configurator(RF) 2.3.x = MSP API 12.9 계열입니다 (부록 A).

이 커밋에서 기존의 `yaw_collective_dynamic_gain` 및 `yaw_collective_dynamic_decay`가 완전히 삭제되었으며, 이를 대체하여 `yaw_inertia_precomp_gain`과 `yaw_inertia_precomp_cutoff`가 도입되었습니다.

#### 삭제 파일별 상세 내역 (`git show 61879f99d` 실측)
| 파일 | 삭제/변경 내용 | 비고 |
| :--- | :--- | :--- |
| `src/main/pg/pid.h:169-170` | `yaw_collective_dynamic_gain/decay` 2행 삭제 → `yaw_inertia_precomp_gain/cutoff` 2행 추가 (모두 `uint8_t`) | 구조체 슬롯 재활용. EEPROM PG 버전은 동일 `PG_PID_PROFILE` 유지 |
| `src/main/pg/pid.c:84-85` | 기본값 `.yaw_collective_dynamic_gain=0, .decay=25` → `.yaw_inertia_precomp_gain=0, .cutoff=25` | 기본값 숫자 재활용 |
| `src/main/cli/settings.c:1117-1118` | `VAR_INT8 [-125,125]` + `VAR_UINT8 [1,250]` 2행 삭제 → `VAR_UINT8 [0,250]` 2행 추가 | CLI `dump/diff` 구문 호환 끊김. 구 `sf411.config:903-904` 잔재는 신 펌웨어에서 unknown 취급 |
| `src/main/flight/pid.h` `pidPrecomp_t` | `collDeflectionFilter/pitchDeflectionFilter/rollDeflectionFilter` 3개 + `collDynamicFilter(PT1)` + `yawCollectiveDynamicGain` 삭제 → `yawPrecompFilter` + `yawInertiaFilter(dif)` + `yawInertiaGain` 신설 | 런타임 구조 전면 교체 |
| `src/main/flight/pid.c` `pidInitProfile/pidApplyPrecomp` | `collDynamicFilter` PT1 초기화 + `collectiveHF` 연산 + `yawCollectiveHF` 가산 삭제 → `headspeedFilter+difFilter` 기반 `torquePrecomp` + `dragCoef(x)=x*x` 기반 `mainPrecomp` 신설 | §2-3 수식 대조 참조 |
| `src/main/msp/msp.c` OUT 1944~1945 / IN 2959~2960 (구 커밋 기준 1827/2631) | OUT/IN 각 2바이트를 `0`/버림 더미로 전환 + 패킷 끝에 Inertia 2바이트 추가(`sbufBytesRemaining>=2` 가드) | 구 Configurator와 최소 호환 유지 설계 |
| `src/main/blackbox/blackbox.c:1646` | 헤더 `yaw_precomp_impulse` → `yaw_inertia_precomp` 교체 | 구 로그 디코더와 호환 끊김 |
| `src/main/fc/rc_adjustments.c/.h` | `ADJUSTMENT_YAW_COLLECTIVE_DYN(30)/DECAY(31)` get/set을 상수 `0`/no-op 스텁으로 전환, `ADJUSTMENT_INERTIA_PRECOMP_GAIN(66)/CUTOFF(67)` 신설 | Adjustment ID 30/31은 예약된 빈 슬롯으로 남음. 현재 `adjustmentConfigs[]`에서 30/31 `ADJ_ENTRY` 자체가 제거되고 enum만 잔존 |
| `src/main/flight/mixer.c`, `pg/governor.c` | 테일 sqrt 법칙 + `gov_ff_filter` 10→5 (부수 개선) | Impulse와 직접 인과 없음 |

#### 관련 후속 커밋
* `c06382ebc` Inertia precomp improvements (#274, 2025-03-29): `headspeedFilter` PT2 20Hz 추가, `yawInertiaGain` `/100→/200` 리스케일. 현재 `pid.c:690` `value/200.0f`, `pid.c:570/685` cutoff `/10.0f` 스케일, `pid.c:573` `yawPrecompFilter` LPF 10Hz 고정.
* `2001d1581` Enable inertia precomp adjustment function (#247): Inertia용 adjustment ID 66/67 활성화의 전 단계.

### 2-2. 펌웨어 MSP 프로토콜에서의 처리 (현재 4.6 상태)
현재 `/home/betaflight/rotorflight/src/main/msp/msp.c` 코드를 확인하면 다음과 같이 자리 유지를 위해 더미 바이트로만 처리되어 있습니다:

```c
/* MSP_PID_PROFILE (94) - FC에서 앱으로 프로필 전송 */
sbufWriteU8(dst, currentPidProfile->yaw_cyclic_ff_gain);
sbufWriteU8(dst, currentPidProfile->yaw_collective_ff_gain);
sbufWriteU8(dst, 0); // was currentPidProfile->yaw_collective_dynamic_gain
sbufWriteU8(dst, 0); // was currentPidProfile->yaw_collective_dynamic_decay
sbufWriteU8(dst, currentPidProfile->pitch_collective_ff_gain);
...
/* 끝 부분에 새로 추가된 Inertia Precomp 전송 */
sbufWriteU8(dst, currentPidProfile->yaw_inertia_precomp_gain);
sbufWriteU8(dst, currentPidProfile->yaw_inertia_precomp_cutoff);
```

```c
/* MSP_SET_PID_PROFILE (95) - 앱에서 FC로 프로필 저장 */
currentPidProfile->yaw_cyclic_ff_gain = sbufReadU8(src);
currentPidProfile->yaw_collective_ff_gain = sbufReadU8(src);
sbufReadU8(src); // was currentPidProfile->yaw_collective_dynamic_gain (읽고 버림)
sbufReadU8(src); // was currentPidProfile->yaw_collective_dynamic_decay (읽고 버림)
currentPidProfile->pitch_collective_ff_gain = sbufReadU8(src);
...
/* 끝 부분에 새로 추가된 Inertia Precomp 수신 */
if (sbufBytesRemaining(src) >= 2) {
    currentPidProfile->yaw_inertia_precomp_gain = sbufReadU8(src);
    currentPidProfile->yaw_inertia_precomp_cutoff = sbufReadU8(src);
}
```

* **동작 결과**:
  1. 앱이 FC로부터 데이터를 읽어오면 해당 2개 바이트는 항상 `0`으로 응답합니다.
  2. 앱에서 사용자가 숫자를 바꾸고 "Save"를 눌러도, FC의 `mspProcessInCommand`에서 해당 바이트를 `sbufReadU8(src);`로 읽은 후 어떤 변수에도 대입하지 않고 즉시 버립니다.
  3. 따라서 사용자는 값이 저장되지 않고 무응답인 상태로 체감하게 됩니다.

#### MSP 바이트맵 상세 (현재 4.6 실측, `msp.c` 1918~1969 / 2933~2994행)
| 순서 | OUT (94 응답) | IN (95 저장) | 비고 |
| :--- | :--- | :--- | :--- |
| 1~6 | `pid_mode`, `error_decay_time_ground/cyclic/yaw`, `error_decay_limit_cyclic/yaw` | 동일 | |
| 7 | `1` (구 `error_rotation` 더미) | `sbufReadU8` 버림 | 과거에도 더미화된 전례 있음 |
| 8~19 | `error_limit[3]`, `gyro_cutoff[3]`, `dterm_cutoff[3]`, `iterm_relax_type+cutoff[3]` | 동일 | |
| 20~21 | `yaw_cw/ccw_stop_gain` | 동일 | |
| 22 | `yaw_precomp_cutoff` | 동일 | 정적 FF 공용 LPF 컷오프 (현재 10Hz 고정 운용, §2-3 참조) |
| 23~24 | `yaw_cyclic_ff_gain`, `yaw_collective_ff_gain` | 동일 | **정상 동작**. Impulse와 혼동 금지 |
| 25~26 | **`0`, `0` (구 dynamic_gain/decay 자리)** | **`sbufReadU8` 버림 ×2** | **본 이슈의 더미 슬롯**. 패킷 정렬 유지용 |
| 27~35 | `pitch_collective_ff_gain`, Angle×2, Horizon×1, Acro×2, CrossCoupling×3 | 동일 (단 CrossCoupling 이후는 `sbufBytesRemaining` 가드) | 더미를 건너뛰어야 이 구간이 어긋나지 않음 |
| 36~40 | `offset_limit[2]`, `bterm_cutoff[3]` | 동일 (`>=2`/`>=3` 가드) | 구 Configurator와 신 펌웨어 간 길이 협상용 |
| 41~43 | **합계 43바이트**, 끝 2바이트 `yaw_inertia_precomp_gain/cutoff` | 동일 (`>=2` 가드) | API 12.8+ 에서만 송수신. 구 앱은 41바이트까지만 읽고 무시 |

#### 부호(sign) 처리 주의 — "왜 Gain에 음수가 허용됐나"
* 삭제 직전 CLI: `yaw_collective_dynamic_gain` = `VAR_INT8 [-125,125]`, `yaw_collective_dynamic_decay` = `VAR_UINT8 [1,250]`.
* 삭제 직전 MSP: OUT/IN 모두 `sbufWriteU8/ReadU8` (unsigned 전송). U8 한 바이트에 S8을 싣는 구조이므로 FC→앱 방향에서는 앱이 signed로 재해석해야 음수가 복원됩니다.
* 원본 Configurator: `MSPHelper.js:1213` `data.read8()` (signed) 로 읽고, HTML `min=-125` 로 음수 입력 허용. 저장 시 `push8` (2의 보수 그대로 전송).
* rfcap-apk: `www/tabs/Profiles.html:2770-2771` 두 필드를 `type:'u8'` 로 읽습니다 (`_rd` 는 `payload[idx]` 그대로 대입, signed 변환 없음). HTML 입력란은 `min=-125` 를 허용하지만 파싱이 unsigned라 **복원하더라도 -값이 131~255로 어긋나 보이는 2차 버그**가 잠재합니다. 복원 시 rfcap-apk `i8` 파싱 추가가 필요합니다 (§4-2).
* Decay: `100.0f / constrainf(decay,1,250)` → PT1 컷오프(Hz). 값이 클수록 컷오프가 낮아져(100/250=0.4Hz) HF가 오래 남고, 값이 작을수록(100/1=100Hz) 빨리 감쇠합니다. 이름은 Decay time이지만 실제로는 **HPF 시정수의 역수**입니다 (§2-3).

### 2-3. 제어 알고리즘 코드 삭제 내역 (과거 4.4 vs 현재 4.6)

#### 과거 (4.4 / 4.5 이전) 알고리즘:
콜렉티브 스틱 변화에 대해 1차 저역통과(PT1)를 거친 저주파(LF) 성분을 뺀 고주파(HF) 성분(즉, 미분 임펄스)을 구하여 요 피드포워드에 가산:
```c
// Collective High Pass Filter (PT1 저역 통과 후 원본에서 감산)
const float collectiveLF = pt1FilterApply(&pid.precomp.collDynamicFilter, collectiveDeflection);
const float collectiveHF = collectiveDeflection - collectiveLF;

const float yawCollectiveFF = fabsf(collectiveDeflection) * pid.precomp.yawCollectiveFFGain;
const float yawCollectiveHF = fabsf(collectiveHF) * pid.precomp.yawCollectiveDynamicGain; // <-- 임펄스 성분

// 전체 요 프리컴펜세이션 가산
float yawPrecomp = (yawCollectiveFF + yawCollectiveHF + yawCyclicFF) * masterGain;
pid.data[FD_YAW].F += yawPrecomp;
```

#### 현재 (4.6) 알고리즘 (실측: `src/main/flight/pid.c` 883~947행):
임펄스 고주파 필터(`collDynamicFilter`)와 게인이 완전히 삭제되고 다음으로 대체됨. 삭제 전에는 `collDeflectionFilter/pitchDeflectionFilter/rollDeflectionFilter` 3개의 LPF로 스틱을 먼저 다듬은 뒤 HPF를 적용했으나, 현재는 `getCollectiveDeflection()/getCyclicDeflection()` (mixer 입력 직독, `mixer.h:107`/`mixer.c:130`)을 그대로 사용합니다:
```c
// 1. 메인 로터 RPM의 급격한 변동(속도 미분 = 각가속도)에 의한 반토크 계산
const float rotorSpeed = (getHeadSpeedf() + mixerRotationSign() * pidGetSetpoint(FD_YAW) / 6) / 3000;
const float speedFiltered = filterApply(&pid.precomp.headspeedFilter, rotorSpeed);
const float speedChange = difFilterApply(&pid.precomp.yawInertiaFilter, speedFiltered);
const float torquePrecomp = speedChange * pid.precomp.yawInertiaGain; // 관성 프리컴

// 2. 비선형 항력 모델 (Quadratic Drag: x^2)
const float mainDeflection = fabsf(collectiveDeflection) * pid.precomp.yawCollectiveFFGain +
                             fabsf(cyclicDeflection) * pid.precomp.yawCyclicFFGain;
const float mainDrag = dragCoef(mainDeflection); // mainDeflection * mainDeflection
const float mainPrecomp = filterApply(&pid.precomp.yawPrecompFilter, mainDrag);

// 3. 총 프리컴펜세이션
const float totalPrecomp = (mainPrecomp + torquePrecomp) * masterGain;
pid.data[FD_YAW].F += totalPrecomp;
```

#### 구/신 수식의 물리적 차이 (보강 해설)
| 관점 | 구 Impulse (스틱 HPF) | 신 Inertia+Drag (RPM 미분 + x^2) |
| :--- | :--- | :--- |
| 입력 | `mixerGetInput(STABILIZED_COLLECTIVE)` 필터값. 자이로·RPM 무관 | `getHeadSpeedf()/3000` 정규화 로터속도 + 요 셋포인트 보정(`/6`) |
| 수학식 | `HF = x - PT1(x; fc=100/decay)`, `FF += HF절대값 x gain/100` | `torque = dif(PT2(RPM;20Hz); fc=cutoff/10) x gain/200`, `drag = (coll절대값 x Cg + cyc절대값 x Yg)^2` 후 LPF(10Hz) |
| Decay/cutoff 의미 | `decay` up → fc down (0.4Hz) → HF 잔향 김. `decay` down → fc up (100Hz) → 짧은 스파이크 | `cutoff`(MSP raw/10, Hz): dif 필터 미분 대역폭. 화면은 소수점 1자리(0~25.0Hz). gain은 `/200` 스케일이라 구 gain 수치와 1:1 대응 불가 |
| 부호 | `fabsf` 로 항상 양의 토크 방향 가산 후 `masterGain(회전방향·스풀업비)` 곱 | 동일하게 `fabsf`+`masterGain`. 단 Inertia항은 RPM 감속 시 부호 반전 가능 (감속 토크 역보상) |
| 센서 의존 | 없음 (스틱만으로 동작 → RPM 센서 없는 기체에서 유일한 동적 보상) | Fast RPM 소스 권장. `governor.c:1629` 는 거버너용 RPM 체크이며 Inertia 자체 arming lock은 `#186` 초안 이후 제거됨. 즉 **센서 없어도 저장·비행은 되나 Inertia항은 0 근처**에 머묾 |
| 디버그 | 구 `DEBUG(YAW_PRECOMP,1/2)` = LF/HF 파형 직접 관찰 가능 | 신 `DEBUG(YAW_PRECOMP,6/7)` = speedChange/torquePrecomp. Impulse 파형 슬롯은 사라짐 |
| 잔재 주의 | `sf411.config:903-904` 구 기본값이 구 기체 덤프에 남아 있을 수 있음. 신 펌웨어 CLI에 붙여넣으면 `unknown parameter` 로 무시되므로 무응답과 혼동 주의 | `pidcutoff.md:127` 지적처럼 rfcap-apk `yawPrecompCutoff` 는 raw Hz 그대로, `yaw_inertia_precomp_cutoff` 는 `/10` 표시 스케일이 다름. UI 튜닝 시 단위 착오 주의 |


---

## 3. 원본 Configurator(PC)와 rfcap-apk 비교

원본 `rfconfigurator` (`/home/betaflight/rfconfigurator/src/js/tabs/profiles.js`) 583행:
```javascript
if (semver.gte(FC.CONFIG.apiVersion, API_VERSION_12_8)) {
    $('.tab-profiles tr.yawFFImpulseGain').hide();
    $('.tab-profiles tr.yawFFImpulseDecay').hide();
    $('.tab-profiles tr.yaw_inertia_precomp_gain').show();
    $('.tab-profiles tr.yaw_inertia_precomp_cutoff').show();
} else {
    $('.tab-profiles tr.yawFFImpulseGain').show();
    $('.tab-profiles tr.yawFFImpulseDecay').show();
    $('.tab-profiles tr.yaw_inertia_precomp_gain').hide();
    $('.tab-profiles tr.yaw_inertia_precomp_cutoff').hide();
}
```
* **원본 PC 앱**: API 버전 12.8 이상(RF 4.5/4.6) 감지 시 해당 2개 항목(`yawFFImpulseGain`, `yawFFImpulseDecay`)을 **자동으로 화면에서 숨기고(Hide)**, 대신 **Inertia Precomp Gain / Cutoff** 2개 항목을 보여줍니다. MSP 파싱도 분기됩니다 — `MSPHelper.js:1213-1214`에서 Impulse 2바이트는 항상 읽고(`read8` signed + `readU8`), `1235-1238`에서 API 12.8 이상일 때만 Inertia 2바이트를 추가 파싱합니다. 저장도 `2205-2206` Impulse 상시 전송 + `2227-2230` Inertia 조건부 추가입니다. 화면 입력 스케일도 다릅니다 — `profiles.js:234/379`에서 Inertia cutoff는 화면 표시값(Hz, 소수 1자리)과 MSP raw값(x10)을 `/10`·`x10` 변환합니다.
* **현재 모바일 앱(`rfcap-apk`)**: 버전 분기 없이 4가지 옵션(`yawFFImpulseGain`, `yawFFImpulseDecay`, `yaw_inertia_precomp_gain`, `yaw_inertia_precomp_cutoff`)이 모두 화면에 상시 노출되어 있습니다. 실측(`rfcap-apk/www/tabs/Profiles.html`): 읽기 필드 테이블 2770-2771행 Impulse 2개 + 2786-2787행 Inertia 2개 상시 파싱, 화면 바인딩 3320-3323행, 저장 페이로드 2884-2885행 + 2900-2901행 43바이트 고정 전송, HTML 입력 제약 1835행 `min=-125 max=125` / 1841행 `min=1 max=250` 그대로 잔존. `apiVersion/semver/12.8` 문자열 자체가 없어 신/구 펌웨어 교차 조합에서도 크래시는 없으나 표시 정합성이 깨집니다 (구 펌웨어 41바이트 응답 시 Inertia 2개는 `_rd`의 `missingParams` 경로로 0 처리).
* **부호 파싱 2차 버그**: 원본은 Impulse gain을 `read8()` signed로 읽어 음수를 복원하지만, rfcap-apk `_rd()`(2717행)는 `u8` 단순 대입만 지원해 음수 gain(-125~-1)이 131~255로 보입니다. 펌웨어 복원(방안 A/C) 전에 `i8` 분기(예: `>127 ? -256 : 0` 보정)를 먼저 넣어야 합니다.
* 이 때문에 모바일 앱에서는 상단의 Impulse 2개 항목이 작동하는 옵션으로 오인되지만, 실제로는 FC가 응답하지 않는 현상이 발생합니다.

---

## 4. 펌웨어 소스 수정을 통한 2가지 옵션 복원 방법

만약 4.6 최신 펌웨어에서 이 2가지 옵션을 다시 살려 실제 헬기 비행 제어에 반영하고자 할 경우, 구체적인 펌웨어 수정 단계는 다음과 같습니다.

### 4-1. 펌웨어 내부 알고리즘 및 구조체 복원 단계

#### [1단계] `src/main/pg/pid.h` 수정 (설정 매개변수 복원)
`pidProfile_t` 구조체에 2개 파라미터 복원. 삭제 직전 타입이 `uint8_t` 2개였으므로 그대로 복원하고, 부호는 CLI에서 해석합니다 (펌웨어 저장 U8 + CLI S8 이중 해석 — §1-2/§2-2 참조):
```c
typedef struct pidProfile_s {
    ...
    uint8_t             yaw_cyclic_ff_gain;
    uint8_t             yaw_collective_ff_gain;
    uint8_t             yaw_collective_dynamic_gain;  // 복원. 저장 타입 U8, CLI에서 INT8(-125~125)로 해석
    uint8_t             yaw_collective_dynamic_decay; // 복원 (1 ~ 250)
    uint8_t             yaw_inertia_precomp_gain;
    uint8_t             yaw_inertia_precomp_cutoff;
    ...
} pidProfile_t;
```
> 주의: 기존 문서 초안의 `int8_t gain` 제안은 삭제 직전 코드(`61879f99d^` 169행 `uint8_t`)와 다릅니다. `int8_t`로 바꾸면 EEPROM PG 구조체 바이트 레이아웃은 동일(1바이트)하나 CLI `VAR_INT8` 매핑과 MSP `sbufWriteU8` 캐스팅 정합성을 별도 검증해야 하므로, **원복은 `uint8_t` 유지를 권장**합니다.

#### [2단계] `src/main/flight/pid.h` 수정 (런타임 제어 변수 복원)
`pidPrecomp_t` 구조체에 고역통과용 1차 필터 및 게인 변수 추가:
```c
typedef struct {
    filter_t yawPrecompFilter;
    filter_t headspeedFilter;
    difFilter_t yawInertiaFilter;
    pt1Filter_t collDynamicFilter; // 임펄스용 1차 필터 추가

    float yawCollectiveFFGain;
    float yawCyclicFFGain;
    float yawCollectiveDynamicGain; // 추가
    float yawInertiaGain;
    float pitchCollectiveFFGain;
} pidPrecomp_t;
```

#### [3단계] `src/main/pg/pid.c` 수정 (기본값 설정)
```c
void resetPidProfile(pidProfile_t *pidProfile) {
    ...
    .yaw_cyclic_ff_gain = 10,
    .yaw_collective_ff_gain = 60,
    .yaw_collective_dynamic_gain = 0,   // 기본값 0
    .yaw_collective_dynamic_decay = 25,  // 기본값 25
    .yaw_inertia_precomp_gain = 0,
    .yaw_inertia_precomp_cutoff = 25,
    ...
}
```

#### [4단계] `src/main/flight/pid.c` 수정 (필터 초기화 및 제어 알고리즘 계산)
> 전제 정정: 기존 문서 초안은 `pidInitFilters`에만 초기화 코드를 넣었으나, 삭제 직전 코드(`61879f99d^` 225행)는 `pidInitProfile`에서 `pt1FilterInit(... 100/decay ...)`을 수행했고, 현재 4.6 구조는 `pidInitFilters`(558행, 1회성 필터 생성) + `pidLoadProfile`(583행, 프로필 변경 시 `filterUpdate/difFilterUpdate` 갱신)의 2단계로 분리돼 있습니다. 복원 시 **두 곳 모두** 손봐야 프로필 전환 후 decay 변경이 반영됩니다. 아래 삭제 직전 원문과 현행 대응 위치를 함께 표기합니다.

1. **필터 초기화 함수 (`pidInitFilters`, 현 558~581행)** — 생성 시점 기본값(25) 등록:
```c
// RPM change filter 아래에 추가 (초기 생성용)
pt1FilterInit(&pid.precomp.collDynamicFilter, 100.0f / 25.0f, pid.freq);
```
2. **프로필 로드 함수 (`pidLoadProfile`, 현 583행~)** — 프로필/조정값 변경 시 갱신 (삭제 직전 `pidInitProfile` 225/230행 로직의 현행 대응 위치):
```c
// Tail/yaw precomp 게인 갱신부에 추가
pt1FilterUpdate(&pid.precomp.collDynamicFilter,
                100.0f / constrainf(pidProfile->yaw_collective_dynamic_decay, 1, 250),
                pid.freq);
pid.precomp.yawCollectiveDynamicGain = (int8_t)pidProfile->yaw_collective_dynamic_gain / 100.0f;
```
> 부호 캐스팅 주의: `pidProfile` 저장 타입이 U8이므로 S8 게인을 복원하려면 `(int8_t)` 캐스트 후 `/100.0f`를 적용해야 음수 gain이 살아납니다. 삭제 직전 코드(`61879f99d^` 230행)는 U8 나눗셈 그대로였으나 당시 CLI `VAR_INT8` 경로로 메모리에 S8 비트패턴이 들어갔기 때문에 동작했습니다. 동일 패턴을 재현하려면 MSP 저장(`sbufReadU8`)도 비트패턴 그대로 대입하면 됩니다.
3. **요 프리컴펜세이션 연산 함수 (`pidApplyPrecomp`, 현 883~947행)** — 삭제 직전 연산(394~416행) 그대로 삽입. `collectiveDeflection`은 현재 `getCollectiveDeflection()` 값을 재사용하면 됩니다:
```c
// Collective High Pass Filter 계산 (Impulse 성분) — 삭제 직전 402~410행 원복
const float collectiveLF = pt1FilterApply(&pid.precomp.collDynamicFilter, collectiveDeflection);
const float collectiveHF = collectiveDeflection - collectiveLF;
const float yawCollectiveHF = fabsf(collectiveHF) * pid.precomp.yawCollectiveDynamicGain;

// 총 요 프리컴펜세이션에 가산 (삭제 직전 416행: FF+HF+Cyclic 합산 → 현행 mainPrecomp+torque 구조에 HF 추가)
const float totalPrecomp = (mainPrecomp + torquePrecomp + yawCollectiveHF) * masterGain;

pid.data[FD_YAW].F += totalPrecomp;
pid.data[FD_YAW].pidSum += totalPrecomp;
```

4. **Adjustment(스틱 튜닝) 복원 — 기존 문서 누락분**: `rc_adjustments.h` enum 30/31은 잔존하나 `rc_adjustments.c` `adjustmentConfigs[]`에서 `ADJ_ENTRY`가 제거돼 현재 스틱 조정이 불가합니다. 복원 시 `flight/pid.c`의 `get/set_ADJUSTMENT_YAW_COLLECTIVE_DYN/DECAY` 패턴(현행 `YAW_COLLECTIVE_FF` 386행 패턴 참조) + `ADJ_ENTRY(YAW_COLLECTIVE_DYN/DECAY)` 재등록이 필요합니다. Inertia용 66/67(`INERTIA_PRECOMP_GAIN/CUTOFF`, `pid.c` 523~543행, `/200`·`/10` 스케일)과 혼동하지 마십시오.
5. **블랙박스 헤더 복원 (선택)**: `blackbox.c` 1696행 `yaw_inertia_precomp` 옆에 구 `yaw_precomp_impulse(gain,decay)` 헤더를 병기하면 튜닝 로그 비교가 가능합니다. 구 로그 디코더 호환용이며 비행 제어와 무관합니다.

#### [5단계] `src/main/msp/msp.c` 수정 (통신 프로토콜 연결)
현재 MSP 패킷에 비어있는 2개 더미 슬롯을 실제 변수로 연결. **U8 비트패턴 그대로 대입**하면 CLI S8 해석과 정합됩니다:
```c
/* case MSP_PID_PROFILE (94) - 읽기 응답 */
sbufWriteU8(dst, currentPidProfile->yaw_cyclic_ff_gain);
sbufWriteU8(dst, currentPidProfile->yaw_collective_ff_gain);
sbufWriteU8(dst, currentPidProfile->yaw_collective_dynamic_gain);  // 0 대신 변수 연결 (U8 그대로)
sbufWriteU8(dst, currentPidProfile->yaw_collective_dynamic_decay); // 0 대신 변수 연결
sbufWriteU8(dst, currentPidProfile->pitch_collective_ff_gain);

/* case MSP_SET_PID_PROFILE (95) - 쓰기 처리 */
currentPidProfile->yaw_cyclic_ff_gain = sbufReadU8(src);
currentPidProfile->yaw_collective_ff_gain = sbufReadU8(src);
currentPidProfile->yaw_collective_dynamic_gain = sbufReadU8(src);  // 변수에 저장 (비트패턴 그대로)
currentPidProfile->yaw_collective_dynamic_decay = sbufReadU8(src); // 변수에 저장
currentPidProfile->pitch_collective_ff_gain = sbufReadU8(src);
```

#### [6단계] `src/main/cli/settings.c` 수정 (선택적 CLI 지원)
삭제 직전 행(1117~1118행) 그대로 원복. gain의 `VAR_INT8`가 부호 해석을 담당합니다:
```c
{ "yaw_collective_dynamic_gain",  VAR_INT8  | PROFILE_VALUE, .config.minmax = { -125, 125 }, PG_PID_PROFILE, offsetof(pidProfile_t, yaw_collective_dynamic_gain) },
{ "yaw_collective_dynamic_decay", VAR_UINT8 | PROFILE_VALUE, .config.minmaxUnsigned = { 1, 250 }, PG_PID_PROFILE, offsetof(pidProfile_t, yaw_collective_dynamic_decay) },
```

### 4-2. 복원 후 검증 체크리스트 (신규)
1. **빌드 전**: `pg/pid.h` 구조체에 2바이트 추가 시 `PG_PID_PROFILE` EEPROM 버전 충돌 여부 확인 — 4.6은 슬롯 재활용 구조라 크기 변화가 없으나, 구 덤프(4.4 `yaw_collective_dynamic_*` 값 포함)를 신 펌웨어에 붙여넣으면 신 CLI에서 unknown으로 무시되는지 확인.
2. **MSP 왕복 확인**: Configurator에서 gain=-50 입력 → FC `dump`에서 `yaw_collective_dynamic_gain = -50` 표시 + 앱 재접속 시 -50 유지. rfcap-apk는 `i8` 파싱 선행 수정 필수(§3).
3. **블랙박스**: `DEBUG(YAW_PRECOMP)` 1/2번 슬롯(LF/HF)에 파형이 다시 찍히는지 확인. 신 6/7번(torque)과 동시 관찰로 과보상 여부 판단.
4. **비행**: RPM 센서 없는 기체에서 콜렉티브 펌프 시 요 킥 감소 + 급격한 스틱 털기 시 과보상(오버슈트) 여부 확인. 과보상 시 gain 하향 또는 decay 상향(HPF fc 하향).
5. **회귀**: Inertia gain>0 + Fast RPM 기체에서 두 보상이 중복 가산되어 테일 헌팅이 생기지 않는지 확인. 필요 시 한쪽을 0으로.


---

## 5. 모든 코드를 복원하거나 대체할 만한 방법 비교 및 추천

| 구분 | 방안 1: 펌웨어 소스 복원 (Impulse 재구현) | 방안 2: 최신 공식 아키텍처 수용 (Inertia Precomp 사용) |
| :--- | :--- | :--- |
| **개념** | 4.6 펌웨어에 과거 4.4의 Dynamic Collective HPF 로직을 직접 삽입 | 4.6의 공식 대체 기능인 Inertia Precomp(RPM 가속도 기반)를 전면 활용 |
| **제어 대상** | 조종기 스틱의 변화 속도 (고역통과 미분) | 실제 메인 로터의 각가속도/회전수 변화율 ($\frac{d\text{RPM}}{dt}$) |
| **센서 의존도** | 센서 불필요 (스틱 입력값만으로 동작) | Fast RPM 센서/ESC 텔레메트리 연동 권장 |
| **장점** | 1. 과거 4.4 시절 익숙했던 직관적 요 킥 보상 복원<br>2. RPM 센서 없는 기체에서도 피드포워드 킥 보상 가능 | 1. 펌웨어 개조 불필요 (순정 유지)<br>2. 실제 로터 부하에 따른 물리적 정밀 토크 상쇄<br>3. 공식 릴리즈 및 Configurator 표준과 100% 일치 |
| **단점** | 1. 펌웨어 커스텀 패치 필요 (새 릴리즈마다 수동 머지)<br>2. 급격한 키 털기 시 실제 RPM 부하와 무관한 과보상 가능 | RPM 센서나 ESC 텔레메트리가 없으면 Inertia Precomp 기능 동작 불가 |
| **수정 범위** | 펌웨어 소스 최소 6개 파일 (`pg/pid.h`, `pg/pid.c`, `flight/pid.h`, `flight/pid.c` 2곳, `msp.c`, `cli/settings.c`) + 선택(`blackbox.c`, `rc_adjustments`) + 앱 `i8` 파싱 1곳 | 펌웨어 무수정. 앱(`rfcap-apk`) UI에서 미사용 항목 정리 + 버전 분기 4줄 + `i8` 불필요(Impulse 숨김 시) |

### 5-1. 방안 C의 실체 (신규 — "2줄 수정" 오해 해소)
기존 문서의 방안 C("펌웨어 소스에서 2줄만 수정")는 MSP 더미 슬롯 2바이트의 존재를 강조한 표현이나, 실제 복원에 필요한 최소 수정은 방안 A와 동일합니다. MSP 2줄 연결만으로는 `pidProfile_t`에 저장할 변수도, `collDynamicFilter`도, `yawCollectiveHF` 연산도 없기 때문입니다. C와 A의 차이는 "프로토콜 변경 없이(패킷 길이·순서 유지) 복원 가능하다"는 점이지 작업량이 2줄이라는 의미가 아닙니다. 따라서 본 문서에서는 A와 C를 **"더미 슬롯 재활용 복원"** 단일 방안으로 통합 이해할 것을 권장하며, 표의 방안 1이 곧 A+C입니다.

---

## 6. 최종 결론 및 권장 사항

1. **사용자 궁금증에 대한 답변 요약**:
   - **사용할 수 없는 이유**: Rotorflight 개발팀이 4.5 버전(정확히는 4.4 스냅샷→4.5.0 사이 `61879f99d`, 2025-01-20)에서 요 프리컴펜세이션 아키텍처를 전면 리팩토링(`Refactor yaw precomp`)하여, 구형 스틱 미분 방식인 'Impulse'를 폐기하고 물리 기반의 'Inertia Precomp + Quadratic Drag' 모델로 대체했기 때문입니다.
   - **완전 삭제 여부**: **완전히 삭제된 상태**입니다. MSP 패킷 배열의 위치 호환성을 위한 2바이트 빈자리(`0`)만 남겨두고 알고리즘과 내부 변수는 완전히 지워졌습니다. (11개 파일, §2-1 표 참조)
   - **복원 가능 여부**: MSP 패킷에 더미 슬롯 2바이트가 그대로 남아있으므로, **통신 프로토콜을 깨뜨리지 않고 펌웨어 내부에서 완벽하게 복원할 수 있습니다.** 단 2줄이 아니라 최소 6파일 수정 + 앱 `i8` 파싱이 필요합니다 (§4-1~4-2).

2. **권장 해결 전략**:
   - **기체가 RPM 텔레메트리를 지원하는 경우**:
     - 펌웨어를 굳이 구형 로직으로 개조할 필요 없이, 현재 펌웨어의 공식 기능인 **Inertia Precomp Gain / Cutoff**를 튜닝하여 사용하는 것이 비행성 면에서 훨씬 우수합니다. (앱 UI에서 구형 Impulse 2개를 숨기거나 안내 표시 추가 — 원본 `profiles.js:583` 분기 그대로 이식)
   - **RPM 텔레메트리가 없는 기체이거나 구형 Impulse 조작감을 반드시 되살려야 하는 경우**:
     - 제4장에 정리된 단계별 펌웨어 소스 수정을 `/home/betaflight/rotorflight` 저장소에 적용하여 빌드하면, 앱의 현재 UI 그대로 2개 옵션을 즉시 정상 사용할 수 있습니다. 단 rfcap-apk `i8` 파싱을 먼저 수정하지 않으면 음수 gain이 어긋나 보입니다.

---

## 부록 A. 버전·API 대응표 (신규 — 혼동 방지)
| 표기 | 값 | 출처 |
| :--- | :--- | :--- |
| 펌웨어 | 4.6.x (`FC_VERSION_MAJOR/MINOR`, `version.h:28-29`) | `RF-4.6.x` 브랜치 |
| Configurator (PC) | 2.3.x | `Releases.md` ("firmware for RF 2.3 uses version number 4.6.x") |
| MSP API | 12.9 (`msp_protocol.h:57-58`) | 현 브랜치. Impulse→Inertia 전환 분기점은 **12.8** (`73e5fd112` Increment MSP to 12.8). 즉 12.8 펌웨어 = 이미 Impulse 삭제됨 |
| 삭제 커밋 | `61879f99d` (2025-01-20) | `snapshot/4.4.0-20240929-48` ~ `release/4.5.0` 사이. 4.5.0/4.5.1/4.6.0 모두 삭제 상태 유지 |
| 후속 Inertia 개선 | `c06382ebc` (2025-03-29, #274) | PT2 20Hz + gain /200 리스케일 |

## 부록 B. 관련 파일·행번호 색인 (신규 — 재검증용)
- `src/main/pg/pid.h:137-140` — 현 구조체 (Inertia 2행). 구 위치 `61879f99d^:169-170`.
- `src/main/pg/pid.c:70-74` — 현 기본값. 구 위치 `61879f99d^:84-85`.
- `src/main/flight/pid.h:85-97` — 현 `pidPrecomp_t`. 구 `collDeflectionFilter×3 + collDynamicFilter + yawCollectiveDynamicGain`.
- `src/main/flight/pid.c:558-581` (`pidInitFilters`), `583-` (`pidLoadProfile`, precomp 갱신 677-690행), `883-947` (`pidApplyPrecomp`, `dragCoef` 865행).
- `src/main/msp/msp.c:1918-1969` (OUT), `2933-2994` (IN). 더미 OUT 1944-1945 / IN 2959-2960, Inertia OUT 1967-1968 / IN 2988-2990.
- `src/main/cli/settings.c:1139-1145` — 현 yaw precomp/FF/Inertia 행. 구 Impulse 행 `61879f99d^:1117-1118`.
- `src/main/blackbox/blackbox.c:1691-1697` — `yaw_precomp`, `yaw_inertia_precomp` 헤더.
- `src/main/fc/rc_adjustments.h:72-75` (30/31 enum 잔존), `130-131` (66/67 Inertia), `src/main/fc/rc_adjustments.c:199-204` (`ADJ_ENTRY` — 30/31 제거됨, Inertia/YAW_PRECOMP_CUTOFF만 존재).
- `src/main/flight/pid.c:386-543` — 현 adjustment get/set군 (Inertia 523-543행).
- 원본 Configurator: `src/js/tabs/profiles.js:229-234/374-379/581-593`, `src/js/msp/MSPHelper.js:1211-1214/1235-1238/2200-2230`, `src/js/fc.svelte.js:574-575/598-599`, `src/tabs/profiles.html:403-446`, `locales/en/messages.json:5003-5026`.
- rfcap-apk: `www/tabs/Profiles.html:1834-1857` (입력란), `2543-2556` (기본값 — 펌웨어 `pg/pid.c`와 상이, 앱 초기값일 뿐), `2742-2791` (읽기 테이블), `2879-2901` (저장 페이로드), `3320-3323/3818-3821` (바인딩/수집), `2717-2740` (`_rd` 파서).
- 구 잔재: `src/main/target/configs/sf411.config:903-904` (구 파라미터명 그대로 — 신 CLI에서 unknown).

## 부록 C. 문서 변경 이력
- 2026-09-26 초판: 무응답 원인·삭제 커밋·구/신 수식·복원 6단계·방안 비교 작성.
- 2026-09-26 보강: ① MSP 바이트맵·부호(sign) 이중 해석·Decay→fc 환산표 추가 ② 삭제 파일별 상세표·후속 #274 스케일 변경·버전 대응표 추가 ③ `pg/pid.h` `uint8_t` 원복 정정 + `(int8_t)` 캐스트 주의 ④ `pidInitFilters`/`pidLoadProfile` 2곳 수정 전제 정정 ⑤ Adjustment/블랙박스 누락분 + 검증 체크리스트(§4-2) 추가 ⑥ 방안 C "2줄" 오해 해소(§5-1) ⑦ rfcap-apk 행번호 실측·버전 분기 부재·`i8` 2차 버그 추가 ⑧ 부록 A/B/C 신설. **코드 수정 없음.**

