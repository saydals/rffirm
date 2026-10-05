# Rotorflight 테일 보상 비교: Collective FF vs Impulse FF (vs Inertia Precomp)

**작성일**: 2026-09-26  
**대상 버전**: Rotorflight 4.6 (커스텀 빌드) / rfconfigurator / rfcap-apk  
**문서 목적**: 메인 로터 콜렉티브 피치 변화에 대응하는 두 핵심 요(Yaw) 피드포워드인 **Collective FF(정적 항력 보상)**와 **Impulse FF(과도 상태 고역 보상)**의 물리적 배경, 제어 알고리즘 수식, 튜닝 방법 및 상호작용의 차이를 상세히 정리한다. (신규 추가된 Inertia Precomp와의 관계도 함께 다룸)

---

## 1. 한눈에 보는 핵심 요약 표

| 구분 | Collective FF (정적 항력 보상) | Impulse FF (동적/임펄스 보상) | Inertia Precomp (관성 보상, 4.5+) |
|---|---|---|---|
| **물리적 대상** | 메인 블레이드의 **공기역학적 항력(Aerodynamic Drag)** 증가로 인한 지속적인 반작용 토크 | 스틱을 **급격히 칠 때 순간적으로 발생하는 과도 토크 스파이크** | RPM 변동에 의한 **메인 로터 회전체 각운동량 변화($I \cdot \dot{\omega}$)** |
| **신호 성분** | 콜렉티브 변위의 **저주파/정상 상태(DC/Low-Freq)** | 콜렉티브 변위의 **고주파/과도 상태(AC/High-Pass)** | 헤드스피드(RPM 센서)의 **시간 미분($d\omega/dt$)** |
| **수학 모델** | $\text{Drag} \propto (\text{Deflection})^2$ (2차 함수 항력 모델) | $\text{HF} = \text{Deflection} - \text{LPF}_{pt1}(\text{Deflection})$ | $\tau = \frac{d}{dt}\text{RPM}_{\text{filt}}$ |
| **적용 시점** | 콜렉티브 피치가 들어가 있는 **내내 지속적**으로 유지 | 피치를 움직이는 **찰나(0.05~0.3초)에만 펀치**처럼 나오고 즉시 소멸 | RPM이 실제로 떨어지거나 회복되는 **가감속 구간 동안** 작동 |
| **CLI 파라미터** | `yaw_collective_ff_gain` (0 ~ 250) | `yaw_collective_dynamic_gain` (-125 ~ 125)<br>`yaw_collective_dynamic_decay` (1 ~ 250) | `yaw_inertia_precomp_gain` (0 ~ 250)<br>`yaw_inertia_precomp_cutoff` (0 ~ 250) |
| **앱 표기 (GUI)** | `Collective FF` | `Impulse FF Gain`<br>`Impulse FF Decay` | `Inertia Precomp Gain`<br>`Inertia Precomp Cutoff` |
| **필수 센서** | 없음 (스틱 변위만 사용) | **없음 (스틱 변위만 사용, 비-RPM 기체 필수)** | **RPM 텔레메트리 필수** (ESC 센서 등) |
| **음수 게인 지원** | 불가 (0 ~ 250 양수만) | **가능 (-125 ~ 125 Signed i8)** | 불가 (0 ~ 250 양수만) |

---

## 2. 헬리콥터 요 킥(Yaw Kick)의 물리적 메커니즘

헬리콥터에서 콜렉티브 피치(Collective Pitch)를 급격히 올리거나 내릴 때 꼬리가 돌아가는 현상(Yaw Kick)은 단일 원인이 아니라 **시간 영역(Time-Domain)이 서로 다른 세 가지 물리 현상의 합성**으로 발생합니다:

```
[콜렉티브 스틱 급상승 순간의 토크 변화 구조]

토크(Torque)
  ▲
  │        ┌─ [1] 순간 피크 토크: Impulse FF가 담당 (스틱 급가속 순간)
  │       / \
  │      /   \     ┌─ [2] RPM 드룹 관성 토크: Inertia Precomp가 담당 (RPM 회복 구간)
  │     /     \___/ \
  │    /             \────────────────── [3] 정상 상태 지속 항력: Collective FF가 담당 (호버/상승 유지)
  │   /
  └──┴───────────────────────────────────► 시간(Time)
     0      0.1      0.3       1.0 (sec)
```

