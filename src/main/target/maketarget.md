# Rotorflight 타겟 생성 가이드 (maketarget)

`src/main/target/configs/` 의 보드 정보(`.config`)를 읽어
`src/main/target/<TARGET>/` 디렉토리와 빌드 필수 3파일 `target.c` / `target.h` / `target.mk` 를
**이 문서만 보고** 생성하기 위한 가이드다.

이 문서는 자기완결형이다. 다른 타겟 디렉토리를 열어보지 않아도 아래 표와 템플릿만으로 생성이 가능하다.

---

## 0. 작업 절차 (요약)

사용자가 "○○ 보드 타겟 만들어줘" 라고 하면 다음 순서로 진행한다.

1. `src/main/target/configs/` 에서 해당 보드의 `.config` 파일을 찾는다. (§1)
2. **먼저 `grep -c 'define USE_' <config>` 를 실행한다.**
   - 결과가 `0` 이면 **유니파이드 타겟 config** 다. 센서 칩이 특정되지 않으므로
     타겟 파일을 만들기 전에 **§4.2 의 분기 절차를 먼저 읽고 방침을 정한다.**
   - `1` 이상이면 아래 절차를 그대로 진행한다.
3. 타겟 이름과 디렉토리를 결정하고 생성한다. (§1)
4. `.config` 를 아래 5개 섹션으로 분해한다. (§2)
   - 헤더 주석(MCU) / `#define USE_*` / `resource` / `timer` + `dma` / `feature` `serial` `set`
5. `timer` + `dma pin` + `resource` → **target.c** 생성 (§3)
6. `#define USE_*` + `resource` + `set` + `feature` → **target.h** 생성 (§4)
7. MCU + `#define USE_*` + `set` → **target.mk** 생성 (§5)
8. 빌드 검증 및 체크리스트 확인 (§7)

전체 예시는 §6 에 처음부터 끝까지 실려 있다.

---

## 1. 입력과 출력

### 1.1 입력 파일

```
src/main/target/configs/<MANUFACTURER_ID>-<BOARD_NAME>.config
```

- 예: `AIKO-AIKONF7.config`, `MTKS-MATEKF405TE.config`
- 앞부분 `AIKO` = 제조사 ID, 뒷부분 `AIKONF7` = 보드 이름
- 이 디렉토리에는 400개 이상의 보드 config 가 들어 있다.
- 사용자가 보드 이름만 말한 경우 `ls src/main/target/configs | grep -i <보드명>` 으로 찾는다.

### 1.2 출력

```
src/main/target/<TARGET>/
├── target.c    # 타이머 채널 하드웨어 테이블
├── target.h    # 핀 / 장치 / 기능 매크로
└── target.mk   # MCU 그룹, FEATURES, 드라이버 소스
```

### 1.3 타겟 이름 규칙

- **타겟 이름 = 디렉토리 이름 = 보드 이름(제조사 ID 접두어 제외)**
  - `AIKO-AIKONF7.config` → 타겟 `AIKONF7` → `src/main/target/AIKONF7/`
- 빌드 시스템(`make/targets_list.mk`)은 `src/main/target/*/target.mk` 가 존재하는 디렉토리 이름을
  그대로 유효 타겟(`VALID_TARGETS`)으로 인식한다. 별도 등록 파일은 없다.
- 따라서 빌드 명령은 `make TARGET=AIKONF7` 이며, `make TARGET=AIKO-AIKONF7` 은 실패한다.

---

## 2. 공통 규칙

### 2.1 핀 이름 변환 (필수)

`.config` 의 핀 표기와 소스 코드의 핀 표기는 다르다. **반드시 변환**한다.

| .config 표기 | 소스 코드 표기 | 규칙 |
|---|---|---|
| `C06` | `PC6`  | `P` 접두 + 선행 0 제거 |
| `A05` | `PA5`  | 〃 |
| `A15` | `PA15` | 두 자리는 그대로 |
| `D02` | `PD2`  | 〃 |
| `B00` | `PB0`  | 〃 |
| `C03` | `PC3`  | ADC 핀도 동일 규칙 (선행 0 제거) |
| `NONE` | (정의하지 않음) | 해당 `#define` 자체를 생략 |

`resource ... NONE` 라인은 **무시**한다. 매크로를 만들지 않는다.

### 2.2 파일 헤더

`target.c` 와 `target.h` 는 GPL 헤더로 시작한다. 아래를 그대로 복사해 넣는다.

```c
/*
 * This file is part of Cleanflight and Betaflight.
 *
 * Cleanflight and Betaflight are free software. You can redistribute
 * this software and/or modify this software under the terms of the
 * GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option)
 * any later version.
 *
 * Cleanflight and Betaflight are distributed in the hope that they
 * will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this software.
 *
 * If not, see <http://www.gnu.org/licenses/>.
 */
```

`target.h` 는 헤더 바로 아래에 `#pragma once` 를 둔다. `target.mk` 에는 헤더가 없다.

### 2.3 MCU 판별

`.config` 첫 두 줄에서 MCU를 얻는다.

```
# Betaflight / STM32F7X2 (S7X2) 4.0.6 ...
#mcu STM32F7X2
```

`#mcu` 값(없으면 첫 줄의 `STM32xxxx`)이 §3의 `DEF_TIM` 인자 개수와 §5의 MCU 그룹을 결정한다.

---

## 3. target.c 생성

타이머 채널 하드웨어 테이블 하나만 정의하는 파일이다.

### 3.1 파일 템플릿

```c
<GPL 헤더 (§2.2)>

#include <stdint.h>

#include "platform.h"
#include "drivers/io.h"

#include "drivers/dma.h"
#include "drivers/timer.h"
#include "drivers/timer_def.h"

const timerHardware_t timerHardware[USABLE_TIMER_CHANNEL_COUNT] = {
    // 여기에 DEF_TIM(...) 라인들
};
```

배열 이름 `timerHardware`, 크기 `USABLE_TIMER_CHANNEL_COUNT`, `const` 는 고정이다.

### 3.2 DEF_TIM 매크로 형식 (MCU별로 인자 수가 다름)

| MCU | 형식 |
|---|---|
| STM32F4 / STM32F7 | `DEF_TIM(TIMx, CHx, Pxx, TIM_USE_*, out, dmaopt)` — **6인자** |
| STM32G4 / STM32H7 | `DEF_TIM(TIMx, CHx, Pxx, TIM_USE_*, out, dmaopt, upopt)` — **7인자** |

- `out` : 출력 극성/반전 플래그. 일반적으로 `0`.
- `dmaopt` : DMA 옵션 번호. §3.4 참조.
- `upopt` : (G4/H7 전용) timer UP DMA 옵션. 특별한 요구가 없으면 `0`.

채널 표기는 `CH1` `CH2` `CH3` `CH4` 와 상보 출력 `CH1N` `CH2N` `CH3N` 을 쓴다.
(G4 한정으로 `CH4N` 도 가능)

### 3.3 timer 라인 → DEF_TIM 변환

`.config` 의 `timer` 섹션은 다음과 같은 쌍으로 되어 있다.

```
timer C06 AF3
# pin C06: TIM8 CH1 (AF3)
```

- **바로 아래 주석 라인이 TIM 번호와 채널의 정답**이다. → `TIM8`, `CH1`
- 핀은 §2.1 규칙으로 변환 → `PC6`
- 주석이 없는 config 라면 해당 핀/AF 조합의 타이머를 MCU 데이터시트로 확인해야 한다.
  (대부분의 config 에는 주석이 있다)

### 3.4 dma 라인 → dmaopt 인자

`.config` 의 `dma` 섹션은 각 타이머 핀의 DMA 채널 선택을 지정한다.

```
dma pin C06 1
# pin C06: DMA2 Stream 2 Channel 7
```

- `dma pin <PIN> <n>` 의 **`<n>` 이 그대로 `DEF_TIM` 의 `dmaopt` 인자**가 된다.
- 해당 핀에 대한 `dma pin` 라인이 없으면 `dmaopt` 는 `0`.
- `dma pin <PIN> NONE` 이면 DMA 미사용이므로 `-1` 대신 `0` 을 쓰고, 필요 시 DSHOT 비트뱅으로 처리된다.
- `dma ADC 1 0` 같은 ADC/기타 DMA 라인은 target.c 가 아니라 target.h 의 `ADC1_DMA_OPT` 로 간다. (§4.4)

