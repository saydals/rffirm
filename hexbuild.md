# Rotorflight FC 펌웨어 빌드 가이드

Rotorflight 계열 FC 펌웨어 빌드 가이드.

---

## 필수 요구사항

| 도구 | 비고 |
|------|------|
| ARM GCC 컴파일러 | `arm-none-eabi-gcc` (펌웨어 크로스 컴파일) |
| make | GNU make |

---

## 펌웨어 빌드

### 전체 재빌드 (클린 + 빌드)

```bash
cd /home/betaflight/rotorflight

# 클린 + 병렬 빌드 + HEX 생성
make clean TARGET=MATEKF405TE && make -j4 hex TARGET=MATEKF405TE

# 완료 후 HEX 파일을 프로젝트 루트로 복사
cp ./obj/rotorflight_*_MATEKF405TE.hex ./rotorflight_MATEKF405TE.hex
```

### 일반 빌드 (클린 없이)

```bash
make -j4 hex TARGET=MATEKF405TE
```

### 출력 파일

```
obj/rotorflight_<버전>_MATEKF405TE.hex    # 빌드 원본
./rotorflight_MATEKF405TE.hex             # 프로젝트 루트 (복사본)
```

---

## 설치

```bash
# DFU 모드 진입 후 플래싱 (예: STM32_Programmer_CLI 또는 dfu-util)
dfu-util -a 0 -s 0x08000000:leave -D ./rotorflight_MATEKF405TE.hex
```

---

## 코드 수정 시 주의 사항

이 문서에서 가장 중요한 사항으로 코드 수정 중 수시로 아래 내용을 기억해내고 따른다.

1. 빌드가 목표가 아니라 기능 구현이 목표. 빌드 에러를 자의적으로 판단하여 수정하지 않는다.

2. 사용자의 지시 사항이 현 코드 내용에 적합하지 않으면 사용자에게 이유설명 -> 대안 제시 -> 사용자 확인 후 작업한다. 빌드 에러의 경우도 이유 -> 대안 -> 사용자 확인 후에 진행한다

3. 지시서는 정확하게 따른다. 코드위치 ( 줄 수)는 코드를 수정중이므로 빈번하게 다를 수 있다.

4. 자의적 코드 수정, 코드 적용은 금지한다.

5. 사용자가 제시한 지시문의 코드 줄이나 저장소는 틀릴수 있다. 이건 코드 내용을 보고 찾으면 된다.

   코드 저장소는 현재 작업 디렉토리이다. 만약 사용자가 저장소를 지정하며 작업을 지시한 경우 따른다.