1. **과도 토크 스파이크 (0 ~ 0.1초 - Impulse 영역)**:
   - 스틱을 빠르게 쳐서 블레이드 각도가 급격히 바뀌는 순간, 블레이드 주변 공기 흐름이 박리되고 유도 기류가 미처 형성되지 않아 유효 받음각이 순간적으로 극대화됩니다.
   - 이때 메인 로터 마스트에 순간적인 역토크 충격(Impulse)이 가해집니다.
2. **로터 회전 감속에 의한 관성 방출 (0.1 ~ 0.4초 - Inertia 영역)**:
   - 갑작스러운 부하 증가로 모터/엔진 출력이 따라가지 못해 메인 로터의 RPM이 일시적으로 떨어집니다(Head Speed Droop).
   - 회전체의 각운동량 보존 법칙($\tau = -I \frac{d\omega}{dt}$)에 의해 RPM이 떨어지는 동안에는 오히려 로터가 기체에 회전력을 전달하고, 다시 거버너가 RPM을 회복시키는 과정에서 강한 모터 역토크가 발생합니다.
3. **정상 상태 공기역학 항력 (0.3초 이후 지속 - Collective FF 영역)**:
   - 기동이 안정화된 후, 피치가 들어간 블레이드는 공기를 아래로 밀어내면서 지속적인 유도 항력과 형상 항력을 받습니다.
   - 피치가 유지되는 한 테일 로터는 이 항력을 계속해서 상쇄시켜야 합니다.

---

## 3. 알고리즘 및 펌웨어 소스코드 상세 비교

Rotorflight 펌웨어의 `src/main/flight/pid.c`의 `pidApplyPrecomp()` 함수에서 두 보상이 계산되는 실제 수식 구조입니다:

### 3-1. Collective FF (정적 항력 피드포워드)

#### 수식 흐름
```c
// 1. 콜렉티브 및 사이클릭 변위에 게인을 곱해 유효 블레이드 변위 계산
const float mainDeflection =
    fabsf(collectiveDeflection) * pid.precomp.yawCollectiveFFGain +
    fabsf(cyclicDeflection)     * pid.precomp.yawCyclicFFGain;

// 2. 블레이드 항력 계수 추정 (2차 함수 비선형 모델)
//    dragCoef(x) = x * x;  (각도가 커질수록 항력은 제곱으로 급증함)
const float mainDrag = dragCoef(mainDeflection);

// 3. 저역통과 필터(LPF) 적용 (노이즈 제거 및 서보 응답 속도 매칭)
const float mainPrecomp = filterApply(&pid.precomp.yawPrecompFilter, mainDrag);
```

#### 특징
- **절댓값 처리 (`fabsf`)**: 메인 로터가 정회전(우회전)할 때, 콜렉티브 피치가 **정피치(+)**든 **배면 마이너스 피치(-)**든 공기 저항은 항상 메인 로터 회전을 방해하는 방향(기체를 반대로 돌리려는 방향)으로 작용합니다. 따라서 피치 부호에 상관없이 동일한 방향의 테일 밀어주기가 필요합니다.
- **2차 비선형 모델 (`dragCoef(x) = x²`)**: 블레이드의 항력 공식($D = \frac{1}{2}\rho V^2 S C_d$)에서 받음각에 따른 항력 계수 곡선은 선형이 아니라 2차 포물선에 가깝습니다. 피치가 0도 근처일 때는 작고, 10도 이상에서는 폭발적으로 커지는 물리적 특성을 정확히 모사합니다.
- **필터 특성**: `yaw_precomp_cutoff` (기본 15~25Hz) 저역통과 필터를 거치므로 고주파 스틱 떨림은 걸러내고 부드러운 항력 추세를 테일에 전달합니다.

---

### 3-2. Impulse FF (동적/임펄스 고역통과 피드포워드)