### 3.5 용도(TIM_USE_*) 매핑

`resource` 섹션에서 그 핀이 무엇으로 쓰이는지 찾아 용도를 정한다.
(`src/main/drivers/timer.h` 에 정의된 값만 사용 가능)

| resource | TIM_USE_* | 비고 |
|---|---|---|
| `MOTOR n <PIN>` | `TIM_USE_MOTOR` | |
| `SERVO n <PIN>` | `TIM_USE_SERVO` | `.config` 에 있으면 그대로 매핑 |
| `PPM 1 <PIN>` | `TIM_USE_PPM` | |
| `PWM n <PIN>` | `TIM_USE_PWM` | |
| `LED_STRIP 1 <PIN>` | `TIM_USE_LED` | |
| `CAMERA_CONTROL 1 <PIN>` | `TIM_USE_CAMERA_CONTROL` | |
| `FREQ n <PIN>` | `TIM_USE_FREQ` | RPM 센서 입력 |
| `BEEPER 1 <PIN>` (타이머 핀일 때) | `TIM_USE_BEEPER` | 보통 GPIO 이므로 target.c 에 넣지 않음 |
| `ESCSERIAL 1 <PIN>` | (별도 항목 만들지 않음) | target.h 의 `ESCSERIAL_TIMER_TX_PIN` 으로 처리 |
| 용도가 정해지지 않은 예비 타이머 핀 | `TIM_USE_ANY` | 꼭 필요할 때만 사용 |

> **소프트시리얼용 타이머 항목은 만들지 않는다.** Rotorflight 는 소프트시리얼을 사용하지 않는다. (§4.6)

> **원칙: `.config` 에 적힌 대로 그대로 변환한다.**
> `resource MOTOR n` → `TIM_USE_MOTOR`, `resource SERVO n` → `TIM_USE_SERVO`.
> 임의로 모터를 서보로(또는 그 반대로) 바꾸지 않는다.
>
> 출력 배치를 바꿔야 하는 경우(예: 원본이 멀티로터용이라 `MOTOR 1~8` 뿐인 보드를
> 헬기 배선에 맞추려는 경우)는 이 문서의 자동 변환 범위를 벗어난다.
> 타이머 채널 공유, DMA 스트림/채널 충돌, 출력 주파수 제약을 **직접 확인하고 수동으로 수정**해야 한다.
> 이 작업은 MCU 데이터시트와 `.config` 의 `dma` 섹션을 함께 봐야 하므로 별도 검토가 필요하다.

### 3.6 작성 순서와 주석

가독성을 위해 다음 순서로 묶어 쓰고, 각 줄 끝에 용도 주석을 단다.

1. PPM / 입력
2. MOTOR
3. SERVO
4. PWM
5. LED_STRIP
6. 기타(CAMERA_CONTROL 등)

```c
    DEF_TIM(TIM8,  CH1, PC6,  TIM_USE_MOTOR, 0, 1), // MOTOR1
```

### 3.7 개수 규칙

- **`DEF_TIM` 줄 수 = target.h 의 `USABLE_TIMER_CHANNEL_COUNT`** (반드시 일치)
- 개수가 다르면 링크 단계에서 배열 크기 불일치로 실패한다.

---

## 4. target.h 생성

보드 식별자, 핀, 버스, 센서, 기능 매크로를 정의한다.
아래 매크로 이름들은 모두 `src/main/pg/*.c` 와 드라이버가 실제로 참조하는 이름이다.
**표에 없는 이름을 임의로 만들면 조용히 무시되어 동작하지 않는다.**

### 4.1 보드 식별

| .config | target.h |
|---|---|
| `board_name AIKONF7` | `#define USBD_PRODUCT_STRING "AIKONF7"` |
| (직접 정함) | `#define TARGET_BOARD_IDENTIFIER "AIK7"` |

- `TARGET_BOARD_IDENTIFIER` 는 다른 타겟과 겹치지 않는 짧은 대문자 문자열(4~5자)이면 된다.
- `manufacturer_id` 는 레거시 타겟 빌드에서 사용하는 매크로가 없다. **변환하지 않고 버린다.**

### 4.2 `#define USE_*` 섹션

`.config` 상단의 `#define USE_...` 블록은 **그대로 target.h 로 옮긴다.**
단 다음 두 가지만 변환한다.

| .config | target.h |
|---|---|
| `#define USE_FLASH` | `#define USE_FLASHFS` (+ `#define USE_FLASH_xxx` 유지) |
| `#define USE_SDCARD` | `#define USE_SDCARD` 유지 + target.mk `FEATURES` 에 `SDCARD_SPI`/`SDCARD_SDIO` 추가 |

`USE_GYRO`, `USE_ACC`, `USE_BARO`, `USE_MAG`, `USE_MAX7456` 같은 상위 스위치도 **빠뜨리지 말고 그대로 넣는다.**
하위 드라이버 매크로만 넣고 상위 스위치를 빼면 센서가 컴파일에서 제외된다.

#### `#define USE_*` 블록이 아예 없는 경우 → 유니파이드 타겟 config

일부 `.config` 에는 `#define USE_*` 블록이 **하나도 없다.** (현재 439개 중 32개)
`grep -c 'define USE_' <config>` 결과가 `0` 이면 이 경우다.

```bash
grep -c 'define USE_' src/main/target/configs/RDMS-NEXUS_X.config   # → 0
```

**이것은 오류가 아니다.** 해당 보드는 **유니파이드 타겟(Unified Target) 펌웨어에 config 를 얹어 쓰는 방식**이라
config 가 센서 칩을 특정할 필요가 없다. 센서는 **런타임에 자동탐지**된다.
Rotorflight 네이티브 헬기 보드(`# Rotorflight / ...` 헤더)가 주로 여기에 해당한다.

이런 config 는 **칩 종류를 알 수 없으므로 §5.5 드라이버 매핑표를 적용할 수 없다.**
아래 두 가지 중 하나를 선택한다.

**방법 A — 유니파이드 타겟을 그대로 쓴다 (권장, 별도 파일 생성 불필요)**

`.config` 헤더의 MCU 이름이 그대로 타겟 이름이다.

```bash
make -j6 hex TARGET=STM32F7X2     # 헤더가 "# Rotorflight / STM32F7X2" 인 경우
```

사용 가능한 유니파이드 타겟: `STM32F405` `STM32F411` `STM32F745` `STM32F7X2` `STM32G47X` `STM32H743`
빌드한 펌웨어를 넣고 컨피규레이터에서 해당 `.config` 를 적용하면 끝이다.

**방법 B — 굳이 레거시 타겟을 만든다**

칩을 모르므로 **자동탐지가 가능하도록 센서 드라이버를 전부 넣어야 한다.**
`src/main/target/STM32_UNIFIED/target.h` 의 센서 `#define` 블록을 그대로 복사해 온다.
현재 그 파일이 담고 있는 칩은 다음과 같다.

| 분류 | 칩 |
|---|---|
| 자이로/가속도 (8) | MPU6000, MPU6500, ICM20689, ICM42605, ICM42688P, BMI088, BMI270, BMI323 |
| 기압계 (8) | BMP085, BMP280, BMP388, BMP581, DPS310, LPS, MS5611, QMP6988 |
| 지자기 (6) | HMC5883, QMC5883, LIS3MDL, AK8963, AK8975, MPU925X_AK8963 |
| 플래시 (6) | M25P16, W25M, W25M02G, W25M512, W25N01G, W25Q128FV |

`USE_GYRO_CLK`(외부 클럭, `resource GYRO_CLK` 가 있으면 필수) 도 함께 가져온다.
각 칩은 I2C/SPI 변형 매크로가 따로 있으므로 **블록 전체를 통째로** 옮기는 것이 안전하다.

target.mk 는 개별 파일을 나열하는 대신 와일드카드로 전부 포함시킨다.

```makefile
TARGET_SRC = \
    $(addprefix drivers/accgyro/,$(notdir $(wildcard $(SRC_DIR)/drivers/accgyro/*.c))) \
    $(ROOT)/lib/main/BoschSensortec/BMI270-Sensor-API/bmi270_maximum_fifo.c \
    $(addprefix drivers/barometer/,$(notdir $(wildcard $(SRC_DIR)/drivers/barometer/*.c))) \
    $(addprefix drivers/compass/,$(notdir $(wildcard $(SRC_DIR)/drivers/compass/*.c)))
```

