# Rotorflight Target 생성 가이드
## `.config` → `target.h` / `target.c` / `target.mk`

> 목적: `.config`를 기준으로 Rotorflight target 파일을 처음 생성한 뒤, 소스와 빌드로 검증하는 절차를 정리한다.
>
> **중요:** 이 문서는 `.config`를 출발점으로 한 **초기 target 생성 절차**다. 최종적으로는 현재 소스의 compile guard, MCU 지원 여부, timer/DMA 정의, 실제 빌드를 통해 검증해야 한다.

---

## 1. 전체 절차

```text
.config
  │
  ├─ MCU / board 정보 ───────────────→ target.mk
  │
  ├─ GPIO / UART / SPI / I2C / ADC ─→ target.h
  │
  └─ Timer / PWM / DMA / resource ───→ target.c
                                      │
                                      ▼
                               소스/compile guard 확인
                                      │
                                      ▼
                                   build
```

권장 순서는 다음과 같다.

1. `.config`에서 실제 선택된 MCU와 기능을 확인한다.
2. Unified Target 여부를 확인한다.
3. `target.h`에 보드의 기능/핀 정의를 작성한다.
4. `target.c`에 resource와 timer/DMA 정보를 작성한다.
5. `target.mk`에 MCU와 target 정보를 작성한다.
6. 필요한 `USE_*` 기능이 실제 소스에서 어떤 조건으로 활성화되는지 확인한다.
7. timer/DMA 충돌을 확인한다.
8. 실제 빌드한다.

---

# 2. `.config` 확인

먼저 대상 `.config`를 찾는다.

확인할 항목은 최소한 다음과 같다.

- MCU / CPU
- UART
- SPI
- I2C
- ADC
- LED / BEEPER
- 센서
- Timer / PWM
- DMA
- Unified Target 관련 설정
- Software Serial 사용 여부
- 각 기능의 `USE_*` 설정

`.config`의 값은 그대로 target 파일에 복사하는 것이 아니라, **target 파일의 문법에 맞게 변환**해서 사용한다.

---

# 3. Unified Target 확인

현재 설정이 Unified Target 기반인지 먼저 확인한다.

Unified Target이면 해당 target의 기존 구조와 설정을 우선 확인한다. 새 target을 만드는 경우에도 기존 Unified 설정과 충돌하지 않는지 확인해야 한다.

Unified Target 관련 설정은 문서 전체의 기본 생성 절차와 분리해서 생각하는 것이 좋다.

### 권장 원칙

- 기존 Unified Target이 있으면 그것을 먼저 분석한다.
- legacy 방식의 target 생성이 필요한 경우에만 별도 절차를 적용한다.
- Unified 설정과 `target.h` / `target.c`의 중복 정의가 없는지 확인한다.

---

# 4. `target.h` 작성

`target.h`는 보드의 **기능과 핀/하드웨어 연결 정보**를 정의하는 파일로 생각한다.

주요 항목:

- 보드 이름
- MCU 관련 기본 정의
- LED
- BEEPER
- UART
- SPI
- I2C
- ADC
- 센서 연결
- USB
- 기타 board-specific feature

예:

```c
#define TARGET_BOARD_IDENTIFIER "MYTARGET"

#define USE_UART1
#define UART1_TX_PIN PA9
#define UART1_RX_PIN PA10

#define USE_SPI1
#define SPI1_SCK_PIN  PA5
#define SPI1_MISO_PIN PB4
#define SPI1_MOSI_PIN PB5
```

실제 매크로 이름과 필요한 정의는 **현재 Rotorflight 소스의 해당 driver/header/target 예제**를 기준으로 확인한다.

## `USE_*` 처리 원칙

`.config`에 `USE_*`가 있다고 해서 무조건 `target.h`에 그대로 넣지 않는다.

다음 세 종류를 구분한다.

1. target에서 직접 정의해야 하는 기능
2. 다른 공통 헤더에서 자동으로 정의되는 기능
3. 특정 driver의 compile guard에 의해 필요한 기능

특히 `common_pre.h` 등에서 자동으로 처리되는 항목은 중복 정의하지 않는다.

---

# 5. 핀 번호 변환

`.config` 또는 CLI/resource 정보의 핀 표현을 target 파일의 GPIO 표현으로 변환한다.

예:

```text
PA9  → PA9
PB6  → PB6
PC13 → PC13
```

숫자만 보고 판단하지 말고 **포트와 핀 번호를 함께 유지**한다.

다음 항목은 서로 혼동하지 않는다.

- GPIO pin
- Timer channel
- DMA stream/channel
- UART 번호
- SPI 번호
- I2C 번호

---

# 6. `target.c` 작성

`target.c`는 주로 **resource와 timer hardware 연결**을 정의한다.

확인할 항목:

- motor output
- servo output
- LED strip
- UART 관련 timer/resource
- ADC resource
- 기타 timer 기반 peripheral
- DMA가 필요한 timer

예시 형태:

```c
timerHardware_t timerHardware[] = {
    DEF_TIM(TIM1, CH1, PA8,  TIM_USE_MOTOR, 0, 0),
    DEF_TIM(TIM1, CH2, PA9,  TIM_USE_MOTOR, 0, 0),
};
```

실제 인자는 현재 소스의 `DEF_TIM` 정의와 기존 target을 기준으로 맞춘다.

---

# 7. Timer 검증

Timer는 단순히 핀 번호만 맞으면 되는 것이 아니다.

각 항목에 대해 다음을 확인한다.

- TIM 번호
- channel
- GPIO pin
- 용도 (`TIM_USE_MOTOR`, `TIM_USE_SERVO` 등)
- DMA 사용 여부
- 다른 peripheral과의 충돌 여부

## `USABLE_TIMER_CHANNEL_COUNT`

`USABLE_TIMER_CHANNEL_COUNT`와 `timerHardware[]`의 실제 사용 항목은 서로 일관되게 유지한다.

다만 **두 값이 다르면 무조건 C 링크 오류가 발생한다고 단정하면 안 된다.**

배열 초기화 자체는 C 언어 규칙에 따라 남은 요소가 0으로 초기화될 수 있으므로, 핵심은 링크 오류가 아니라 **의도하지 않은 빈 timer entry 또는 잘못된 timer count가 생기지 않도록 실제 정의를 일치시키는 것**이다.

따라서 다음처럼 검증한다.

```text
실제 timerHardware 항목 수
        ↕
USABLE_TIMER_CHANNEL_COUNT
        ↕
보드에서 실제 사용 가능한 timer/channel
```

---

# 8. DMA 검증

DMA는 가장 주의해서 확인해야 하는 부분이다.

`.config`에서 얻은 DMA 정보의 숫자를 `DEF_TIM`의 `dmaopt`에 **그대로 복사한다고 가정하지 않는다.**

검증 순서:

1. 해당 TIM/channel을 확인한다.
2. MCU의 DMA mapping을 확인한다.
3. Rotorflight의 현재 DMA 정의와 `DEF_TIM` 처리 방식을 확인한다.
4. 동일 DMA resource를 다른 peripheral이 사용하는지 확인한다.
5. 기존에 같은 MCU/유사 board에서 사용하는 target이 있으면 비교한다.
6. 최종적으로 build에서 확인한다.

즉:

```text
.config DMA 값
      ↓
DMA mapping 해석
      ↓
Rotorflight target 표현으로 변환
      ↓
충돌 확인
      ↓
build
```

**DMA 숫자를 기계적으로 복사하는 규칙으로 문서화하지 않는다.**

---

# 9. `target.mk` 작성

`target.mk`는 target의 빌드 대상과 MCU 정보를 정의한다.

주요 확인 항목:

- target 이름
- MCU family / CPU
- board-specific compile option
- 필요한 source
- target 관련 build 설정

기본 원칙은 **현재 동일 MCU를 사용하는 target의 `target.mk`를 먼저 참고하는 것**이다.

`USE_*`가 있다고 해서 source 파일을 임의로 추가하지 않는다. 실제 source의 compile guard와 build system에서 해당 source가 어떻게 포함되는지 확인한다.

---

# 10. Driver / `USE_*` 확인

기능 이름만 보고 source 파일을 추측하지 않는다.

예를 들어 센서나 barometer를 추가할 때는 다음을 확인한다.

```text
target.h
   ↓
USE_* 정의
   ↓
해당 driver의 #ifdef / compile guard
   ↓
필요 source가 build에 포함되는지 확인
```

특히 BMI270, DPS310 같은 특정 센서의 세부 조건은 Rotorflight 버전에 따라 달라질 수 있으므로, **고정된 전체 매핑표를 유지하기보다 현재 소스의 compile guard를 직접 확인하는 방식**을 권장한다.

---

# 11. Software Serial

Software Serial을 사용하는 경우에는 별도로 확인한다.

확인 항목:

- 해당 UART/resource가 Software Serial과 충돌하지 않는가?
- timer resource와 충돌하지 않는가?
- 동일 pin을 다른 peripheral이 사용하지 않는가?
- `.config`에서 Software Serial 관련 설정이 실제 target 설정과 일치하는가?

Software Serial 설명은 여러 곳에 반복하지 말고 이 절에서 한 번에 관리한다.

---

# 12. 공통 헤더의 자동 정의 확인

일부 `USE_*`는 공통 헤더에서 다른 설정을 기반으로 자동 정의될 수 있다.

따라서 target.h를 작성할 때는 다음을 먼저 확인한다.

```text
직접 정의해야 하는가?
        │
        ├─ YES → target.h에 정의
        │
        └─ NO
             ↓
       common_pre.h 등에서 자동 처리?
             │
             ├─ YES → 중복 정의하지 않음
             └─ NO  → 해당 driver의 compile guard 확인
```

이 원칙을 적용하면 불필요한 `#define USE_*`를 줄일 수 있다.

---

