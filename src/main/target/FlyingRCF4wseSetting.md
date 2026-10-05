### 입력 자료 및 매핑 결과

`configs/FlyingRCF4wse.md`의 매핑표 + 실제 CLI dump를 기준으로, 동일 제조사 참고 자료인 `FlyingRCF4mini.config`와 기압계 참고용 `MATEKF405TE`/`MATEK411TE`를 활용해 아래와 같이 정리했습니다.

| 기능               | 배선                                                                           |
| ------------------ | ------------------------------------------------------------------------------ |
| MOTOR1 (메인)      | PC9, TIM8_CH4, DShot 가능                                                      |
| MOTOR2 (테일 모터) | PC8, TIM8_CH3, DShot 가능                                                      |
| SERVO1 (테일 서보) | PB10, TIM2_CH3                                                                 |
| SERVO2~4           | PB11 (TIM2_CH4), PA8 (TIM1_CH1), PB15 (TIM1_CH3N)                              |
| PPM/RX             | PA3 (USART2 SBUS 패드, `SERIALRX_UART=USART2`)                                 |
| LED_STRIP          | **PB1** (TIM3_CH4, WS2812)                                                     |
| 자이로/ACC         | ICM42688P, SPI1, CS=PC14, EXTI=PC15, align CW270FLIP                           |
| 기압계             | SPL06-001 (I2C1, 0x76) → `USE_BARO_DPS310` (SPL06 호환, `MATEK411TE` 방식)     |
| SD카드 / 플래시    | SPI2 (SD CS=PC1, Flash CS=PC13), `FEATURES += VCP ONBOARDFLASH SDCARD_SPI MSC` |
| ADC                | VBAT=PC4, CURR=PC5, RSSI=PB0, EXT=PC0 (스케일 210/150)                         |

### 중요한 수정 사항 (2건)

1. **기압계 미인식 오류 수정** — dump에는 `LED_STRIP 1 B07`로 되어 있어 I2C1 SDA(PB7)와 충돌하고 있었습니다. ArduPilot 매핑표의 LED pad는 `TIM3_CH4 = PB1`이고 dump의 타이머 목록에도 `timer B01: TIM3 CH4`가 존재하므로, **LED_STRIP = PB1, I2C1_SDA = PB7**로 복원해 온보드 SPL06 기압계가 I2C1에서 인식되도록 했습니다. (동일 계열인 `FlyingRCF4mini.config`도 PB1/PB7 조합입니다)
2. **MOTOR2(PC8) 추가** — dump에는 `MOTOR 2 NONE`으로 되어 있으나, md 노트("S2는 필요에 따라 모터로 할당", 테일 모터 사용 시)에 따라 타일 모터용으로 포함했습니다. 사용하지 않으면 CLI에서 비활성화하면 됩니다.

### 참고 사항

- dump의 `current_meter/battery_meter = NONE`과 달리, `FlyingRCF4mini.config` 및 스케일 값(210/150)에 맞춰 ADC 미터를 기본 소스로 설정했습니다 (런타임에서 변경 가능).
- dump의 `MOTOR 2` 리소스와 `SERIAL_TX 2`(A02, 소프트시리얼용 타이머) 등 소프트시리언 관련 항목은 가이드에 따라 제외했습니다.
- 마크다운의 S7~S11(PB3/PA15/PB14/PA6/PB6)은 "로터플라이트에서 불필요" 노트에 따라 타이머 테이블에서 제외했습니다 (필요 시 CLI 재할당 또는 타겟 수정으로 추가 가능).