이 방식은 §5.5 표 대신 **드라이버 일괄 포함**이므로 §5.6 의 개별 주의사항(BMI270 라이브러리 소스)도
위 `bmi270_maximum_fifo.c` 한 줄로 함께 해결된다.

**칩을 특정하고 싶다면** 실물 보드 CLI 에서 확인하는 방법이 가장 확실하다.

```
status        # 탐지된 자이로/기압계 이름이 그대로 출력된다
```

> **주의**: config 의 리소스만 보고 칩을 단정하지 말 것.
> 예를 들어 `resource GYRO_CLK`(→ ICM426xx 계열) 와 `resource ACC_CS`(→ BMI088 계열, 듀얼 CS)가
> 한 config 에 동시에 나타날 수 있다. 이는 두 칩을 다 쓴다는 뜻이 아니라
> **어느 리비전이 와도 자동탐지되도록 핀이 예약되어 있다**는 의미다.

#### 참고: 유니파이드 타겟 디렉토리 구조

`src/main/target/STM32_UNIFIED/` 는 특이한 구조라 알아두면 혼동이 없다.

```
STM32_UNIFIED/
├── STM32_UNIFIED.nomk   ← 0바이트. 이 이름으로는 빌드 금지 표시
├── STM32F405.mk         ← 0바이트
├── STM32F7X2.mk         ← 0바이트 (나머지 MCU도 동일)
├── target.c             ← 내용 없음 (타이머는 CLI 로 설정)
├── target.h             ← 모든 센서 #define 이 여기 집중
└── target.mk            ← MCU 이름으로 분기 + 드라이버 와일드카드
```

- `.mk` 가 **0바이트여도** `make/targets_list.mk` 규칙에 의해 ALT 타겟으로 등록된다.
  그래서 `make TARGET=STM32F7X2` 가 동작한다. 실제 설정은 `target.mk` 가
  `ifneq ($(findstring STM32F7X2,$(TARGET)),)` 로 분기해 처리한다.
- `.nomk` 파일은 `NOBUILD_TARGETS` 에 등록되어 `make TARGET=STM32_UNIFIED` 를 막는다.
  실제로 실행하면 다음과 같이 거부된다.
  ```
  The target specified, STM32_UNIFIED, cannot be built.
  Use one of the ALT targets: STM32F405 STM32F411 STM32F745 STM32F7X2 STM32G47X STM32H743.
  ```
- `target.c` 가 비어 있는 이유는 `USE_UNIFIED_TARGET` 때문이다.
  이 매크로가 정의되면 `drivers/timer.h:137` 에서 `timerHardware[]` **선언 자체가 사라진다.**
  타이머/DMA 매핑은 전부 **CLI 의 `resource` / `timer` / `dma` 명령으로 런타임 설정**되며,
  `.config` 의 `timer` / `dma` 섹션이 바로 그 명령들이다.

> **혼동 주의**: `USE_TIMER_MGMT` 는 `common_pre.h` 에서 **모든 타겟(F4/F7/G4/H7)에 켜져 있다.**
> 유니파이드 타겟만의 특징이 아니다. 레거시 타겟도 런타임 타이머 재할당을 지원한다.
> 둘의 차이는 **기본값의 출처**다.
> - 레거시: `pg/timerio.c` 의 `pgResetFn_timerIOConfig()` 가
>   `#if defined(USE_TIMER_MGMT) && !defined(USE_UNIFIED_TARGET)` 조건으로
>   **`target.c` 의 `timerHardware[]` 를 읽어 기본 매핑을 채운다.**
> - 유니파이드: 기본값 없음. config 를 적용하기 전에는 타이머 매핑이 비어 있다.
>
> 즉 레거시 타겟의 `target.c` 는 "**공장 기본 타이머 매핑**" 역할을 한다.
> 그래서 §3 의 `DEF_TIM` 작성이 중요하다.

### 4.3 resource → #define 변환표

| resource | target.h 매크로 |
|---|---|
| `LED 1/2/3 <PIN>` | `LED0_PIN` / `LED1_PIN` / `LED2_PIN` (번호가 1 작아짐) |
| `BEEPER 1 <PIN>` | `USE_BEEPER` + `BEEPER_PIN` |
| `SERIAL_TX n <PIN>` | `USE_UARTn` + `UARTn_TX_PIN` |
| `SERIAL_RX n <PIN>` | `USE_UARTn` + `UARTn_RX_PIN` |
| `INVERTER n <PIN>` | `INVERTER_PIN_UARTn` |
| `SPI_SCK n <PIN>` | `USE_SPI` + `USE_SPI_DEVICE_n` + `SPIn_SCK_PIN` |
| `SPI_MISO n <PIN>` (= `SPI_SDI`) | `SPIn_MISO_PIN` |
| `SPI_MOSI n <PIN>` (= `SPI_SDO`) | `SPIn_MOSI_PIN` |
| `I2C_SCL n <PIN>` | `USE_I2C` + `USE_I2C_DEVICE_n` + `I2Cn_SCL` (뒤에 `_PIN` 없음) |
| `I2C_SDA n <PIN>` | `I2Cn_SDA` (뒤에 `_PIN` 없음) |
| `GYRO_CS 1 <PIN>` | `GYRO_1_CS_PIN` |
| `GYRO_CS 2 <PIN>` | `GYRO_2_CS_PIN` |
| `GYRO_EXTI 1 <PIN>` | `GYRO_1_EXTI_PIN` |
| `GYRO_CLK 1 <PIN>` | `GYRO_1_CLKIN_PIN` |
| `ACC_CS 1 <PIN>` | `GYRO_1_ACC_CS_PIN` |
| `BARO_CS 1 <PIN>` | `BARO_CS_PIN` (+ `BARO_SPI_INSTANCE`) |
| `COMPASS_CS 1 <PIN>` | `MAG_CS_PIN` (+ `MAG_SPI_INSTANCE`) |
| `FLASH_CS 1 <PIN>` | `FLASH_CS_PIN` (+ `FLASH_SPI_INSTANCE`) |
| `OSD_CS 1 <PIN>` | **`MAX7456_SPI_CS_PIN`** (+ **`MAX7456_SPI_INSTANCE`**) |
| `SDCARD_CS 1 <PIN>` | `SDCARD_SPI_CS_PIN` (+ `SDCARD_SPI_INSTANCE`) |
| `SDCARD_DETECT 1 <PIN>` | `SDCARD_DETECT_PIN` |
| `ADC_BATT 1 <PIN>` | `USE_ADC` + `VBAT_ADC_PIN` |
| `ADC_CURR 1 <PIN>` | `CURRENT_METER_ADC_PIN` |
| `ADC_RSSI 1 <PIN>` | `RSSI_ADC_PIN` |
| `ADC_EXT 1 <PIN>` | `EXTERNAL1_ADC_PIN` |
| `PINIO n <PIN>` | `PINIOn_PIN` (`USE_PINIO` 는 공통 헤더가 자동 정의) |
| `USB_DETECT 1 <PIN>` | `USE_USB_DETECT` + `USB_DETECT_PIN` |
| `ESCSERIAL 1 <PIN>` | `USE_ESCSERIAL` + `ESCSERIAL_TIMER_TX_PIN` |
| `RX_SPI_*` | `RX_SPI_INSTANCE` / `RX_SPI_EXTI_PIN` / `RX_SPI_BIND_PIN` |
| `MOTOR` `SERVO` `PPM` `PWM` `LED_STRIP` `CAMERA_CONTROL` `FREQ` | target.h 아님 → **target.c 로** (§3.5) |
| 값이 `NONE` 인 모든 라인 | 변환하지 않음 |

`USE_VCP` 는 USB 를 쓰는 모든 보드에 넣는다(`.config` 에는 표기되지 않는다).

### 4.4 set → #define 변환표