# 13. 빌드 전 체크리스트

빌드하기 전에 다음을 확인한다.

### MCU

- [ ] 실제 MCU가 target 설정과 일치한다.
- [ ] 해당 MCU가 현재 Rotorflight에서 지원되는지 확인했다.

### Pin / Peripheral

- [ ] UART pin 확인
- [ ] SPI pin 확인
- [ ] I2C pin 확인
- [ ] ADC pin 확인
- [ ] LED / BEEPER 확인
- [ ] 센서 연결 확인

### Timer

- [ ] TIM 번호 확인
- [ ] channel 확인
- [ ] GPIO pin 확인
- [ ] timer 용도 확인
- [ ] timer entry 수 확인

### DMA

- [ ] DMA mapping 확인
- [ ] DMA resource 충돌 확인
- [ ] `DEF_TIM`의 DMA 관련 인자를 현재 소스 기준으로 확인

### Feature

- [ ] 필요한 `USE_*` 확인
- [ ] 불필요한 `USE_*` 제거
- [ ] driver compile guard 확인
- [ ] Software Serial 충돌 확인

### Build

- [ ] `target.h` 확인
- [ ] `target.c` 확인
- [ ] `target.mk` 확인
- [ ] 실제 build 실행
- [ ] build error 발생 시 해당 driver/target 정의부터 역추적

---

# 14. 오류가 발생했을 때의 확인 순서

## 1) Compile error

먼저 오류가 발생한 파일과 `#ifdef` 조건을 확인한다.

```text
오류 파일
  ↓
어떤 USE_*가 활성화되었는가?
  ↓
해당 compile guard는 무엇인가?
  ↓
target.h / target.mk 정의가 맞는가?
```

## 2) Timer 관련 오류

```text
TIM
 ↓
channel
 ↓
pin
 ↓
timerHardware[]
 ↓
USABLE_TIMER_CHANNEL_COUNT
 ↓
DMA
```

순서로 확인한다.

## 3) DMA 관련 오류

DMA 숫자를 먼저 수정하기보다 해당 MCU의 DMA mapping과 현재 Rotorflight 정의를 확인한다.

## 4) Link error

Link error가 발생했다고 해서 원인을 `USABLE_TIMER_CHANNEL_COUNT` 하나로 단정하지 않는다.

다음 항목을 함께 확인한다.

- 중복 symbol
- 누락된 source
- 잘못된 `USE_*`
- target.mk source 구성
- timer/resource 정의
- MCU/architecture 설정

---

# 15. 최소 검증 절차

Target을 만든 뒤에는 다음 세 단계로 검증한다.

### 1단계 — 정적 확인

```text
.config
   ↕
target.h
target.c
target.mk
```

기능, pin, timer, DMA, MCU가 서로 일관되는지 확인한다.

### 2단계 — 소스 확인

필요한 `USE_*`와 driver compile guard를 현재 소스에서 확인한다.

### 3단계 — 실제 build

실제 build를 수행하고 오류가 발생하면 해당 정의를 역추적한다.

**빌드 성공을 target 검증의 최종 단계로 사용한다.**

---

# 16. 핵심 원칙 요약

1. `.config`는 target 생성의 **입력 자료**이지 최종 target 파일 그 자체가 아니다.
2. `target.h`는 기능/핀 정의, `target.c`는 resource/timer 정의, `target.mk`는 build/MCU 구성을 담당한다.
3. `USE_*`는 이름만 보고 source를 추측하지 말고 현재 소스의 compile guard를 확인한다.
4. Timer는 TIM/channel/pin/용도를 함께 검증한다.
5. DMA 값은 기계적으로 복사하지 말고 현재 MCU와 Rotorflight의 DMA mapping을 확인한다.
6. `USABLE_TIMER_CHANNEL_COUNT`는 실제 timer 정의와 일관되게 유지하되, 불일치를 일반적인 링크 오류라고 단정하지 않는다.
7. Software Serial과 Unified Target은 예외/특수 절차로 분리해 관리한다.
8. 특정 board의 전체 예제나 과거 build log를 본문에 넣기보다 별도 예제로 관리한다.
9. 최종 검증은 **소스 확인 + 실제 build**로 한다.

---

## 17. 빠른 작업용 요약

```text
[1] .config 확인
      ↓
[2] Unified 여부 확인
      ↓
[3] MCU 확인
      ↓
[4] target.h 작성
      ├─ pin
      ├─ UART/SPI/I2C
      ├─ ADC
      ├─ sensor
      └─ USE_*
      ↓
[5] target.c 작성
      ├─ resource
      ├─ timer
      └─ DMA
      ↓
[6] target.mk 작성
      ├─ MCU
      └─ build/source 설정
      ↓
[7] compile guard / DMA / timer 검증
      ↓
[8] build
      ↓
[9] 오류 발생 시 해당 정의 역추적
```

이 문서의 기준은 **“무엇을 복사할 것인가”보다 “어떤 항목을 어디에서 검증할 것인가”**에 둔다.