#### 수식 흐름
```c
// 1. 1차 저역통과 필터(PT1)로 콜렉티브의 완만한 성분(DC/저주파) 추출
const float collectiveLF = pt1FilterApply(&pid.precomp.collDynamicFilter, collectiveDeflection);

// 2. 원래 신호에서 저주파를 빼서 '순간적인 변화율(고주파/과도 성분)'만 남김 (HPF)
const float collectiveHF = collectiveDeflection - collectiveLF;

// 3. 고역 통과 신호의 절댓값에 임펄스 게인을 곱함
const float yawCollectiveHF = fabsf(collectiveHF) * pid.precomp.yawCollectiveDynamicGain;
```

#### 필터 컷오프와 감쇠 시간(Decay)의 관계
- `collDynamicFilter`의 차단 주파수 $f_c$는 `decay` 파라미터에 의해 동적으로 결정됩니다:
  $$f_c = \frac{100.0}{\text{constrain}(decay, 1, 250)} \quad [\text{Hz}]$$
- **Decay가 작을 때 (예: 10)**: $f_c = 10\text{Hz}$ → 펄스가 매우 짧고 날카롭게 튀고(약 0.03초) 바로 사라집니다.
- **Decay가 클 때 (예: 60)**: $f_c = 1.67\text{Hz}$ → 펄스가 0.2~0.3초간 길게 지속되며 서서히 감쇠합니다. (기본값: `25` → 약 4Hz, 0.1초 내외 지속)

#### 특징
- **고역통과 필터(HPF)**: 스틱을 가만히 두면 콜렉티브 피치가 +14도 끝에 가 있어도 $collectiveHF = 0$이 되어 출력이 **완전히 0**으로 돌아갑니다. 오직 **스틱을 움직이는 동안의 속도**에만 반응합니다.
- **음수 게인 지원 (-125 ~ 125)**:
  - 일반적인 기체: 피치를 급격히 올릴 때 메인 로터 토크가 순간 증가하므로 정방향 보상(양수 게인).
  - 특수한 메커니즘/모터 테일/특정 거버너 조합: 스틱을 치는 순간 거버너가 순간 과보상하여 RPM이 치솟거나 반대로 오버슈트가 날 때, 테일이 반대로 튀는 기체가 있습니다. 이때는 **음수 게인**을 주어 순간 킥을 반대 방향으로 눌러줄 수 있습니다.


---

### 3-3. 두 보상의 최종 합산

계산된 값들은 다음과 같이 하나로 묶여 테일 PID의 **F-term(피드포워드)** 및 **pidSum**에 직접 가산됩니다:

$$\text{totalPrecomp} = \Big( \underbrace{\text{mainPrecomp}}_{\text{Collective FF (정적)}} + \underbrace{\text{torquePrecomp}}_{\text{Inertia Precomp (관성)}} + \underbrace{\text{yawCollectiveHF}}_{\text{Impulse FF (동적)}} \Big) \times \text{mixerRotationSign} \times \text{spoolUpRatio}$$

- `mixerRotationSign`: 메인 로터 회전 방향(CW 시계방향 / CCW 반시계방향)에 따라 보상 방향을 자동 반전.
- `spoolUpRatio`: 스풀업 중(로터가 완전히 돌기 전)에는 0~1 사이로 스케일링되어 테일이 지면에서 갑자기 차는 것을 방지.

---

## 4. 실전 비행 및 튜닝 시 차이점

### 4-1. 이상 현상(Symptom)별 튜닝 타겟

| 비행 중 나타나는 현상 | 원인 파라미터 | 권장 조치 |
|---|---|---|
| **급상승(Punch-out)을 팍 칠 때, 첫 0.1초 동안 테일이 툭 찼다가** 곧바로 제자리로 돌아옴 | **Impulse FF 부족** | `yawFFImpulseGain` 값을 10~20 단위로 올려줌 |
| 급상승 순간 테일이 오히려 반대쪽(토크 상쇄 방향보다 과하게)으로 튕겼다가 돌아옴 | **Impulse FF 과다** | `yawFFImpulseGain`을 낮추거나 감쇠(`Decay`)가 너무 길지 않은지 확인 |
| 급상승을 치고 **상승하는 내내(1~2초간 계속) 테일이 한쪽으로 밀려나 있음** | **Collective FF 부족** | `yawFFCollectiveGain` 값을 10 단위로 올려줌 |
| 상승하는 동안 테일이 서서히 반대쪽으로 돌아가 있음 | **Collective FF 과다** | `yawFFCollectiveGain` 값을 줄여줌 |
| 스틱을 빠르게 툭툭 칠 때마다 테일에서 날카로운 진동(Chirp/Twitch)이 발생함 | **Impulse FF 과다/노이즈** | `yawFFImpulseGain` 축소 또는 `Decay` 증가 |
| 틱톡(Tic-Toc)이나 펀치아웃 연타 시 피치 반전 구간마다 테일이 털림 | **Impulse + Collective 밸런스** | 아래 4-2 가이드 순서대로 분리 튜닝 |