| .config `set` | 변환 결과 |
|---|---|
| `gyro_1_spibus = 1` | `#define GYRO_1_SPI_INSTANCE SPI1` |
| `gyro_2_spibus = n` | `#define GYRO_2_SPI_INSTANCE SPIn` |
| `gyro_1_bustype = SPI` | (SPI 인스턴스 정의로 충족. 별도 매크로 없음) |
| `gyro_1_sensor_align = CW0` | `#define GYRO_1_ALIGN CW0_DEG` |
| `gyro_1_sensor_align = CW90FLIP` | `#define GYRO_1_ALIGN CW90_DEG_FLIP` |
| `baro_spi_device = 3` | `#define BARO_SPI_INSTANCE SPI3` |
| `baro_i2c_device = 1` | `#define BARO_I2C_INSTANCE I2CDEV_1` |
| `mag_i2c_device = 1` | `#define MAG_I2C_INSTANCE I2CDEV_1` |
| `max7456_spi_bus = 2` | `#define MAX7456_SPI_INSTANCE SPI2` |
| `flash_spi_bus = 3` | `#define FLASH_SPI_INSTANCE SPI3` |
| `sdcard_spi_bus = n` | `#define SDCARD_SPI_INSTANCE SPIn` |
| `adc_device = 1` | `#define ADC_INSTANCE ADC1` |
| `beeper_inversion = ON` | `#define BEEPER_INVERTED` |
| `beeper_od = OFF` | (`BEEPER_INVERTED` 가 open-drain 을 자동으로 false 로 만든다) |
| `dshot_burst = ON` | `#define ENABLE_DSHOT_DMAR DSHOT_DMAR_ON` |
| `current_meter = ADC` | `#define DEFAULT_CURRENT_METER_SOURCE CURRENT_METER_ADC` |
| `battery_meter = ADC` | `#define DEFAULT_VOLTAGE_METER_SOURCE VOLTAGE_METER_ADC` |
| `serialrx_provider = SBUS` | `#define SERIALRX_PROVIDER SERIALRX_SBUS` |
| `blackbox_device = SPIFLASH` | `USE_FLASHFS` + target.mk `FEATURES += ONBOARDFLASH` |
| `blackbox_device = SDCARD` | `USE_SDCARD` + target.mk `FEATURES += SDCARD_SPI`(또는 `SDCARD_SDIO`) |
| `system_hse_mhz = 8` | **target.h 아님** → target.mk `HSE_VALUE = 8000000` (§5.4) |
| `ibata_scale` `pinio_box` `motor_pwm_protocol` 등 | 런타임 설정. 변환하지 않음 |

정렬 값 변환:
`CW0`→`CW0_DEG`, `CW90`→`CW90_DEG`, `CW180`→`CW180_DEG`, `CW270`→`CW270_DEG`,
`CW0FLIP`→`CW0_DEG_FLIP`, `CW90FLIP`→`CW90_DEG_FLIP`, `CW180FLIP`→`CW180_DEG_FLIP`, `CW270FLIP`→`CW270_DEG_FLIP`

ADC DMA: `.config` 의 `dma ADC 1 0` → `#define ADC1_DMA_OPT 0`

### 4.5 feature → DEFAULT_FEATURES

`.config` 의 `feature XXX` 라인을 모아 하나로 만든다.

```c
#define DEFAULT_FEATURES        (FEATURE_OSD | FEATURE_TELEMETRY)
```

`.config` 에 `feature SOFTSERIAL` 이 있어도 **변환하지 않는다.**
Rotorflight 는 소프트시리얼을 사용하지 않으므로 `FEATURE_SOFTSERIAL` 을 넣지 않는다. (§4.6)

`feature RX_SERIAL` 은 `DEFAULT_FEATURES` 가 아니라 아래로 변환한다.

```c
#define DEFAULT_RX_FEATURE      FEATURE_RX_SERIAL
#define SERIALRX_PROVIDER       SERIALRX_SBUS       // set serialrx_provider 값
#define SERIALRX_UART           SERIAL_PORT_USART1  // 수신기가 연결된 UART
```

> `DEFAULT_RX_TYPE` / `RX_TYPE_SERIAL` 은 INAV 매크로다. Rotorflight 에서는 동작하지 않으니 쓰지 않는다.

### 4.6 시리얼 포트 개수 (소프트시리얼 사용 안 함)

> **Rotorflight 는 소프트시리얼을 사용하지 않는다.**
> 코드에 `USE_SOFTSERIAL1` / `USE_SOFTSERIAL2` 구현 자체는 남아 있지만 실사용하지 않으므로
> **타겟 파일에 소프트시리얼 관련 정의를 넣지 않는다.**
>
> 넣지 말아야 할 것: `USE_SOFTSERIAL1`, `USE_SOFTSERIAL2`,
> `SOFTSERIAL1_TX_PIN`, `SOFTSERIAL1_RX_PIN`, `SOFTSERIAL2_TX_PIN`, `SOFTSERIAL2_RX_PIN`,
> `FEATURE_SOFTSERIAL`, 그리고 소프트시리얼 전용 `TIM_USE_ANY` 타이머 항목.

따라서 포트 개수는 하드웨어 포트만 세면 된다.

```
SERIAL_PORT_COUNT = (USE_VCP 있으면 1) + USE_UARTn 개수
```

예: VCP + UART1~5 → `1 + 5 = 6`

```c
#define SERIAL_PORT_COUNT       6
```

**중요**: `SERIAL_PORT_COUNT` 는 `src/main/io/serial.c` 의 `serialPortIdentifiers` 배열에
실제로 생성되는 `#ifdef` entry 수와 **정확히 일치**해야 한다.
값이 작으면 포트가 누락되고, 크면 컴파일 에러(`excess elements in array initializer`)가 난다.

소프트시리얼을 정의하지 않으면 `SERIAL_PORT_SOFTSERIAL1/2` entry 가 생성되지 않으므로
계산에서도 반드시 제외해야 한다. (`.config` 에 소프트시리얼 관련 항목이 있어도 무시)

### 4.7 IO 포트 마스크

```c
#define TARGET_IO_PORTA         0xffff
#define TARGET_IO_PORTB         0xffff
#define TARGET_IO_PORTC         0xffff
#define TARGET_IO_PORTD         (BIT(2))   // PD2 하나만 쓸 때
```

- 해당 포트의 핀을 하나라도 쓰면 `0xffff`
- `PD2` 만 쓰는 F4/F7 보드는 관례적으로 `(BIT(2))`
- H7/G4 에서 PE/PF/PG 를 쓰면 `TARGET_IO_PORTE` 등을 추가한다.

### 4.8 타이머 개수와 사용 타이머

```c
#define USABLE_TIMER_CHANNEL_COUNT 11
#define USED_TIMERS             (TIM_N(2)|TIM_N(3)|TIM_N(4)|TIM_N(8)|TIM_N(11)|TIM_N(12))
```

- `USABLE_TIMER_CHANNEL_COUNT` = target.c 의 `DEF_TIM` 줄 수 (정확히 일치)
- `USED_TIMERS` = target.c 에 **실제로 등장한 TIMx 만** OR 연산

### 4.9 target.h 작성 순서 (권장)

```c
<GPL 헤더>

#pragma once

#define TARGET_BOARD_IDENTIFIER "XXXX"
#define USBD_PRODUCT_STRING  "BoardName"

// LED / BEEPER
// ENABLE_DSHOT_DMAR
// Gyro & ACC : SPI 버스 + CS + EXTI + ALIGN + USE_*
// Baro / Mag : 버스 + CS 또는 I2C + USE_*
// Flash / SDCARD
// OSD (MAX7456)
// UART / SERIAL_PORT_COUNT / RX   (소프트시리얼 없음)
// ADC
// DEFAULT_FEATURES / METER SOURCE
// PINIO / ESCSERIAL
// TARGET_IO_PORTx
// USABLE_TIMER_CHANNEL_COUNT / USED_TIMERS
```

---

## 5. target.mk 생성

MCU 그룹, 빌드 기능, 드라이버 소스를 선언하는 Makefile 조각이다.
이 파일이 있어야 해당 디렉토리가 유효 타겟으로 인식된다.

### 5.1 기본 형태

```makefile
<MCU그룹>_TARGETS  += $(TARGET)
FEATURES           += VCP ONBOARDFLASH

TARGET_SRC = \
            drivers/accgyro/accgyro_spi_mpu6000.c \
            drivers/barometer/barometer_bmp280.c \
            drivers/max7456.c
```

### 5.2 MCU 그룹 매핑

`.config` 의 `#mcu` 값으로 결정한다. (`make/targets.mk` 기준)

| #mcu | target.mk 첫 줄 |
|---|---|
| STM32F405 | `F405_TARGETS   += $(TARGET)` |
| STM32F411 | `F411_TARGETS   += $(TARGET)` |
| STM32F446 | `F446_TARGETS   += $(TARGET)` |
| STM32F7X2 | `F7X2RE_TARGETS += $(TARGET)` |
| STM32F745 | `F7X5XG_TARGETS += $(TARGET)` (용량에 따라 `F7X5XE_` / `F7X5XI_`) |
| STM32F765 | `F7X6XG_TARGETS += $(TARGET)` |
| STM32G47X | `G47X_TARGETS   += $(TARGET)` |
| STM32H743 | `H743xI_TARGETS += $(TARGET)` |
| STM32H750 | `H750xB_TARGETS += $(TARGET)` |
| STM32H723 | `H723xG_TARGETS += $(TARGET)` |
| STM32H725 | `H725xG_TARGETS += $(TARGET)` |
| STM32H730 | `H730xB_TARGETS += $(TARGET)` |
| STM32H7A3 | `H7A3xI_TARGETS += $(TARGET)` (QSPI 형은 `H7A3xIQ_`) |

그룹을 지정하지 않으면 빌드가 다음 에러로 중단된다.
`Target '<X>' has not specified a valid STM group ...`

### 5.3 FEATURES (유효 토큰만 사용)

`make/source.mk` 가 인식하는 토큰은 **아래 5개뿐**이다. 다른 단어를 넣으면 조용히 무시된다.

| 토큰 | 의미 / 추가되는 소스 |
|---|---|
| `VCP` | USB CDC(가상 시리얼). USB 를 쓰는 모든 보드에 필수 |
| `ONBOARDFLASH` | `drivers/flash*.c`, `io/flashfs.c` 자동 추가 (SPI/QSPI 플래시) |
| `SDCARD_SPI` | SPI SD카드 드라이버 + FAT |
| `SDCARD_SDIO` | SDIO SD카드 드라이버 + FAT |
| `MSC` | USB 매스스토리지 |

> `TELEMETRY`, `OSD`, `RX_SERIAL` 등은 **FEATURES 토큰이 아니다.**
> 텔레메트리/OSD 는 `common_pre.h` 가 플래시 용량에 따라 자동 활성화한다.

판정 기준
- USB 사용 → `VCP`
- `.config` 에 `#define USE_FLASH` 또는 `set blackbox_device = SPIFLASH` → `ONBOARDFLASH`
- `#define USE_SDCARD` + `set sdcard_mode = SPI` → `SDCARD_SPI`
- `#define USE_SDCARD` + `set sdcard_mode = SDIO` → `SDCARD_SDIO`

### 5.4 HSE_VALUE (외부 크리스털)

`set system_hse_mhz = 8` 은 **target.h 가 아니라 target.mk** 에서 처리한다.

```makefile
HSE_VALUE    = 8000000
```

- 최상위 `Makefile` 의 기본값이 `8000000` 이므로 8MHz 면 생략해도 된다.
- 25MHz 등 비표준 크리스털이면 반드시 `HSE_VALUE = 25000000` 을 넣는다.
- (`SYSTEM_HSE_MHZ` 라는 매크로는 현재 코드에서 사용되지 않는다. 쓰지 말 것.)

### 5.5 USE_* → 드라이버 소스 매핑표

`TARGET_SRC` 에는 `.config` 의 `#define USE_*` 에 대응하는 **실존 파일만** 적는다.
아래는 `src/main/drivers/` 에 실제로 존재하는 파일 기준이다.

**자이로/가속도** (`drivers/accgyro/`)

| USE_* | 소스 파일 |
|---|---|
| `USE_GYRO_SPI_MPU6000` / `USE_ACC_SPI_MPU6000` | `accgyro_spi_mpu6000.c` |
| `USE_GYRO_SPI_MPU6500` / `USE_ACC_SPI_MPU6500` | `accgyro_spi_mpu6500.c` + `accgyro_mpu6500.c` |
| `USE_GYRO_SPI_MPU9250` / `USE_ACC_SPI_MPU9250` | `accgyro_spi_mpu9250.c` |
| `USE_GYRO_MPU6050` / `USE_ACC_MPU6050` | `accgyro_mpu6050.c` |
| `USE_GYRO_SPI_ICM20689` / `USE_ACC_SPI_ICM20689` | `accgyro_spi_icm20689.c` |
| `USE_GYRO_SPI_ICM20649` | `accgyro_spi_icm20649.c` |
| `USE_GYRO_SPI_ICM42605` / `USE_ACC_SPI_ICM42605` | **`accgyro_spi_icm426xx.c`** |
| `USE_GYRO_SPI_ICM42688P` / `USE_ACC_SPI_ICM42688P` | **`accgyro_spi_icm426xx.c`** (42605와 동일 파일) |
| `USE_ACCGYRO_BMI270` | **`accgyro_spi_bmi270.c`** + 설정파일 소스 (**주의: §5.6**) |
| `USE_ACCGYRO_BMI160` | `accgyro_spi_bmi160.c` |
| `USE_ACCGYRO_SPI_BMI088` | `accgyro_spi_bmi088.c` |
| `USE_ACCGYRO_SPI_BMI323` | `accgyro_spi_bmi323.c` |
| `USE_ACCGYRO_LSM6DSO` | `accgyro_spi_lsm6dso.c` + `accgyro_spi_lsm6dso_init.c` |
| `USE_GYRO_L3GD20` | `accgyro_spi_l3gd20.c` |

> `USE_GYRO_SPI_ICM20602` 는 별도 파일이 없다. MPU6500 계열 드라이버(`accgyro_spi_mpu6500.c`)로 동작한다.

**기압계** (`drivers/barometer/`)

| USE_* | 소스 파일 |
|---|---|
| `USE_BARO_BMP085` | `barometer_bmp085.c` |
| `USE_BARO_BMP280` / `USE_BARO_SPI_BMP280` | `barometer_bmp280.c` |
| `USE_BARO_BMP388` / `USE_BARO_SPI_BMP388` | `barometer_bmp388.c` |
| `USE_BARO_BMP581` | `barometer_bmp581.c` |
| `USE_BARO_DPS310` / `USE_BARO_SPI_DPS310` | `barometer_dps310.c` (**주의: §5.6**) |
| `USE_BARO_MS5611` / `USE_BARO_SPI_MS5611` | `barometer_ms5611.c` |
| `USE_BARO_QMP6988` | `barometer_qmp6988.c` |
| `USE_BARO_LPS` / `USE_BARO_SPI_LPS` | `barometer_lps.c` |

**지자기** (`drivers/compass/`)

| USE_* | 소스 파일 |
|---|---|
| `USE_MAG_HMC5883` | `compass_hmc5883l.c` |
| `USE_MAG_QMC5883` | `compass_qmc5883l.c` |
| `USE_MAG_AK8975` | `compass_ak8975.c` |
| `USE_MAG_AK8963` / `USE_MAG_SPI_AK8963` | `compass_ak8963.c` |
| `USE_MAG_LIS3MDL` | `compass_lis3mdl.c` |
| `USE_MAG_MPU925X_AK8963` | `compass_mpu925x_ak8963.c` |

**기타** (`drivers/`)

| USE_* | 소스 파일 |
|---|---|
| `USE_MAX7456` | `max7456.c` |
| `USE_FLASH_M25P16` | `flash_m25p16.c` (ONBOARDFLASH 사용 시 **생략**) |
| `USE_FLASH_W25Q128FV` | `flash_w25q128fv.c` (〃) |
| `USE_FLASH_W25N01G` | `flash_w25n.c` (〃) |
| `USE_FLASH_W25M512` | `flash_w25m.c` (〃) |

> **중복 주의**: `FEATURES += ONBOARDFLASH` 를 넣으면 `flash*.c` 와 `io/flashfs.c` 가
> `make/source.mk` 에서 자동으로 추가된다. `TARGET_SRC` 에 다시 적지 않는다.
> 마찬가지로 SD카드 소스도 `SDCARD_SPI`/`SDCARD_SDIO` 로 자동 추가된다.

### 5.6 특수 케이스 (링크 에러의 단골 원인)