---

### 4-2. 추천 튜닝 순서 (Step-by-Step)

피드포워드가 여러 개 겹치면 원인 분석이 어려워지므로 **반드시 정적 항력부터 잡고 과도 보상을 잡아야 합니다.**

1. **Step 1: Impulse와 Inertia를 모두 0으로 설정**
   - `yaw_collective_dynamic_gain = 0`
   - `yaw_inertia_precomp_gain = 0`
2. **Step 2: Collective FF (정적 항력) 맞추기**
   - 호버링 상태에서 콜렉티브를 **부드럽고 일정하게 천천히 끝까지 밀어올려** 지속 상승 비행을 합니다.
   - 이때 스틱 상승 직후의 순간 킥은 무시하고, **상승하는 동안 기수 방향이 틀어지는지** 확인합니다.
   - 상승 내내 기수가 토크 반작용 방향으로 밀리면 `yawFFCollectiveGain` 증가, 반대로 돌면 감소.
3. **Step 3: Impulse FF (순간 과도 킥) 잡기**
   - 이제 정지 상태에서 콜렉티브 스틱을 **최대한 빠르고 공격적으로 펀치아웃(Punch-out)** 합니다.
   - 스틱을 치는 순간 테일이 0.1초간 툭 도는 요 킥(Yaw Kick)의 크기를 관찰합니다.
   - 테일이 덜렁거리지 않고 똑바로 고정될 때까지 `yawFFImpulseGain`을 10씩 올립니다. (일반 권장값: 20 ~ 50)
   - 킥이 잡혔는데 약간의 반동(바운스백)이 생기면 `yawFFImpulseDecay`를 기본 25에서 15~20(더 짧게)으로 줄여봅니다.

---

## 5. 기체 구성별 권장 세팅 가이드

### 1) RPM 텔레메트리가 없는 기체 (마이크로 헬기, 구형 변속기)
- **특징**: 메인 로터의 실시간 RPM 정보를 FC가 알 수 없으므로 `Inertia Precomp`는 아예 동작하지 않습니다.
- **필수 구성**:
  - `Collective FF`: **활성화** (기본값 약 30 ~ 60)
  - `Impulse FF`: **반드시 활성화** (권장 Gain: 25 ~ 50, Decay: 20 ~ 30)
  - `Inertia Precomp`: **0** (비활성)
- **설명**: 기계식 테일이든 모터 테일이든 스틱 미분 기반의 Impulse FF가 급격한 피치 조작 시 유일한 과도 토크 억제 수단이 됩니다.

### 2) 고성능 3D 기체 + RPM 텔레메트리 + 거버너 연동 기체
- **특징**: ESC에서 빠른 RPM 텔레메트리가 들어오며 Rotorflight 내장 거버너 또는 변속기 거버너가 작동 중.
- **권장 구성**:
  - `Collective FF`: **활성화** (항력 보상 기본)
  - `Inertia Precomp`: **주력 사용** (Gain: 30 ~ 70, Cutoff: 10 ~ 20Hz)
  - `Impulse FF`: **0 또는 보조용 소량(10 ~ 20)**
- **설명**: RPM 피드백 기반의 관성 보상이 물리적으로 더 정확하므로 이를 기본으로 사용하되, 스틱 조작 초기 0.05초 동안 RPM이 떨어지기 전 아주 초기의 서보 응답 딜레이를 메우기 위해 Impulse를 소량 믹싱하면 가장 완벽한 테일 홀딩이 나옵니다.
- **주의**: 둘 다 과도하게 크게 주면 두 보상이 겹쳐서 순간 과보상(오버슈트)으로 인한 테일 헌팅이 발생하므로 하나씩 값을 올리며 테스트해야 합니다.