다음 두 가지는 표대로만 하면 **컴파일은 되지만 링크에서 undefined reference 로 실패**한다.
실제 빌드로 확인된 항목이다.

**(1) BMI270 — 라이브러리 설정파일 소스 추가 필요**

`accgyro_spi_bmi270.c` 는 초기화 설정 배열 `bmi270_maximum_fifo_config_file` 을 외부에서 가져온다.
이 배열은 `lib/` 아래에 있으므로 `TARGET_SRC` 에 **절대 경로로** 추가한다.

```makefile
TARGET_SRC = \
            drivers/accgyro/accgyro_spi_bmi270.c \
            $(ROOT)/lib/main/BoschSensortec/BMI270-Sensor-API/bmi270_maximum_fifo.c \
            ...
```

빠뜨리면: `undefined reference to 'bmi270_maximum_fifo_config_file'`

**(2) DPS310 — SPI 전용 매크로만으로는 드라이버가 컴파일되지 않음**

`barometer_dps310.c` 의 컴파일 조건은 `USE_BARO && USE_BARO_DPS310` 뿐이다.
`.config` 에 `USE_BARO_SPI_DPS310` 만 있어도 target.h 에는 **둘 다** 넣어야 한다.

```c
#define USE_BARO
#define USE_BARO_DPS310        // 필수 (파일 컴파일 조건)
#define USE_BARO_SPI_DPS310    // SPI 연결일 때 추가
```

빠뜨리면: `undefined reference to 'baroDPS310Detect'`

**드라이버 파일별 컴파일 조건 (SPI 연결 시 함께 정의해야 하는 매크로)**

| 드라이버 | 컴파일 조건 | SPI 사용 시 target.h 에 필요한 정의 |
|---|---|---|
| `barometer_bmp280.c` | `USE_BARO_BMP280` **또는** `USE_BARO_SPI_BMP280` | `USE_BARO_SPI_BMP280` 만으로 충분 |
| `barometer_bmp388.c` | `USE_BARO_BMP388` **또는** `USE_BARO_SPI_BMP388` | SPI 매크로만으로 충분 |
| `barometer_bmp581.c` | `USE_BARO_BMP581` **또는** `USE_BARO_SPI_BMP581` | SPI 매크로만으로 충분 |
| `barometer_ms5611.c` | `USE_BARO_MS5611` **또는** `USE_BARO_SPI_MS5611` | SPI 매크로만으로 충분 |
| `barometer_qmp6988.c` | `USE_BARO_QMP6988` **또는** `USE_BARO_SPI_QMP6988` | SPI 매크로만으로 충분 |
| `barometer_dps310.c` | **`USE_BARO_DPS310` 만** | `USE_BARO_DPS310` + `USE_BARO_SPI_DPS310` |
| `barometer_lps.c` | **`USE_BARO_SPI_LPS` 만** | `USE_BARO_SPI_LPS` |
| `compass_ak8963.c` | `USE_MAG_AK8963` 또는 `USE_MAG_SPI_AK8963` | SPI 매크로만으로 충분 |
| `compass_hmc5883l.c` | `USE_MAG_HMC5883` 또는 `USE_MAG_SPI_HMC5883` | SPI 매크로만으로 충분 |

> 확신이 서지 않으면 해당 드라이버 `.c` 의 첫 `#if` 줄을 직접 확인한다.
> `head -60 src/main/drivers/barometer/<파일>.c | grep '#if'`

### 5.7 대체(ALT) 타겟

같은 보드의 변형을 만들려면 같은 디렉토리에 `<ALT이름>.mk` 를 추가한다.
빌드 시 `target.mk` → `<ALT이름>.mk` 순으로 include 된다.
단일 타겟만 만들 때는 필요 없다.

- `<ALT이름>.mk` 는 **0바이트여도 된다.** 파일이 존재하기만 하면
  `make/targets_list.mk` 가 그 파일명을 타겟 이름으로 등록한다.
  이 경우 실제 설정은 `target.mk` 안에서 `$(TARGET)` 값으로 분기해 처리한다.
  `STM32_UNIFIED` 가 이 방식을 쓴다. (§4.2 참고)
- 반대로 특정 이름으로 빌드를 **막고 싶으면** `<이름>.nomk` 빈 파일을 둔다.
  `NOBUILD_TARGETS` 에 등록되어 빌드 시 에러로 거부된다.

---

## 6. 완전 예시 — `AIKO-AIKONF7.config` → 타겟 `AIKONF7`

### 6.1 입력 config

`src/main/target/configs/AIKO-AIKONF7.config`
(아래는 가독성을 위해 같은 종류의 `resource` / `dma` 라인을 한 줄에 묶어 표시한 것이다.
실제 파일에서는 각각 한 줄씩이고, `timer` 라인의 `# pin ...` 주석도 다음 줄에 따로 있다.)

```ini
# Betaflight / STM32F7X2 (S7X2) 4.0.6 ...
#mcu STM32F7X2

#define USE_GYRO
#define USE_GYRO_SPI_MPU6000
#define USE_ACC
#define USE_ACC_SPI_MPU6000
#define USE_ACCGYRO_BMI270
#define USE_GYRO_SPI_ICM42688P
#define USE_ACC_SPI_ICM42688P
#define USE_BARO
#define USE_BARO_SPI_BMP280
#define USE_BARO_SPI_DPS310
#define USE_FLASH
#define USE_FLASH_M25P16
#define USE_MAX7456

board_name AIKONF7
manufacturer_id AIKO

# resources
resource BEEPER 1 C15
resource MOTOR 1 C06        resource MOTOR 5 B06
resource MOTOR 2 C07        resource MOTOR 6 B08
resource MOTOR 3 C08        resource MOTOR 7 B07
resource MOTOR 4 C09        resource MOTOR 8 B01
resource PPM 1 B09
resource LED_STRIP 1 A15
resource SERIAL_TX 1 A09    resource SERIAL_RX 1 A10
resource SERIAL_TX 2 A02    resource SERIAL_RX 2 A03
resource SERIAL_TX 3 C10    resource SERIAL_RX 3 C11
resource SERIAL_TX 4 A00    resource SERIAL_RX 4 A01
resource SERIAL_TX 5 C12    resource SERIAL_RX 5 D02
resource I2C_SCL 2 B10      resource I2C_SDA 2 B11
resource LED 1 C13
resource SPI_SCK 1 A05      resource SPI_MISO 1 A06     resource SPI_MOSI 1 A07
resource SPI_SCK 2 B13      resource SPI_MISO 2 C02     resource SPI_MOSI 2 B15
resource SPI_SCK 3 B03      resource SPI_MISO 3 B04     resource SPI_MOSI 3 B05
resource CAMERA_CONTROL 1 B14
resource ADC_BATT 1 C00     resource ADC_RSSI 1 C03     resource ADC_CURR 1 C01
resource BARO_CS 1 B02
resource FLASH_CS 1 B00
resource OSD_CS 1 B12
resource GYRO_EXTI 1 C04
resource GYRO_CS 1 A04
resource PINIO 1 C14

# timer
timer C06 AF3   # pin C06: TIM8 CH1 (AF3)
timer C07 AF3   # pin C07: TIM8 CH2 (AF3)
timer C08 AF3   # pin C08: TIM8 CH3 (AF3)
timer C09 AF3   # pin C09: TIM8 CH4 (AF3)
timer B06 AF2   # pin B06: TIM4 CH1 (AF2)
timer B08 AF2   # pin B08: TIM4 CH3 (AF2)
timer B07 AF2   # pin B07: TIM4 CH2 (AF2)
timer B01 AF2   # pin B01: TIM3 CH4 (AF2)
timer B09 AF3   # pin B09: TIM11 CH1 (AF3)
timer A15 AF1   # pin A15: TIM2 CH1 (AF1)
timer B14 AF9   # pin B14: TIM12 CH1 (AF9)

# dma
dma ADC 1 0
dma pin C06 1   dma pin C07 1   dma pin C08 1   dma pin C09 0
dma pin B06 0   dma pin B08 0   dma pin B07 0   dma pin B01 0
dma pin A15 0

# feature
feature RX_SERIAL
feature TELEMETRY
feature OSD

# serial
serial 0 64 115200 57600 0 115200      # 포트 0(UART1) 기능 64 = SERIAL_RX

# master
set baro_spi_device = 3
set blackbox_device = SPIFLASH
set dshot_burst = ON
set current_meter = ADC
set battery_meter = ADC
set beeper_inversion = ON
set beeper_od = OFF
set max7456_spi_bus = 2
set flash_spi_bus = 3
set gyro_1_bustype = SPI
set gyro_1_spibus = 1
set gyro_1_sensor_align = CW0
set pinio_box = 40,0,0,0
```

### 6.2 분석 결과

| 항목 | 결론 |
|---|---|
| 타겟 이름 | `AIKONF7` → `src/main/target/AIKONF7/` |
| MCU | STM32F7X2 → `F7X2RE_TARGETS`, `DEF_TIM` **6인자** |
| SPI1 | 자이로 (CS PA4, EXTI PC4) |
| SPI2 | MAX7456 OSD (CS PB12) — `max7456_spi_bus = 2` |
| SPI3 | 기압계(CS PB2) + 플래시(CS PB0) — `baro_spi_device = 3`, `flash_spi_bus = 3` |
| UART | 1~5 (5개), 소프트시리얼 미사용 → `SERIAL_PORT_COUNT = VCP 1 + UART 5 = 6` |
| 타이머 채널 | 11개 → `USABLE_TIMER_CHANNEL_COUNT 11` |
| 사용 타이머 | TIM2, TIM3, TIM4, TIM8, TIM11, TIM12 |
| 사용 포트 | A, B, C 전체 + PD2 |
| FEATURES | `VCP`(USB) + `ONBOARDFLASH`(SPIFLASH 블랙박스) |
| HSE | `system_hse_mhz` 없음 → 기본 8MHz, target.mk 기재 불필요 |

### 6.3 target.mk

```makefile
F7X2RE_TARGETS  += $(TARGET)
FEATURES        += VCP ONBOARDFLASH

TARGET_SRC = \
            drivers/accgyro/accgyro_spi_mpu6000.c \
            drivers/accgyro/accgyro_spi_icm426xx.c \
            drivers/accgyro/accgyro_spi_bmi270.c \
            $(ROOT)/lib/main/BoschSensortec/BMI270-Sensor-API/bmi270_maximum_fifo.c \
            drivers/barometer/barometer_bmp280.c \
            drivers/barometer/barometer_dps310.c \
            drivers/max7456.c
```

- `USE_FLASH_M25P16` 은 `ONBOARDFLASH` 가 자동 추가하므로 `TARGET_SRC` 에 적지 않았다.
- BMI270 설정파일 소스는 §5.6 (1) 규칙에 따라 절대 경로로 추가했다.

### 6.4 target.h

```c
/*
 * This file is part of Cleanflight and Betaflight.
 * ... (GPL 헤더 전문, §2.2)
 */

#pragma once

#define TARGET_BOARD_IDENTIFIER "AIK7"
#define USBD_PRODUCT_STRING  "AIKONF7"

#define LED0_PIN                PC13

#define USE_BEEPER
#define BEEPER_PIN              PC15
#define BEEPER_INVERTED

#define ENABLE_DSHOT_DMAR       DSHOT_DMAR_ON

// *************** Gyro & ACC **********************
#define USE_SPI
#define USE_SPI_DEVICE_1
#define SPI1_SCK_PIN            PA5
#define SPI1_MISO_PIN           PA6
#define SPI1_MOSI_PIN           PA7

#define GYRO_1_CS_PIN           PA4
#define GYRO_1_SPI_INSTANCE     SPI1
#define GYRO_1_EXTI_PIN         PC4
#define GYRO_1_ALIGN            CW0_DEG

#define USE_GYRO
#define USE_GYRO_SPI_MPU6000
#define USE_GYRO_SPI_ICM42688P
#define USE_ACCGYRO_BMI270

#define USE_ACC
#define USE_ACC_SPI_MPU6000
#define USE_ACC_SPI_ICM42688P

// *************** OSD (SPI2) **********************
#define USE_SPI_DEVICE_2
#define SPI2_SCK_PIN            PB13
#define SPI2_MISO_PIN           PC2
#define SPI2_MOSI_PIN           PB15

#define USE_MAX7456
#define MAX7456_SPI_CS_PIN      PB12
#define MAX7456_SPI_INSTANCE    SPI2

// *************** Baro & Flash (SPI3) *************
#define USE_SPI_DEVICE_3
#define SPI3_SCK_PIN            PB3
#define SPI3_MISO_PIN           PB4
#define SPI3_MOSI_PIN           PB5

#define USE_BARO
#define USE_BARO_SPI_BMP280
#define USE_BARO_DPS310         // §5.6 (2) - 없으면 링크 에러
#define USE_BARO_SPI_DPS310
#define BARO_CS_PIN             PB2
#define BARO_SPI_INSTANCE       SPI3

#define USE_FLASHFS
#define USE_FLASH_M25P16
#define FLASH_CS_PIN            PB0
#define FLASH_SPI_INSTANCE      SPI3

// *************** I2C *****************************
#define USE_I2C
#define USE_I2C_DEVICE_2
#define I2C2_SCL                PB10
#define I2C2_SDA                PB11

// *************** UART ****************************
#define USE_VCP

#define USE_UART1
#define UART1_TX_PIN            PA9
#define UART1_RX_PIN            PA10

#define USE_UART2
#define UART2_TX_PIN            PA2
#define UART2_RX_PIN            PA3

#define USE_UART3
#define UART3_TX_PIN            PC10
#define UART3_RX_PIN            PC11

#define USE_UART4
#define UART4_TX_PIN            PA0
#define UART4_RX_PIN            PA1

#define USE_UART5
#define UART5_TX_PIN            PC12
#define UART5_RX_PIN            PD2

#define SERIAL_PORT_COUNT       6       // VCP + UART1~5

#define DEFAULT_RX_FEATURE      FEATURE_RX_SERIAL
#define SERIALRX_UART           SERIAL_PORT_USART1

// *************** ADC *****************************
#define USE_ADC
#define ADC_INSTANCE            ADC1
#define ADC1_DMA_OPT            0

#define VBAT_ADC_PIN            PC0
#define CURRENT_METER_ADC_PIN   PC1
#define RSSI_ADC_PIN            PC3

// *************** others **************************
#define DEFAULT_FEATURES        (FEATURE_OSD | FEATURE_TELEMETRY)
#define DEFAULT_VOLTAGE_METER_SOURCE    VOLTAGE_METER_ADC
#define DEFAULT_CURRENT_METER_SOURCE    CURRENT_METER_ADC

#define PINIO1_PIN              PC14

#define TARGET_IO_PORTA         0xffff
#define TARGET_IO_PORTB         0xffff
#define TARGET_IO_PORTC         0xffff
#define TARGET_IO_PORTD         (BIT(2))

#define USABLE_TIMER_CHANNEL_COUNT 11
#define USED_TIMERS             (TIM_N(2)|TIM_N(3)|TIM_N(4)|TIM_N(8)|TIM_N(11)|TIM_N(12))
```

### 6.5 target.c

```c
/*
 * This file is part of Cleanflight and Betaflight.
 * ... (GPL 헤더 전문, §2.2)
 */

#include <stdint.h>

#include "platform.h"
#include "drivers/io.h"

#include "drivers/dma.h"
#include "drivers/timer.h"
#include "drivers/timer_def.h"

const timerHardware_t timerHardware[USABLE_TIMER_CHANNEL_COUNT] = {
    DEF_TIM(TIM11, CH1, PB9,  TIM_USE_PPM,            0, 0), // PPM

    DEF_TIM(TIM8,  CH1, PC6,  TIM_USE_MOTOR,          0, 1), // MOTOR1  dma pin C06 1
    DEF_TIM(TIM8,  CH2, PC7,  TIM_USE_MOTOR,          0, 1), // MOTOR2  dma pin C07 1
    DEF_TIM(TIM8,  CH3, PC8,  TIM_USE_MOTOR,          0, 1), // MOTOR3  dma pin C08 1
    DEF_TIM(TIM8,  CH4, PC9,  TIM_USE_MOTOR,          0, 0), // MOTOR4  dma pin C09 0
    DEF_TIM(TIM4,  CH1, PB6,  TIM_USE_MOTOR,          0, 0), // MOTOR5
    DEF_TIM(TIM4,  CH3, PB8,  TIM_USE_MOTOR,          0, 0), // MOTOR6
    DEF_TIM(TIM4,  CH2, PB7,  TIM_USE_MOTOR,          0, 0), // MOTOR7
    DEF_TIM(TIM3,  CH4, PB1,  TIM_USE_MOTOR,          0, 0), // MOTOR8

    DEF_TIM(TIM2,  CH1, PA15, TIM_USE_LED,            0, 0), // LED_STRIP
    DEF_TIM(TIM12, CH1, PB14, TIM_USE_CAMERA_CONTROL, 0, 0), // CAMERA_CONTROL
};
```

> 위 결과는 `.config` 의 `resource` / `timer` / `dma` 를 그대로 옮긴 것이다.
> 출력 배치를 다르게 가져가야 한다면 타이머 채널과 DMA 할당을 직접 확인한 뒤 수동으로 수정한다. (§3.5)

---

## 7. 빌드 검증

### 7.1 빌드 명령

```bash
cd /home/betaflight/rotorflight

# 클린 + 빌드 + HEX 생성
make clean TARGET=AIKONF7 && make -j4 hex TARGET=AIKONF7

# 결과물
# obj/rotorflight_<버전>_AIKONF7.hex
```

타겟 목록 확인:

```bash
make targets          # VALID_TARGETS 출력. 새 디렉토리가 목록에 보여야 한다
```

성공 시 마지막 출력:

```
   text    data     bss     dec     hex filename
 452724   14180  102804  569708   8b16c ./obj/main/rotorflight_AIKONF7.elf
Creating HEX ./obj/rotorflight_4.6.0_AIKONF7.hex
```

> §6 의 예시는 이 문서의 규칙만으로 실제 생성하여 위와 같이 빌드 성공을 확인한 결과다.

### 7.2 생성 후 체크리스트

- [ ] 디렉토리 이름 = 타겟 이름 = `make TARGET=` 값
- [ ] `target.c` / `target.h` / `target.mk` 3개 모두 존재
- [ ] `target.mk` 첫 줄에 올바른 `<MCU그룹>_TARGETS += $(TARGET)`
- [ ] `FEATURES` 에 유효 토큰만 사용 (`VCP ONBOARDFLASH SDCARD_SPI SDCARD_SDIO MSC`)
- [ ] `TARGET_SRC` 의 모든 경로가 실제 파일인지 확인
       → `ls src/main/drivers/accgyro/<파일>` 로 직접 확인
- [ ] §5.6 특수 케이스(BMI270 라이브러리 소스, DPS310 매크로) 해당 여부 확인
- [ ] `DEF_TIM` 줄 수 == `USABLE_TIMER_CHANNEL_COUNT`
- [ ] `USED_TIMERS` 에 target.c 에 등장한 TIMx 가 전부 있고, 없는 것은 빠져 있음
- [ ] `DEF_TIM` 인자 수가 MCU에 맞음 (F4/F7=6, G4/H7=7)
- [ ] 모든 핀이 `Pxn` 형식 (`C06`, `D02` 같은 config 표기가 남아 있으면 컴파일 에러)
- [ ] `SERIAL_PORT_COUNT` = VCP + UART 합계 (소프트시리얼 제외)
- [ ] `USE_SOFTSERIALn` / `SOFTSERIALn_*_PIN` / `FEATURE_SOFTSERIAL` 이 들어가 있지 않음
- [ ] `USE_GYRO` / `USE_ACC` / `USE_BARO` 등 상위 스위치 포함
- [ ] (유니파이드 config 인 경우) §4.2 방법 A/B 중 어느 쪽인지 확인했고,
      B 라면 센서 드라이버가 전부 포함되어 자동탐지가 가능한 상태인가
- [ ] SPI 인스턴스 배정이 `.config` 의 `*_spi_bus` / `*_spi_device` 값과 일치
- [ ] 사용하는 GPIO 포트가 `TARGET_IO_PORTx` 에 모두 열려 있음

### 7.3 자주 나는 에러와 원인

| 증상 | 원인 |
|---|---|
| `Target 'X' is not valid, must be one of ...` | 디렉토리에 `target.mk` 가 없거나 이름 불일치 |
| `Target 'X' has not specified a valid STM group` | `target.mk` 의 `<MCU>_TARGETS += $(TARGET)` 누락/오타 |
| `No rule to make target 'drivers/...c'` | `TARGET_SRC` 에 존재하지 않는 드라이버 파일명 |
| `timerHardware` 배열 크기 불일치 | `DEF_TIM` 줄 수 ≠ `USABLE_TIMER_CHANNEL_COUNT` |
| `undefined reference to 'bmi270_maximum_fifo_config_file'` | BMI270 라이브러리 소스 누락 (§5.6-1) |
| `undefined reference to 'baroDPS310Detect'` | `USE_BARO_DPS310` 누락 (§5.6-2) |
| `'C06' undeclared` 류 | 핀 이름을 `PC6` 로 변환하지 않음 |
| `DEF_TIM` 인자 개수 에러 | G4/H7 인데 6인자로 작성 (또는 그 반대) |
| 빌드는 되는데 센서 인식 안 됨 | `USE_GYRO`/`USE_ACC` 등 상위 스위치 누락, CS/버스 매크로 오타 |
| `excess elements in array initializer` (serial.c) | `SERIAL_PORT_COUNT` 가 `serialPortIdentifiers` 의 실제 `#ifdef` entry 수보다 큼. 소프트시리얼을 쓰지 않으므로 `VCP + UART` 개수로 다시 계산 (§4.6) |

---

## 8. 주의사항

1. **매크로 이름을 추측하지 말 것.** 이 문서의 표에 있는 이름만 유효하다.
   확신이 없으면 `grep -rn "<매크로>" src/main/pg src/main/drivers` 로 실제 참조 여부를 확인한다.
2. **INAV 매크로 금지.** 다음은 Rotorflight 코드가 참조하지 않으므로 쓰지 않는다.
   `DEFAULT_RX_TYPE`, `RX_TYPE_SERIAL`, `MAX_PWM_OUTPUT_PORTS`,
   `ADC_CHANNEL_n_PIN`, `VBAT_ADC_CHANNEL`, `CURRENT_METER_ADC_CHANNEL`,
   `BUS_SPI1` 형식의 `*_SPI_BUS`, `ICM42605_CS_PIN`, `SYSTEM_HSE_MHZ`
3. **`.config` 의 `NONE` 리소스는 전부 무시**한다.
   마찬가지로 **소프트시리얼 관련 항목도 전부 무시**한다.
   Rotorflight 는 소프트시리얼을 사용하지 않으므로 `USE_SOFTSERIALn`, `SOFTSERIALn_TX/RX_PIN`,
   `FEATURE_SOFTSERIAL`, 소프트시리얼용 타이머 항목을 타겟 파일에 넣지 않는다. (§4.6)
4. **출력(모터/서보) 배치는 `.config` 대로 변환만 한다.**
   배치를 바꾸는 작업은 타이머 채널 공유와 DMA 할당을 직접 확인해야 하므로
   이 문서의 자동 변환 범위 밖이다. 필요하면 사용자가 직접 검토·수정한다 (§3.5).
5. `common_pre.h` 가 플래시 용량에 따라 `USE_LED_STRIP`, `USE_CAMERA_CONTROL`,
   `USE_PINIO`, `USE_TELEMETRY`, `USE_SERVOS` 등을 자동 정의한다.
   target.h 에서 중복 정의할 필요는 없다(해도 무해).
6. 기존 타겟 디렉토리를 복사해서 시작하지 말 것. 오래된 타겟에는
   위 2번의 미사용/무효 매크로가 남아 있어 그대로 따라 하면 동작하지 않는 설정이 생긴다.
   단 **§4.2 방법 B**(유니파이드 config 로 레거시 타겟 만들기)에서
   `STM32_UNIFIED/target.h` 의 센서 `#define` 블록을 가져오는 것은 예외로 허용한다.
   이 파일은 현행 유지되는 기준 파일이다.
7. **`.config` 에 `#define USE_*` 가 없으면 칩을 추측해서 만들지 말 것.**
   리소스 핀(`GYRO_CLK`, `ACC_CS` 등)은 여러 칩 리비전을 위해 예약된 것일 수 있다.
   §4.2 의 분기 절차를 따르고, 확실히 하려면 실물 CLI `status` 로 확인한다.
