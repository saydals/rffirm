# Rotorflight u-blox M10 GPS 지원 및 수신률 개선 패치

## 1. 개요
기존 Rotorflight의 u-blox 드라이버는 레거시 UBX 설정 명령(`CFG-NAV5`, `CFG-RATE`, `CFG-SBAS`, `CFG-GNSS`, `CFG-MSG`)만 사용하여 u-blox M9/M10 모듈에서 설정이 거부(NAK)되고 기본 1Hz NMEA/UBX 상태로 동작하는 문제가 있었습니다.

이를 해결하기 위해 `gps_patch`(M10 `CFG-VALSET` 및 파서/버퍼 강화), `gps_patch2`(EEPROM 설정 호환 유지), Betaflight 4.5(`MON-VER` 능동 보레이트 감지)의 장점을 결합하여 최소 침습(EEPROM 초기화 없음) 방식으로 M10 지원 및 CLI 상태 확인 기능을 구현했습니다.

## 2. 수정 파일
- `src/main/io/gps.h` (+27 lines)
- `src/main/io/gps.c` (+722 / -182 lines)
- `src/main/cli/cli.c` (+27 lines)

> `pg/gps.h`, `pg/gps.c`의 `PG_GPS_CONFIG` 버전은 변경하지 않아 기존 기체의 EEPROM 설정이 초기화되지 않습니다.

## 3. 주요 변경 내용

### 3.1 능동 보레이트 감지 (`GPS_STATE_INITIALIZING`)
- Betaflight 4.5 방식과 동일하게 `UBX-MON-VER` 폴링 응답을 직접 확인하며 보레이트를 탐색합니다.
- 모듈이 응답한 보레이트에서 `$PUBX,41`을 전송해 사용자 설정 보레이트로 전환합니다.

### 3.2 2단계 모듈 세대 감지 (`UBX-MON-VER`)
- `hwVersion` 매핑 (`0x000A0000` = M10, `0x00190000` = M9, `0x00080000` = M8 등) 및 클론/신규 칩 대응을 위한 `PROTVER=34/32` 폴백 파싱을 적용했습니다.
- `GPS_STATE_LOST_COMMUNICATION` 발생 시 `ubloxResetPlatformInfo()`로 플랫폼 정보를 초기화해 재연결 시 정상 재감지합니다.
- `gpsGetUbloxVersionStr()` 헬퍼를 추가해 CLI 등에서 버전 문자열을 조회할 수 있습니다.

### 3.3 u-blox M9/M10 `UBX-CFG-VALSET` 구성
- 설정 시작 시 1Hz 감속 후, `CFG-VALSET`으로 NMEA 출력 비활성화, 동적 모델(`CFG_NAVSPG_DYNMODEL`) 및 UTC 표준(`CFG_NAVSPG_UTCSTANDARD`), Full Power 모드(`CFG_PM_OPERATEMODE`), `NAV-PVT`/`NAV-SAT` 출력, SBAS(`CFG_SIGNAL_SBAS_ENA` 포함), Galileo(`CFG_SIGNAL_GAL_ENA`)를 설정합니다.
- 갱신율은 **M9/M10 자동 10Hz / M8 이하 5Hz**로 설정하며, UART 보레이트 대역폭 50% 이내(`baud / 2000`)로 자동 클램핑합니다.

### 3.4 UBX 파서 및 ACK/NACK 복구 강화
- `UBLOX_PAYLOAD_SIZE`를 **64SV (776 bytes)**로 확장해 M10 다중 위성군에서 `NAV-SAT` 패킷 드롭을 방지했습니다.
- `UBX_CLSMSG(class, id)` 기반 메시지 디스패치 및 손상된 헤더/체크섬 수신 시 즉시 `PREAMBLE1` 재동기화를 적용했습니다.
- 실제 ACK/NACK 대기, 연속 타임아웃(`UBLOX_ACK_MAX_TIMEOUTS = 4`) 시 복구, `CFG-VALSET` NACK 시 레거시 폴백, `GPS_STATE_RECEIVING_DATA`에서 `GPS_UBLOX` 프로바이더 가드를 추가했습니다.

### 3.5 CLI `status` GPS 진단 출력 추가 (`src/main/cli/cli.c`)
`status` 명령어 실행 시 `OSD:` 아래에 GPS 상태 라인을 출력합니다.
```text
GPS: version=M10, state=5, rate=10Hz, dt=93ms, sats=5, err=0, to=0, nack=0
```

## 4. 빌드 및 실기 검증 결과
- **빌드 타겟**: `FlyingRCF4mini` (`obj/rotorflight_4.6.0_FlyingRCF4mini.hex`, 경고/오류 0건)
- **메모리 사용량**: FLASH1 `47.84%` (485,982 B / 992 KB), RAM `55.37%` (72,572 B / 128 KB)
- **실기 `status` 확인**:
  - `GPS: version=M10, state=5, rate=10Hz, dt=93ms, sats=5, err=0, to=0, nack=0`
  - M10 정상 인식, 10Hz 수신(`dt=93ms`), 에러/타임아웃/NACK 0건, RTC 시각 동기화 정상 동작 확인

## 5. 전체 패치 (Unified Diff)

```diff
diff --git a/src/main/cli/cli.c b/src/main/cli/cli.c
index 8bd38546a..2b908ad43 100644
--- a/src/main/cli/cli.c
+++ b/src/main/cli/cli.c
@@ -4995,6 +4995,33 @@ static void cliStatus(const char *cmdName, char *cmdline)
     cliPrintLinef("OSD: %s", lookupTableOsdDisplayPortDevice[displayPortDeviceType]);
 #endif
 
+#if defined(USE_GPS)
+    if (featureIsEnabled(FEATURE_GPS)) {
+        const uint32_t gpsDtMs = gpsData.lastLastMessage ? (gpsData.lastMessage - gpsData.lastLastMessage) : 0;
+#ifdef USE_GPS_UBLOX
+        if (gpsConfig()->provider == GPS_UBLOX) {
+            cliPrintLinef("GPS: version=%s, state=%u, rate=%uHz, dt=%ums, sats=%u, err=%u, to=%u, nack=%u",
+                gpsGetUbloxVersionStr(),
+                gpsData.state,
+                gpsData.updateRateHz,
+                (unsigned)gpsDtMs,
+                gpsSol.numSat,
+                (unsigned)gpsData.errors,
+                (unsigned)gpsData.timeouts,
+                gpsData.nackCount);
+        } else
+#endif
+        {
+            cliPrintLinef("GPS: state=%u, dt=%ums, sats=%u, err=%u, to=%u",
+                gpsData.state,
+                (unsigned)gpsDtMs,
+                gpsSol.numSat,
+                (unsigned)gpsData.errors,
+                (unsigned)gpsData.timeouts);
+        }
+    }
+#endif
+
     // Uptime and wall clock
 
     cliPrintf("System Uptime: %d seconds", millis() / 1000);
diff --git a/src/main/io/gps.c b/src/main/io/gps.c
index 94d920563..1068ea883 100644
--- a/src/main/io/gps.c
+++ b/src/main/io/gps.c
@@ -21,6 +21,8 @@
 #include <stdbool.h>
 #include <stdint.h>
 #include <ctype.h>
+#include <stddef.h>
+#include <stdlib.h>
 #include <string.h>
 #include <math.h>
 
@@ -67,6 +69,7 @@
 #define LOG_UBLOX_SVINFO 'I'
 #define LOG_UBLOX_POSLLH 'P'
 #define LOG_UBLOX_VELNED 'V'
+#define LOG_UBLOX_MONVER 'M'
 
 #define DEBUG_SERIAL_BAUD  0 // set to 1 to debug serial port baud config (/100)
 #define DEBUG_UBLOX_INIT   0 // set to 1 to debug ublox initialization
@@ -103,8 +106,22 @@ uint8_t GPS_svinfo_cno[GPS_SV_MAXSATS_M8N];
 // How many entries in gpsInitData array below
 #define GPS_INIT_ENTRIES (GPS_BAUDRATE_MAX + 1)
 #define GPS_BAUDRATE_CHANGE_DELAY (200)
-// Timeout for waiting ACK/NAK in GPS task cycles (0.25s at 100Hz)
-#define UBLOX_ACK_TIMEOUT_MAX_COUNT (25)
+// Timeout for waiting for an ACK/NAK from the module
+#define UBLOX_ACK_TIMEOUT_MS            (150)
+// Consecutive missing ACKs before the link is declared dead (a single lost ACK is tolerated)
+#define UBLOX_ACK_MAX_TIMEOUTS          (4)
+// Active baud rate detection via MON-VER (Betaflight 4.5 approach)
+#define UBLOX_BAUD_DETECT_INTERVAL_MS   (330)
+#define UBLOX_BAUD_DETECT_TRIES         (3)
+// Time to wait after the baud rate switch before talking UBX (M8 and older need up to ~1s, M10 ~200ms)
+#define UBLOX_BAUD_SETTLE_MS            (500)
+// Time to wait after entering the CONFIGURE state before the first command
+#define UBLOX_CONFIG_SETTLE_MS          (500)
+// Minimum time between two configuration commands
+#define GPS_CONFIG_CHANGE_INTERVAL_MS   (60)
+// MON-VER fallback retry interval and number of attempts in CONFIGURE state
+#define UBLOX_MONVER_RETRY_MS           (330)
+#define UBLOX_MONVER_MAX_TRIES          (5)
 
 static serialPort_t *gpsPort;
 
@@ -136,6 +153,7 @@ enum {
     CLASS_NAV = 0x01,
     CLASS_ACK = 0x05,
     CLASS_CFG = 0x06,
+    CLASS_MON = 0x0A,
     MSG_ACK_NACK = 0x00,
     MSG_ACK_ACK = 0x01,
     MSG_POSLLH = 0x2,
@@ -151,9 +169,47 @@ enum {
     MSG_CFG_SET_RATE = 0x01,
     MSG_CFG_SBAS = 0x16,
     MSG_CFG_NAV_SETTINGS = 0x24,
-    MSG_CFG_GNSS = 0x3E
+    MSG_CFG_PMS = 0x86,
+    MSG_CFG_VALSET = 0x8A,
+    MSG_CFG_GNSS = 0x3E,
+    MSG_MON_VER = 0x04
 } ubx_protocol_bytes;
 
+// The message id alone is not unique, always dispatch on class + id
+#define UBX_CLSMSG(cls, id)     ((((uint16_t)(cls)) << 8) | (uint16_t)(id))
+
+// CFG-VALSET (M9/M10) configuration key IDs
+typedef enum {
+    CFG_RATE_MEAS = 0x30210001,                 // U2
+    CFG_RATE_NAV = 0x30210002,                  // U2
+    CFG_RATE_TIMEREF = 0x20210003,              // E1
+    CFG_NAVSPG_UTCSTANDARD = 0x2011001c,        // E1
+    CFG_NAVSPG_DYNMODEL = 0x20110021,           // E1
+    CFG_SBAS_USE_RANGING = 0x10360003,          // L
+    CFG_SBAS_USE_DIFFCORR = 0x10360004,         // L
+    CFG_SBAS_USE_INTEGRITY = 0x10360005,        // L
+    CFG_SBAS_PRNSCANMASK = 0x50360006,          // X8
+    CFG_SIGNAL_SBAS_ENA = 0x10310020,           // L
+    CFG_SIGNAL_GAL_ENA = 0x10310021,            // L
+    CFG_PM_OPERATEMODE = 0x20d00001,            // E1
+    CFG_MSGOUT_NMEA_ID_VTG_UART1 = 0x209100b1,  // U1
+    CFG_MSGOUT_NMEA_ID_GSV_UART1 = 0x209100c5,  // U1
+    CFG_MSGOUT_NMEA_ID_GLL_UART1 = 0x209100ca,  // U1
+    CFG_MSGOUT_NMEA_ID_GGA_UART1 = 0x209100bb,  // U1
+    CFG_MSGOUT_NMEA_ID_GSA_UART1 = 0x209100c0,  // U1
+    CFG_MSGOUT_NMEA_ID_RMC_UART1 = 0x209100ac,  // U1
+    CFG_MSGOUT_UBX_NAV_PVT_UART1 = 0x20910007,  // U1
+    CFG_MSGOUT_UBX_NAV_SAT_UART1 = 0x20910016,  // U1
+} ubxValKey_e;
+
+#define UBX_VAL_LAYER_RAM       0x01
+#define UBLOX_VALSET_MAX_SIZE   64
+
+#define UBX_POWER_MODE_FULL     0x00
+
+#define SBAS_SEARCH_ALL         0x0
+#define SBAS_SEARCH_PRN(prn)    (1ULL << ((prn) - 120))
+
 #define UBLOX_MODE_ENABLED    0x1
 #define UBLOX_MODE_TEST       0x2
 
@@ -239,6 +295,27 @@ typedef struct {
     uint8_t reserved1[5];
 } ubx_cfg_nav5;
 
+typedef struct {
+    uint8_t version;
+    uint8_t layer;
+    uint8_t reserved[2];
+    uint8_t cfgData[UBLOX_VALSET_MAX_SIZE];
+} ubx_cfg_valset;
+
+typedef struct {
+    uint8_t version;
+    uint8_t powerSetupValue;
+    uint16_t period;
+    uint16_t onTime;
+    uint8_t reserved1[2];
+} ubx_cfg_pms;
+
+typedef struct {
+    char swVersion[30];
+    char hwVersion[10];
+    // followed by n * 30 byte extension strings
+} ubx_mon_ver;
+
 typedef union {
     ubx_poll_msg poll_msg;
     ubx_cfg_msg cfg_msg;
@@ -246,6 +323,8 @@ typedef union {
     ubx_cfg_nav5 cfg_nav5;
     ubx_cfg_sbas cfg_sbas;
     ubx_cfg_gnss cfg_gnss;
+    ubx_cfg_valset cfg_valset;
+    ubx_cfg_pms cfg_pms;
 } ubx_payload;
 
 typedef struct {
@@ -301,6 +380,7 @@ static void gpsSetState(gpsState_e state)
     gpsData.state_position = 0;
     gpsData.state_ts = millis();
     gpsData.ackState = UBLOX_ACK_IDLE;
+    gpsData.ackTimeoutCounter = 0;
 }
 
 bool gpsUsesFbusTransport(void)
@@ -317,11 +397,31 @@ bool gpsUsesFbusTransport(void)
 #endif
 }
 
+#ifdef USE_GPS_UBLOX
+static void ubloxResetPlatformInfo(void)
+{
+    gpsData.platformVersion = UBX_VERSION_UNDEF;
+    gpsData.ubloxM7orAbove = false;
+    gpsData.ubloxM8orAbove = false;
+    gpsData.ubloxM9orAbove = false;
+    gpsData.ubloxUsePVT = true;
+    gpsData.ubloxUseSAT = true;
+    gpsData.monVerTries = 0;
+}
+#endif
+
 void gpsInit(void)
 {
     gpsData.baudrateIndex = 0;
     gpsData.errors = 0;
     gpsData.timeouts = 0;
+#ifdef USE_GPS_UBLOX
+    ubloxResetPlatformInfo();
+    gpsData.lastMessageSent = 0;
+    gpsData.updateRateHz = 5;
+    gpsData.nackCount = 0;
+    gpsData.tempBaudrateIndex = 0;
+#endif
 
     memset(gpsPacketLog, 0x00, sizeof(gpsPacketLog));
 
@@ -347,6 +447,9 @@ void gpsInit(void)
             break;
         }
     }
+#ifdef USE_GPS_UBLOX
+    gpsData.tempBaudrateIndex = gpsData.baudrateIndex;
+#endif
 
     portMode_e mode = MODE_RXTX;
 #if defined(GPS_NMEA_TX_ONLY)
@@ -444,8 +547,8 @@ static void ubloxSendMessage(const uint8_t *data, uint8_t len)
 
     // Save state for ACK waiting
     gpsData.ackWaitingMsgId = data[3]; //save message id for ACK
-    gpsData.ackTimeoutCounter = 0;
     gpsData.ackState = UBLOX_ACK_WAITING;
+    gpsData.lastMessageSent = millis();
 }
 
 static void ubloxSendConfigMessage(ubx_message *message, uint8_t msg_id, uint8_t length)
@@ -458,29 +561,119 @@ static void ubloxSendConfigMessage(ubx_message *message, uint8_t msg_id, uint8_t
     ubloxSendMessage((const uint8_t *) message, length + 6);
 }
 
-static void ubloxSendPollMessage(uint8_t msg_id)
+static void ubloxSendClassPollMessage(uint8_t msg_class, uint8_t msg_id)
 {
     ubx_message tx_buffer;
     tx_buffer.header.preamble1 = PREAMBLE1;
     tx_buffer.header.preamble2 = PREAMBLE2;
-    tx_buffer.header.msg_class = CLASS_CFG;
+    tx_buffer.header.msg_class = msg_class;
     tx_buffer.header.msg_id = msg_id;
     tx_buffer.header.length = 0;
     ubloxSendMessage((const uint8_t *) &tx_buffer, 6);
 }
 
-static void ubloxSendNAV5Message(bool airborne) {
+static void ubloxSendPollMessage(uint8_t msg_id)
+{
+    ubloxSendClassPollMessage(CLASS_CFG, msg_id);
+}
+
+// ---------------------------------------------------------------------------
+// UBX-CFG-VALSET helpers (u-blox M9 / M10 configuration interface)
+// ---------------------------------------------------------------------------
+
+static uint8_t ubloxValSize(uint32_t key)
+{
+    // bits 30..28 of the key ID hold the value size class
+    switch ((key >> 28) & 0x07) {
+    case 1:
+    case 2:
+        return 1;
+    case 3:
+        return 2;
+    case 4:
+        return 4;
+    case 5:
+        return 8;
+    default:
+        return 0;
+    }
+}
+
+static void ubloxValSetInit(ubx_message *msg, uint8_t *offset)
+{
+    memset(&msg->payload.cfg_valset, 0, sizeof(ubx_cfg_valset));
+    msg->payload.cfg_valset.layer = UBX_VAL_LAYER_RAM;
+    *offset = 0;
+}
+
+static bool ubloxValSetAdd(ubx_message *msg, uint8_t *offset, uint32_t key, uint64_t value)
+{
+    const uint8_t size = ubloxValSize(key);
+
+    if (size == 0 || (*offset + 4 + size) > UBLOX_VALSET_MAX_SIZE) {
+        return false;
+    }
+
+    uint8_t *p = &msg->payload.cfg_valset.cfgData[*offset];
+    for (uint8_t i = 0; i < 4; i++) {
+        p[i] = (uint8_t)(key >> (8 * i));
+    }
+    for (uint8_t i = 0; i < size; i++) {
+        p[4 + i] = (uint8_t)(value >> (8 * i));
+    }
+
+    *offset += 4 + size;
+    return true;
+}
+
+static void ubloxValSetSend(ubx_message *msg, uint8_t offset)
+{
+    ubloxSendConfigMessage(msg, MSG_CFG_VALSET, offsetof(ubx_cfg_valset, cfgData) + offset);
+}
+
+static void ubloxValSetSingle(uint32_t key, uint64_t value)
+{
     ubx_message tx_buffer;
-    tx_buffer.payload.cfg_nav5.mask = 0xFFFF;
-    if (airborne) {
+    uint8_t offset;
+
+    ubloxValSetInit(&tx_buffer, &offset);
+    ubloxValSetAdd(&tx_buffer, &offset, key, value);
+    ubloxValSetSend(&tx_buffer, offset);
+}
+
+// ---------------------------------------------------------------------------
+// Version aware configuration commands
+// ---------------------------------------------------------------------------
+
+static uint8_t ubloxDynModel(bool airborne)
+{
+    if (!airborne) {
+        return UBLOX_DYNMODE_PEDESTRIAN;
+    }
 #if defined(GPS_UBLOX_MODE_AIRBORNE_1G)
-        tx_buffer.payload.cfg_nav5.dynModel = UBLOX_DYNMODE_AIRBORNE_1G;
+    return UBLOX_DYNMODE_AIRBORNE_1G;
 #else
-        tx_buffer.payload.cfg_nav5.dynModel = UBLOX_DYNMODE_AIRBORNE_4G;
+    return UBLOX_DYNMODE_AIRBORNE_4G;
 #endif
-    } else {
-        tx_buffer.payload.cfg_nav5.dynModel = UBLOX_DYNMODE_PEDESTRIAN;
+}
+
+static void ubloxSendNAV5Message(bool airborne)
+{
+    ubx_message tx_buffer;
+
+    if (gpsData.ubloxM9orAbove) {
+        // M9/M10: legacy CFG-NAV5 is deprecated, use CFG-VALSET instead
+        uint8_t offset;
+        ubloxValSetInit(&tx_buffer, &offset);
+        ubloxValSetAdd(&tx_buffer, &offset, CFG_NAVSPG_DYNMODEL, ubloxDynModel(airborne));
+        ubloxValSetAdd(&tx_buffer, &offset, CFG_NAVSPG_UTCSTANDARD, 0); // auto
+        ubloxValSetSend(&tx_buffer, offset);
+        return;
     }
+
+    memset(&tx_buffer, 0, sizeof(tx_buffer));
+    tx_buffer.payload.cfg_nav5.mask = 0xFFFF;
+    tx_buffer.payload.cfg_nav5.dynModel = ubloxDynModel(airborne);
     tx_buffer.payload.cfg_nav5.fixMode = 3;
     tx_buffer.payload.cfg_nav5.fixedAlt = 0;
     tx_buffer.payload.cfg_nav5.fixedAltVar = 10000;
@@ -494,20 +687,15 @@ static void ubloxSendNAV5Message(bool airborne) {
     tx_buffer.payload.cfg_nav5.dgnssTimeout = 60;
     tx_buffer.payload.cfg_nav5.cnoThreshNumSVs = 0;
     tx_buffer.payload.cfg_nav5.cnoThresh = 0;
-    tx_buffer.payload.cfg_nav5.reserved0[0] = 0;
-    tx_buffer.payload.cfg_nav5.reserved0[1] = 0;
     tx_buffer.payload.cfg_nav5.staticHoldMaxDist = 200;
     tx_buffer.payload.cfg_nav5.utcStandard = 0;
-    tx_buffer.payload.cfg_nav5.reserved1[0] = 0;
-    tx_buffer.payload.cfg_nav5.reserved1[1] = 0;
-    tx_buffer.payload.cfg_nav5.reserved1[2] = 0;
-    tx_buffer.payload.cfg_nav5.reserved1[3] = 0;
-    tx_buffer.payload.cfg_nav5.reserved1[4] = 0;
 
     ubloxSendConfigMessage(&tx_buffer, MSG_CFG_NAV_SETTINGS, sizeof(ubx_cfg_nav5));
 }
 
-static void ubloxSetMessageRate(uint8_t messageClass, uint8_t messageID, uint8_t rate) {
+// Legacy CFG-MSG (M5..M8)
+static void ubloxSetMessageRate(uint8_t messageClass, uint8_t messageID, uint8_t rate)
+{
     ubx_message tx_buffer;
     tx_buffer.payload.cfg_msg.msgClass = messageClass;
     tx_buffer.payload.cfg_msg.msgID = messageID;
@@ -515,24 +703,113 @@ static void ubloxSetMessageRate(uint8_t messageClass, uint8_t messageID, uint8_t
     ubloxSendConfigMessage(&tx_buffer, MSG_CFG_MSG, sizeof(ubx_cfg_msg));
 }
 
-static void ubloxSetNavRate(uint16_t measRate, uint16_t navRate, uint16_t timeRef) {
+static void ubloxDisableNmeaValSet(void)
+{
     ubx_message tx_buffer;
-    tx_buffer.payload.cfg_rate.measRate = measRate;
-    tx_buffer.payload.cfg_rate.navRate = navRate;
-    tx_buffer.payload.cfg_rate.timeRef = timeRef;
-    ubloxSendConfigMessage(&tx_buffer, MSG_CFG_RATE, sizeof(ubx_cfg_rate));
+    uint8_t offset;
+
+    ubloxValSetInit(&tx_buffer, &offset);
+    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_GGA_UART1, 0);
+    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_VTG_UART1, 0);
+    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_GSV_UART1, 0);
+    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_GLL_UART1, 0);
+    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_GSA_UART1, 0);
+    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_RMC_UART1, 0);
+    ubloxValSetSend(&tx_buffer, offset);
 }
 
-static void ubloxSetSbas(void) {
+// NAV-SAT / NAV-SVINFO output divisor
+static void ubloxSetSatInfoRate(uint8_t divisor)
+{
+    if (gpsData.ubloxM9orAbove) {
+        ubloxValSetSingle(CFG_MSGOUT_UBX_NAV_SAT_UART1, divisor);
+    } else if (gpsData.ubloxUseSAT) {
+        ubloxSetMessageRate(CLASS_NAV, MSG_SAT, divisor);
+    } else {
+        ubloxSetMessageRate(CLASS_NAV, MSG_SVINFO, divisor);
+    }
+}
+
+static void ubloxSetNavRate(uint8_t rateHz, uint16_t navRate, uint8_t timeRef)
+{
+    const uint16_t measRateMs = 1000 / MAX(rateHz, (uint8_t)1);
+
+    if (gpsData.ubloxM9orAbove) {
+        ubx_message tx_buffer;
+        uint8_t offset;
+
+        ubloxValSetInit(&tx_buffer, &offset);
+        ubloxValSetAdd(&tx_buffer, &offset, CFG_RATE_MEAS, measRateMs);
+        ubloxValSetAdd(&tx_buffer, &offset, CFG_RATE_NAV, navRate);
+        ubloxValSetAdd(&tx_buffer, &offset, CFG_RATE_TIMEREF, timeRef);
+        ubloxValSetSend(&tx_buffer, offset);
+    } else {
+        ubx_message tx_buffer;
+        tx_buffer.payload.cfg_rate.measRate = measRateMs;
+        tx_buffer.payload.cfg_rate.navRate = navRate;
+        tx_buffer.payload.cfg_rate.timeRef = timeRef;
+        ubloxSendConfigMessage(&tx_buffer, MSG_CFG_RATE, sizeof(ubx_cfg_rate));
+    }
+}
+
+// Safe navigation update rate for the detected module generation and configured UART baud rate
+static uint8_t ubloxGetUpdateRateHz(void)
+{
+    // M9/M10 handle 10 Hz reliably with multi-GNSS; M8 and older stay at 5 Hz (safe with Galileo)
+    const uint8_t targetHz = gpsData.ubloxM9orAbove ? 10 : 5;
+
+    // NAV-PVT is 100 bytes; keep the link below ~50% load (10 bits per byte on the wire)
+    const uint32_t baud = baudRates[gpsInitData[gpsData.baudrateIndex].baudrateIndex];
+    const uint32_t maxByBaud = MAX(baud / 2000U, 1U);
+
+    return (uint8_t) MIN((uint32_t)targetHz, maxByBaud);
+}
+
+static void ubloxSetSbas(void)
+{
+    const bool sbasEnabled = (gpsConfig()->sbasMode != SBAS_NONE);
+
+    if (gpsData.ubloxM9orAbove) {
+        ubx_message tx_buffer;
+        uint8_t offset;
+        uint64_t mask = SBAS_SEARCH_ALL;
+
+        switch (gpsConfig()->sbasMode) {
+        case SBAS_EGNOS:
+            mask = SBAS_SEARCH_PRN(123) | SBAS_SEARCH_PRN(126) | SBAS_SEARCH_PRN(136);
+            break;
+        case SBAS_WAAS:
+            mask = SBAS_SEARCH_PRN(131) | SBAS_SEARCH_PRN(133) | SBAS_SEARCH_PRN(135) | SBAS_SEARCH_PRN(138);
+            break;
+        case SBAS_MSAS:
+            mask = SBAS_SEARCH_PRN(129) | SBAS_SEARCH_PRN(137);
+            break;
+        case SBAS_GAGAN:
+            mask = SBAS_SEARCH_PRN(127) | SBAS_SEARCH_PRN(128) | SBAS_SEARCH_PRN(132);
+            break;
+        default:
+            break;
+        }
+
+        ubloxValSetInit(&tx_buffer, &offset);
+        ubloxValSetAdd(&tx_buffer, &offset, CFG_SIGNAL_SBAS_ENA, sbasEnabled);
+        ubloxValSetAdd(&tx_buffer, &offset, CFG_SBAS_USE_RANGING, 1);
+        ubloxValSetAdd(&tx_buffer, &offset, CFG_SBAS_USE_DIFFCORR, 1);
+        ubloxValSetAdd(&tx_buffer, &offset, CFG_SBAS_USE_INTEGRITY, gpsConfig()->sbas_integrity ? 1 : 0);
+        ubloxValSetAdd(&tx_buffer, &offset, CFG_SBAS_PRNSCANMASK, mask);
+        ubloxValSetSend(&tx_buffer, offset);
+        return;
+    }
+
     ubx_message tx_buffer;
 
     //NOTE: default ublox config for sbas mode is: UBLOX_MODE_ENABLED, test is disabled
     tx_buffer.payload.cfg_sbas.mode = UBLOX_MODE_TEST;
-    if (gpsConfig()->sbasMode != SBAS_NONE) {
+    if (sbasEnabled) {
         tx_buffer.payload.cfg_sbas.mode |= UBLOX_MODE_ENABLED;
     }
 
-    //NOTE: default ublox config for sbas mode is: UBLOX_USAGE_RANGE | UBLOX_USAGE_DIFFCORR, integrity is disabled
+    //NOTE: default ublox config for sbas mode is: UBLOX_USAGE_RANGE | UBLOX_USAGE_DIFFCORR, integrity is disabled
     tx_buffer.payload.cfg_sbas.usage = UBLOX_USAGE_RANGE | UBLOX_USAGE_DIFFCORR;
     if (gpsConfig()->sbas_integrity) {
         tx_buffer.payload.cfg_sbas.usage |= UBLOX_USAGE_INTEGRITY;
@@ -563,10 +840,248 @@ static void ubloxSetSbas(void) {
     ubloxSendConfigMessage(&tx_buffer, MSG_CFG_SBAS, sizeof(ubx_cfg_sbas));
 }
 
+// M9/M10: keep factory constellation set, explicitly enable Galileo if requested
+static bool ubloxSetGnssValSet(void)
+{
+    if (!gpsConfig()->gps_ublox_use_galileo) {
+        return false;
+    }
+    ubloxValSetSingle(CFG_SIGNAL_GAL_ENA, 1);
+    return true;
+}
+
+// Make sure the module is not stuck in a power-save mode (full power gives the best acquisition/tracking)
+static bool ubloxSendPowerMode(void)
+{
+    if (gpsData.ubloxM9orAbove) {
+        ubloxValSetSingle(CFG_PM_OPERATEMODE, UBX_POWER_MODE_FULL);
+        return true;
+    } else if (gpsData.ubloxM8orAbove) {
+        ubx_message tx_buffer;
+        memset(&tx_buffer, 0, sizeof(tx_buffer));
+        tx_buffer.payload.cfg_pms.version = 0;
+        tx_buffer.payload.cfg_pms.powerSetupValue = UBX_POWER_MODE_FULL;
+        ubloxSendConfigMessage(&tx_buffer, MSG_CFG_PMS, sizeof(ubx_cfg_pms));
+        return true;
+    }
+    return false;       // M7 and below: leave at default
+}
+
+// ---------------------------------------------------------------------------
+// Configuration state machine
+// ---------------------------------------------------------------------------
+
+typedef enum {
+    UBLOX_CFG_DETECT_UNIT = 0,  // MON-VER fallback if not already detected during baud probe
+    UBLOX_CFG_SLOW_NAV_RATE,    // 1Hz while configuring
+    UBLOX_CFG_DISABLE_NMEA,     // M9+: one VALSET
+    UBLOX_CFG_NMEA_VTG,         // legacy CFG-MSG
+    UBLOX_CFG_NMEA_GSV,
+    UBLOX_CFG_NMEA_GLL,
+    UBLOX_CFG_NMEA_GGA,
+    UBLOX_CFG_NMEA_GSA,
+    UBLOX_CFG_NMEA_RMC,
+    UBLOX_CFG_NAV_MODEL,
+    UBLOX_CFG_POWER_MODE,
+    UBLOX_CFG_SBAS,
+    UBLOX_CFG_MSG_PVT,
+    UBLOX_CFG_MSG_SOL,
+    UBLOX_CFG_MSG_POSLLH,
+    UBLOX_CFG_MSG_STATUS,
+    UBLOX_CFG_MSG_VELNED,
+    UBLOX_CFG_MSG_SAT,
+    UBLOX_CFG_NAV_RATE,         // final navigation update rate
+    UBLOX_CFG_GNSS,
+    UBLOX_CFG_COMPLETE,
+} ubloxCfgStep_e;
+
+static void ubloxLegacyNavMessage(uint8_t msgId)
+{
+    // With NAV-PVT in use the older NAV messages are switched off, otherwise they are the data source
+    ubloxSetMessageRate(CLASS_NAV, msgId, gpsData.ubloxUsePVT ? 0 : 1);
+}
+
+static void ubloxConfigureStep(void)
+{
+    const bool valset = gpsData.ubloxM9orAbove;
+    const uint32_t now = millis();
+
+    switch (gpsData.state_position) {
+        case UBLOX_CFG_DETECT_UNIT:
+            if (gpsData.platformVersion != UBX_VERSION_UNDEF) {
+                gpsData.state_position++;
+                break;
+            }
+            if (gpsData.monVerTries == 0 || (now - gpsData.lastMessageSent) >= UBLOX_MONVER_RETRY_MS) {
+                if (gpsData.monVerTries >= UBLOX_MONVER_MAX_TRIES) {
+                    // No answer: treat as an unknown (old) module and use the legacy command set
+                    gpsData.state_position++;
+                    break;
+                }
+                ubloxSendClassPollMessage(CLASS_MON, MSG_MON_VER);
+                gpsData.ackState = UBLOX_ACK_IDLE;      // a poll is answered with data, not with ACK
+                gpsData.monVerTries++;
+            }
+            break;
+        case UBLOX_CFG_SLOW_NAV_RATE:
+            ubloxSetNavRate(1, 1, 1);
+            break;
+        case UBLOX_CFG_DISABLE_NMEA:
+            if (valset) {
+                ubloxDisableNmeaValSet();
+            } else {
+                gpsData.state_position++;
+            }
+            break;
+        case UBLOX_CFG_NMEA_VTG:
+            if (valset) {
+                gpsData.state_position = UBLOX_CFG_NAV_MODEL;   // already done by VALSET
+            } else {
+                ubloxSetMessageRate(0xF0, 0x05, 0); // VTG: Course over ground and Ground speed
+            }
+            break;
+        case UBLOX_CFG_NMEA_GSV:
+            ubloxSetMessageRate(0xF0, 0x03, 0); // GSV: GNSS Satellites in View
+            break;
+        case UBLOX_CFG_NMEA_GLL:
+            ubloxSetMessageRate(0xF0, 0x01, 0); // GLL: Latitude and longitude
+            break;
+        case UBLOX_CFG_NMEA_GGA:
+            ubloxSetMessageRate(0xF0, 0x00, 0); // GGA: Global positioning system fix data
+            break;
+        case UBLOX_CFG_NMEA_GSA:
+            ubloxSetMessageRate(0xF0, 0x02, 0); // GSA: GNSS DOP and Active Satellites
+            break;
+        case UBLOX_CFG_NMEA_RMC:
+            ubloxSetMessageRate(0xF0, 0x04, 0); // RMC: Recommended Minimum data
+            break;
+        case UBLOX_CFG_NAV_MODEL:
+            ubloxSendNAV5Message(gpsConfig()->gps_ublox_mode == UBLOX_AIRBORNE);
+            break;
+        case UBLOX_CFG_POWER_MODE:
+            if (!ubloxSendPowerMode()) {
+                gpsData.state_position++;
+            }
+            break;
+        case UBLOX_CFG_SBAS:
+            ubloxSetSbas();
+            break;
+        case UBLOX_CFG_MSG_PVT:
+            if (!gpsData.ubloxUsePVT) {
+                gpsData.state_position++;
+            } else if (valset) {
+                ubloxValSetSingle(CFG_MSGOUT_UBX_NAV_PVT_UART1, 1);
+            } else {
+                ubloxSetMessageRate(CLASS_NAV, MSG_PVT, 1);
+            }
+            break;
+        case UBLOX_CFG_MSG_SOL:
+            if (valset) {
+                gpsData.state_position++;               // NAV-SOL does not exist on M9+
+            } else {
+                ubloxLegacyNavMessage(MSG_SOL);
+            }
+            break;
+        case UBLOX_CFG_MSG_POSLLH:
+            if (valset) {
+                gpsData.state_position++;
+            } else {
+                ubloxLegacyNavMessage(MSG_POSLLH);
+            }
+            break;
+        case UBLOX_CFG_MSG_STATUS:
+            if (valset) {
+                gpsData.state_position++;
+            } else {
+                ubloxLegacyNavMessage(MSG_STATUS);
+            }
+            break;
+        case UBLOX_CFG_MSG_VELNED:
+            if (valset) {
+                gpsData.state_position++;
+            } else {
+                ubloxLegacyNavMessage(MSG_VELNED);
+            }
+            break;
+        case UBLOX_CFG_MSG_SAT:
+            ubloxSetSatInfoRate(5);                     // every 5th cycle, switched off again when flying
+            break;
+        case UBLOX_CFG_NAV_RATE:
+            gpsData.updateRateHz = ubloxGetUpdateRateHz();
+            ubloxSetNavRate(gpsData.updateRateHz, 1, 1);
+            break;
+        case UBLOX_CFG_GNSS:
+            if (valset) {
+                if (!ubloxSetGnssValSet()) {
+                    gpsData.state_position++;
+                }
+            } else if ((gpsConfig()->sbasMode == SBAS_NONE) || (gpsConfig()->gps_ublox_use_galileo)) {
+                ubloxSendPollMessage(MSG_CFG_GNSS);     // the answer is handled in UBLOX_parse_gps()
+            } else {
+                gpsData.state_position++;
+            }
+            break;
+        case UBLOX_CFG_COMPLETE:
+        default:
+            gpsSetState(GPS_STATE_RECEIVING_DATA);
+            break;
+    }
+}
+
+static void ubloxProcessAck(void)
+{
+    switch (gpsData.ackState) {
+        case UBLOX_ACK_IDLE:
+            break;
+        case UBLOX_ACK_WAITING:
+            if ((millis() - gpsData.lastMessageSent) > UBLOX_ACK_TIMEOUT_MS) {
+                if (++gpsData.ackTimeoutCounter >= UBLOX_ACK_MAX_TIMEOUTS) {
+                    // module is really not answering: go back to baud rate detection
+                    gpsSetState(GPS_STATE_LOST_COMMUNICATION);
+                } else {
+                    // one missing ACK is not fatal, carry on with the next step
+                    gpsData.state_position++;
+                    gpsData.ackState = UBLOX_ACK_IDLE;
+                }
+            }
+            break;
+        case UBLOX_ACK_GOT_ACK:
+            gpsData.ackTimeoutCounter = 0;
+            gpsData.state_position++;
+            gpsData.ackState = UBLOX_ACK_IDLE;
+            break;
+        case UBLOX_ACK_GOT_NACK:
+            gpsData.ackTimeoutCounter = 0;
+            gpsData.nackCount++;
+            gpsData.ackState = UBLOX_ACK_IDLE;
+
+            if (gpsData.state_position == UBLOX_CFG_MSG_PVT) {
+                if (gpsData.ubloxM9orAbove) {
+                    // Module refused CFG-VALSET: fall back to the legacy command set
+                    gpsData.ubloxM9orAbove = false;
+                    gpsData.state_position = UBLOX_CFG_NMEA_VTG;
+                    break;
+                }
+                if (gpsData.ubloxUsePVT && gpsData.platformVersion == UBX_VERSION_UNDEF) {
+                    gpsData.ubloxUsePVT = false;        // very old module: use NAV-SOL/POSLLH/VELNED
+                    break;
+                }
+            } else if (gpsData.state_position == UBLOX_CFG_MSG_SAT) {
+                if (gpsData.ubloxUseSAT && gpsData.platformVersion == UBX_VERSION_UNDEF && !gpsData.ubloxM9orAbove) {
+                    gpsData.ubloxUseSAT = false;        // retry with NAV-SVINFO
+                    break;
+                }
+            }
+
+            // Any other NACK is not fatal. Skip the setting and carry on.
+            gpsData.state_position++;
+            break;
+    }
+}
+
 void gpsInitUblox(void)
 {
     uint32_t now;
-    // UBX will run at the serial port's baudrate, it shouldn't be "autodetected". So here we force it to that rate
 
     // Wait until GPS transmit buffer is empty
     if (!isSerialTransmitBufferEmpty(gpsPort))
@@ -574,40 +1089,67 @@ void gpsInitUblox(void)
 
     switch (gpsData.state) {
         case GPS_STATE_INITIALIZING:
-            now = millis();
-            if (now - gpsData.state_ts < GPS_BAUDRATE_CHANGE_DELAY)
-                return;
+            // If autoconfig is disabled, skip baud probing and go straight to the configured baud rate
+            if (gpsConfig()->autoConfig == GPS_AUTOCONFIG_OFF) {
+                gpsSetState(GPS_STATE_CHANGE_BAUD);
+                break;
+            }
 
-            if (gpsData.state_position < GPS_INIT_ENTRIES) {
-                // try different speed to INIT
-                baudRate_e newBaudRateIndex = gpsInitData[gpsData.state_position].baudrateIndex;
+            // Active baud rate detection via MON-VER (Betaflight 4.5 approach):
+            // Once the module replies to MON-VER, switch it to the user's configured baud rate.
+            if (gpsData.platformVersion != UBX_VERSION_UNDEF) {
+                serialPrint(gpsPort, gpsInitData[gpsData.baudrateIndex].ubx);
+                gpsData.tempBaudrateIndex = gpsData.baudrateIndex;
+                gpsSetState(GPS_STATE_CHANGE_BAUD);
+                break;
+            }
 
-                gpsData.state_ts = now;
+            now = millis();
+            if (gpsData.state_position > 0 && (now - gpsData.state_ts) < UBLOX_BAUD_DETECT_INTERVAL_MS) {
+                return;
+            }
+            gpsData.state_ts = now;
 
-                if (lookupBaudRateIndex(serialGetBaudRate(gpsPort)) != newBaudRateIndex) {
-                    // change the rate if needed and wait a little
-                    serialSetBaudRate(gpsPort, baudRates[newBaudRateIndex]);
+            if (gpsData.state_position < UBLOX_BAUD_DETECT_TRIES) {
+                // Ensure the serial port is at the baud rate we are currently probing
+                const baudRate_e probeBaudIdx = gpsInitData[gpsData.tempBaudrateIndex].baudrateIndex;
+                if (lookupBaudRateIndex(serialGetBaudRate(gpsPort)) != probeBaudIdx) {
+                    serialSetBaudRate(gpsPort, baudRates[probeBaudIdx]);
 #if DEBUG_SERIAL_BAUD
-                    debug[0] = baudRates[newBaudRateIndex] / 100;
+                    debug[0] = baudRates[probeBaudIdx] / 100;
 #endif
-                    return;
                 }
-
-                // print our FIXED init string for the baudrate we want to be at
-                serialPrint(gpsPort, gpsInitData[gpsData.baudrateIndex].ubx);
-
+                ubloxSendClassPollMessage(CLASS_MON, MSG_MON_VER);
+                gpsData.ackState = UBLOX_ACK_IDLE; // MON-VER is answered with data, not ACK
                 gpsData.state_position++;
             } else {
-                // we're now (hopefully) at the correct rate, next state will switch to it
-                gpsSetState(GPS_STATE_CHANGE_BAUD);
+                // No MON-VER reply at this baud rate: try the next baud rate (wrapping 115200 -> 9600 -> 19200 -> ...)
+                gpsData.state_position = 0;
+                if (gpsData.tempBaudrateIndex == 0) {
+                    gpsData.tempBaudrateIndex = GPS_BAUDRATE_MAX;
+                } else {
+                    gpsData.tempBaudrateIndex--;
+                }
+                const baudRate_e nextBaudIdx = gpsInitData[gpsData.tempBaudrateIndex].baudrateIndex;
+                serialSetBaudRate(gpsPort, baudRates[nextBaudIdx]);
+#if DEBUG_SERIAL_BAUD
+                debug[0] = baudRates[nextBaudIdx] / 100;
+#endif
             }
             break;
 
         case GPS_STATE_CHANGE_BAUD:
+            now = millis();
+            // give the module time to settle after the baud rate switch (M8 and older need the most)
+            if (gpsConfig()->autoConfig == GPS_AUTOCONFIG_ON && (now - gpsData.state_ts) < UBLOX_BAUD_SETTLE_MS)
+                return;
+
             serialSetBaudRate(gpsPort, baudRates[gpsInitData[gpsData.baudrateIndex].baudrateIndex]);
 #if DEBUG_SERIAL_BAUD
             debug[0] = baudRates[gpsInitData[gpsData.baudrateIndex].baudrateIndex] / 100;
 #endif
+            gpsData.monVerTries = 0;
+            gpsData.lastMessageSent = now;
             gpsSetState(GPS_STATE_CONFIGURE);
             break;
 
@@ -618,116 +1160,23 @@ void gpsInitUblox(void)
                 break;
             }
 
+            now = millis();
+            // let the connection stabilise before the first command
+            if (now - gpsData.state_ts < UBLOX_CONFIG_SETTLE_MS)
+                return;
+
             if (gpsData.ackState == UBLOX_ACK_IDLE) {
-                switch (gpsData.state_position) {
-                    case 0:
-                        gpsData.ubloxUsePVT = true;
-                        gpsData.ubloxUseSAT = true;
-                        ubloxSendNAV5Message(gpsConfig()->gps_ublox_mode == UBLOX_AIRBORNE);
-                        break;
-                    case 1: //Disable NMEA Messages
-                        ubloxSetMessageRate(0xF0, 0x05, 0); // VGS: Course over ground and Ground speed
-                        break;
-                    case 2:
-                        ubloxSetMessageRate(0xF0, 0x03, 0); // GSV: GNSS Satellites in View
-                        break;
-                    case 3:
-                        ubloxSetMessageRate(0xF0, 0x01, 0); // GLL: Latitude and longitude, with time of position fix and status
-                        break;
-                    case 4:
-                        ubloxSetMessageRate(0xF0, 0x00, 0); // GGA: Global positioning system fix data
-                        break;
-                    case 5:
-                        ubloxSetMessageRate(0xF0, 0x02, 0); // GSA: GNSS DOP and Active Satellites
-                        break;
-                    case 6:
-                        ubloxSetMessageRate(0xF0, 0x04, 0); // RMC: Recommended Minimum data
-                        break;
-                    case 7: //Enable UBLOX Messages
-                        if (gpsData.ubloxUsePVT) {
-                            ubloxSetMessageRate(CLASS_NAV, MSG_PVT, 1); // set PVT MSG rate
-                        } else {
-                            ubloxSetMessageRate(CLASS_NAV, MSG_SOL, 1); // set SOL MSG rate
-                        }
-                        break;
-                    case 8:
-                        if (gpsData.ubloxUsePVT) {
-                            gpsData.state_position++;
-                        } else {
-                           ubloxSetMessageRate(CLASS_NAV, MSG_POSLLH, 1); // set POSLLH MSG rate
-                        }
-                        break;
-                    case 9:
-                        if (gpsData.ubloxUsePVT) {
-                            gpsData.state_position++;
-                        } else {
-                            ubloxSetMessageRate(CLASS_NAV, MSG_STATUS, 1); // set STATUS MSG rate
-                        }
-                        break;
-                    case 10:
-                        if (gpsData.ubloxUsePVT) {
-                            gpsData.state_position++;
-                        } else {
-                            ubloxSetMessageRate(CLASS_NAV, MSG_VELNED, 1); // set VELNED MSG rate
-                        }
-                        break;
-                    case 11:
-                        if (gpsData.ubloxUseSAT) {
-                            ubloxSetMessageRate(CLASS_NAV, MSG_SAT, 5); // set SAT MSG rate (every 5 cycles)
-                        } else {
-                            ubloxSetMessageRate(CLASS_NAV, MSG_SVINFO, 5); // set SVINFO MSG rate (every 5 cycles)
-                        }
-                        break;
-                    case 12:
-                        ubloxSetNavRate(0xC8, 1, 1); // set rate to 5Hz (measurement period: 200ms, navigation rate: 1 cycle)
-                        break;
-                    case 13:
-                        ubloxSetSbas();
-                        break;
-                    case 14:
-                        if ((gpsConfig()->sbasMode == SBAS_NONE) || (gpsConfig()->gps_ublox_use_galileo)) {
-                            ubloxSendPollMessage(MSG_CFG_GNSS);
-                        } else {
-                            gpsSetState(GPS_STATE_RECEIVING_DATA);
-                        }
-                        break;
-                    default:
-                        break;
+                // pace the commands, the module needs some time to apply each one
+                if ((now - gpsData.lastMessageSent) >= GPS_CONFIG_CHANGE_INTERVAL_MS) {
+                    ubloxConfigureStep();
                 }
             }
 
-            switch (gpsData.ackState) {
-                case UBLOX_ACK_IDLE:
-                    break;
-                case UBLOX_ACK_WAITING:
-                    if ((++gpsData.ackTimeoutCounter) == UBLOX_ACK_TIMEOUT_MAX_COUNT) {
-                        gpsSetState(GPS_STATE_LOST_COMMUNICATION);
-                    }
-                    break;
-                case UBLOX_ACK_GOT_ACK:
-                    if (gpsData.state_position == 14) {
-                        // ublox should be initialised, try receiving
-                        gpsSetState(GPS_STATE_RECEIVING_DATA);
-                    } else {
-                        gpsData.state_position++;
-                        gpsData.ackState = UBLOX_ACK_IDLE;
-                    }
-                    break;
-                case UBLOX_ACK_GOT_NACK:
-                    if (gpsData.state_position == 7) { // If we were asking for NAV-PVT...
-                        gpsData.ubloxUsePVT = false;   // ...retry asking for NAV-SOL
-                        gpsData.ackState = UBLOX_ACK_IDLE;
-                    } else {
-                        if (gpsData.state_position == 11) { // If we were asking for NAV-SAT...
-                            gpsData.ubloxUseSAT = false;   // ...retry asking for NAV-SVINFO
-                            gpsData.ackState = UBLOX_ACK_IDLE;
-                        } else {
-                            gpsSetState(GPS_STATE_CONFIGURE);
-                        }
-                    }
-                    break;
-            }
+            ubloxProcessAck();
 
+#if DEBUG_UBLOX_INIT
+            debug[3] = gpsData.platformVersion;
+#endif
             break;
     }
 }
@@ -822,6 +1271,10 @@ void gpsUpdate(timeUs_t currentTimeUs)
             }
             gpsSol.numSat = 0;
             DISABLE_STATE(GPS_FIX);
+#ifdef USE_GPS_UBLOX
+            ubloxResetPlatformInfo();
+            gpsData.tempBaudrateIndex = gpsData.baudrateIndex;
+#endif
             // Don't try to reinitialize MSP/FBUS GPS on timeout
             if (gpsConfig()->provider != GPS_MSP && !gpsUsesFbusTransport()) {
                 gpsSetState(GPS_STATE_INITIALIZING);
@@ -836,15 +1289,11 @@ void gpsUpdate(timeUs_t currentTimeUs)
                     gpsSetState(GPS_STATE_LOST_COMMUNICATION);
 #ifdef USE_GPS_UBLOX
                 } else {
-                    if (gpsConfig()->autoConfig == GPS_AUTOCONFIG_ON) { // Only if autoconfig is enabled
+                    if (gpsConfig()->provider == GPS_UBLOX && gpsConfig()->autoConfig == GPS_AUTOCONFIG_ON) { // Only if UBLOX + autoconfig is enabled
                         switch (gpsData.state_position) {
                             case 0:
                                 if (!isConfiguratorConnected()) {
-                                    if (gpsData.ubloxUseSAT) {
-                                        ubloxSetMessageRate(CLASS_NAV, MSG_SAT, 0); // disable SAT MSG
-                                    } else {
-                                        ubloxSetMessageRate(CLASS_NAV, MSG_SVINFO, 0); // disable SVINFO MSG
-                                    }
+                                    ubloxSetSatInfoRate(0); // disable SAT/SVINFO MSG
                                     gpsData.state_position = 1;
                                 }
                                 break;
@@ -859,11 +1308,7 @@ void gpsUpdate(timeUs_t currentTimeUs)
                                 break;
                             case 2:
                                 if (isConfiguratorConnected()) {
-                                    if (gpsData.ubloxUseSAT) {
-                                        ubloxSetMessageRate(CLASS_NAV, MSG_SAT, 5); // set SAT MSG rate (every 5 cycles)
-                                    } else {
-                                        ubloxSetMessageRate(CLASS_NAV, MSG_SVINFO, 5); // set SVINFO MSG rate (every 5 cycles)
-                                    }
+                                    ubloxSetSatInfoRate(5); // set SAT/SVINFO MSG rate (every 5 cycles)
                                     gpsData.state_position = 0;
                                 }
                                 break;
@@ -1439,9 +1884,8 @@ static bool _new_speed;
 //15:17:55  R -> UBX NAV,  Size 100,  'Navigation'
 //15:17:55  R -> UBX NAV-SVINFO,  Size 328,  'Satellite Status and Information'
 
-// from the UBlox9 document, the largest payout we receive is the NAV-SAT and the payload size
-// is calculated as 8 + 12*numCh.  numCh in the case of a M9N is 42.
-#define UBLOX_PAYLOAD_SIZE (8 + 12 * 42)
+// Largest payload we receive is NAV-SAT (8 + 12*numSvs). Size for up to 64 SVs (M9/M10 multi-GNSS).
+#define UBLOX_PAYLOAD_SIZE (8 + 12 * 64)
 
 
 // Receive buffer
@@ -1455,6 +1899,7 @@ static union {
     ubx_nav_sat sat;
     ubx_cfg_gnss gnss;
     ubx_ack ack;
+    ubx_mon_ver mon_ver;
     uint8_t bytes[UBLOX_PAYLOAD_SIZE];
 } _buffer;
 
@@ -1467,14 +1912,93 @@ void _update_checksum(uint8_t *data, uint8_t len, uint8_t *ck_a, uint8_t *ck_b)
     }
 }
 
+static const uint32_t ubloxHwVersionMap[UBX_VERSION_COUNT] = {
+    [UBX_VERSION_UNDEF] = 0xFFFFFFFF,
+    [UBX_VERSION_M5]    = 0x00040005,
+    [UBX_VERSION_M6]    = 0x00040007,
+    [UBX_VERSION_M7]    = 0x00070000,
+    [UBX_VERSION_M8]    = 0x00080000,
+    [UBX_VERSION_M9]    = 0x00190000,
+    [UBX_VERSION_M10]   = 0x000A0000,
+};
+
+static const char * const ubloxVersionNames[UBX_VERSION_COUNT] = {
+    [UBX_VERSION_UNDEF] = "UNKNOWN",
+    [UBX_VERSION_M5]    = "M5",
+    [UBX_VERSION_M6]    = "M6",
+    [UBX_VERSION_M7]    = "M7",
+    [UBX_VERSION_M8]    = "M8",
+    [UBX_VERSION_M9]    = "M9",
+    [UBX_VERSION_M10]   = "M10",
+};
+
+const char *gpsGetUbloxVersionStr(void)
+{
+    if (gpsData.platformVersion < UBX_VERSION_COUNT) {
+        return ubloxVersionNames[gpsData.platformVersion];
+    }
+    return ubloxVersionNames[UBX_VERSION_UNDEF];
+}
+
+static void ubloxHandleMonVer(void)
+{
+    // Accept MON-VER during baud rate detection (INITIALIZING) or fallback detection (CONFIGURE)
+    if (gpsData.platformVersion != UBX_VERSION_UNDEF
+        || (gpsData.state != GPS_STATE_INITIALIZING && gpsData.state != GPS_STATE_CONFIGURE)
+        || _payload_length < sizeof(ubx_mon_ver)) {
+        return;
+    }
+
+    ubloxVersion_e version = UBX_VERSION_UNDEF;
+    char text[31];
+
+    memcpy(text, _buffer.mon_ver.hwVersion, sizeof(_buffer.mon_ver.hwVersion));
+    text[sizeof(_buffer.mon_ver.hwVersion)] = '\0';
+    const uint32_t hw = strtoul(text, NULL, 16);
+
+    for (unsigned i = UBX_VERSION_M5; i < UBX_VERSION_COUNT; i++) {
+        if (hw == ubloxHwVersionMap[i]) {
+            version = (ubloxVersion_e) i;
+            break;
+        }
+    }
+
+    if (version == UBX_VERSION_UNDEF) {
+        // Unknown hwVersion (clones, new parts): fall back to the protocol version in the extension strings
+        for (uint16_t offset = sizeof(ubx_mon_ver); (offset + 30) <= _payload_length; offset += 30) {
+            memcpy(text, &_buffer.bytes[offset], 30);
+            text[30] = '\0';
+            if (strncmp(text, "PROTVER=", 8) == 0) {
+                const uint32_t protVer = strtoul(&text[8], NULL, 10);
+                if (protVer >= 34) {
+                    version = UBX_VERSION_M10;
+                } else if (protVer >= 32) {
+                    version = UBX_VERSION_M9;
+                }
+                break;
+            }
+        }
+    }
+
+    gpsData.platformVersion = version;
+    gpsData.ubloxM7orAbove = (version >= UBX_VERSION_M7);
+    gpsData.ubloxM8orAbove = (version >= UBX_VERSION_M8);
+    gpsData.ubloxM9orAbove = (version >= UBX_VERSION_M9);
+
+    if (version != UBX_VERSION_UNDEF) {
+        gpsData.ubloxUsePVT = gpsData.ubloxM7orAbove;
+        gpsData.ubloxUseSAT = gpsData.ubloxM8orAbove;
+    }
+}
+
 static bool UBLOX_parse_gps(void)
 {
     uint32_t i;
 
     *gpsPacketLogChar = LOG_IGNORED;
 
-    switch (_msg_id) {
-    case MSG_POSLLH:
+    switch (UBX_CLSMSG(_class, _msg_id)) {
+    case UBX_CLSMSG(CLASS_NAV, MSG_POSLLH):
         *gpsPacketLogChar = LOG_UBLOX_POSLLH;
         //i2c_dataset.time                = _buffer.posllh.time;
         gpsSol.llh.lon = _buffer.posllh.longitude;
@@ -1483,13 +2007,13 @@ static bool UBLOX_parse_gps(void)
         gpsSetFixState(next_fix);
         _new_position = true;
         break;
-    case MSG_STATUS:
+    case UBX_CLSMSG(CLASS_NAV, MSG_STATUS):
         *gpsPacketLogChar = LOG_UBLOX_STATUS;
         next_fix = (_buffer.status.fix_status & NAV_STATUS_FIX_VALID) && (_buffer.status.fix_type == FIX_3D);
         if (!next_fix)
             DISABLE_STATE(GPS_FIX);
         break;
-    case MSG_SOL:
+    case UBX_CLSMSG(CLASS_NAV, MSG_SOL):
         *gpsPacketLogChar = LOG_UBLOX_SOL;
         next_fix = (_buffer.solution.fix_status & NAV_STATUS_FIX_VALID) && (_buffer.solution.fix_type == FIX_3D);
         if (!next_fix)
@@ -1505,14 +2029,14 @@ static bool UBLOX_parse_gps(void)
         }
 #endif
         break;
-    case MSG_VELNED:
+    case UBX_CLSMSG(CLASS_NAV, MSG_VELNED):
         *gpsPacketLogChar = LOG_UBLOX_VELNED;
         gpsSol.speed3d = _buffer.velned.speed_3d;       // cm/s
         gpsSol.groundSpeed = _buffer.velned.speed_2d;    // cm/s
         gpsSol.groundCourse = (uint16_t) (_buffer.velned.heading_2d / 10000);     // Heading 2D deg * 100000 rescaled to deg * 10
         _new_speed = true;
         break;
-    case MSG_PVT:
+    case UBX_CLSMSG(CLASS_NAV, MSG_PVT):
         *gpsPacketLogChar = LOG_UBLOX_SOL;
         next_fix = (_buffer.pvt.flags & NAV_STATUS_FIX_VALID) && (_buffer.pvt.fixType == FIX_3D);
         gpsSol.llh.lon = _buffer.pvt.lon;
@@ -1541,7 +2065,7 @@ static bool UBLOX_parse_gps(void)
         }
 #endif
         break;
-    case MSG_SVINFO:
+    case UBX_CLSMSG(CLASS_NAV, MSG_SVINFO):
         *gpsPacketLogChar = LOG_UBLOX_SVINFO;
         GPS_numCh = _buffer.svinfo.numCh;
         // If we're getting NAV-SVINFO is because we're dealing with an old receiver that does not support NAV-SAT, so we'll only
@@ -1562,7 +2086,7 @@ static bool UBLOX_parse_gps(void)
         }
         GPS_svInfoReceivedCount++;
         break;
-    case MSG_SAT:
+    case UBX_CLSMSG(CLASS_NAV, MSG_SAT):
         *gpsPacketLogChar = LOG_UBLOX_SVINFO; // The logger won't show this is NAV-SAT instead of NAV-SVINFO
         GPS_numCh = _buffer.sat.numSvs;
         // We can receive here upto GPS_SV_MAXSATS_M9N channels, but since the majority of receivers currently in use are M8N or older,
@@ -1589,7 +2113,7 @@ static bool UBLOX_parse_gps(void)
         GPS_numCh = GPS_SV_MAXSATS_M8N;
         GPS_svInfoReceivedCount++;
         break;
-    case MSG_CFG_GNSS:
+    case UBX_CLSMSG(CLASS_CFG, MSG_CFG_GNSS):
         {
             bool isSBASenabled = false;
             bool isM8NwithDefaultConfig = false;
@@ -1628,12 +2152,16 @@ static bool UBLOX_parse_gps(void)
             ubloxSendConfigMessage(&tx_buffer, MSG_CFG_GNSS, messageSize);
         }
         break;
-    case MSG_ACK_ACK:
+    case UBX_CLSMSG(CLASS_MON, MSG_MON_VER):
+        *gpsPacketLogChar = LOG_UBLOX_MONVER;
+        ubloxHandleMonVer();
+        break;
+    case UBX_CLSMSG(CLASS_ACK, MSG_ACK_ACK):
         if ((gpsData.ackState == UBLOX_ACK_WAITING) && (_buffer.ack.msgId == gpsData.ackWaitingMsgId)) {
             gpsData.ackState = UBLOX_ACK_GOT_ACK;
         }
         break;
-    case MSG_ACK_NACK:
+    case UBX_CLSMSG(CLASS_ACK, MSG_ACK_NACK):
         if ((gpsData.ackState == UBLOX_ACK_WAITING) && (_buffer.ack.msgId == gpsData.ackWaitingMsgId)) {
             gpsData.ackState = UBLOX_ACK_GOT_NACK;
         }
@@ -1664,7 +2192,8 @@ static bool gpsNewFrameUBLOX(uint8_t data)
             break;
         case 1: // Sync char 2 (0x62)
             if (PREAMBLE2 != data) {
-                _step = 0;
+                // a repeated preamble 1 may be the real start of a frame
+                _step = (PREAMBLE1 == data) ? 1 : 0;
                 break;
             }
             _step++;
@@ -1695,7 +2224,11 @@ static bool gpsNewFrameUBLOX(uint8_t data)
     debug[3] = _payload_length;
 #endif
             if (_payload_length > UBLOX_PAYLOAD_SIZE) {
-                _skip_packet = true;
+                // Corrupted header. Swallowing up to 64KB of "payload" would blind the parser for seconds,
+                // so drop the frame and look for the next preamble right away.
+                gpsData.errors++;
+                _step = (PREAMBLE1 == data) ? 1 : 0;
+                break;
             }
             _payload_counter = 0;   // prepare to receive payload
             if (_payload_length == 0) {
@@ -1712,11 +2245,15 @@ static bool gpsNewFrameUBLOX(uint8_t data)
             }
             break;
         case 7:
-            _step++;
             if (_ck_a != data) {
-                _skip_packet = true;          // bad checksum
+                // bad checksum: resync immediately, the next frame may already have started
+                shiftPacketLog();
+                *gpsPacketLogChar = LOG_ERROR;
                 gpsData.errors++;
+                _step = (PREAMBLE1 == data) ? 1 : 0;
+                break;
             }
+            _step++;
             break;
         case 8:
             _step = 0;
@@ -1726,6 +2263,9 @@ static bool gpsNewFrameUBLOX(uint8_t data)
             if (_ck_b != data) {
                 *gpsPacketLogChar = LOG_ERROR;
                 gpsData.errors++;
+                if (PREAMBLE1 == data) {
+                    _step = 1;
+                }
                 break;              // bad checksum
             }
 
diff --git a/src/main/io/gps.h b/src/main/io/gps.h
index f82b46722..10841bede 100644
--- a/src/main/io/gps.h
+++ b/src/main/io/gps.h
@@ -50,6 +50,18 @@ typedef struct gpsSolutionData_s {
     uint8_t numSat;
 } gpsSolutionData_t;
 
+// u-blox module generation, detected with UBX-MON-VER
+typedef enum {
+    UBX_VERSION_UNDEF = 0,
+    UBX_VERSION_M5,
+    UBX_VERSION_M6,
+    UBX_VERSION_M7,
+    UBX_VERSION_M8,
+    UBX_VERSION_M9,
+    UBX_VERSION_M10,
+    UBX_VERSION_COUNT
+} ubloxVersion_e;
+
 typedef struct gpsData_s {
     uint32_t errors;                // gps error counter - crc error/lost of data/sync etc..
     uint32_t timeouts;
@@ -66,6 +78,18 @@ typedef struct gpsData_s {
     ubloxAckState_e ackState;
     bool ubloxUsePVT;
     bool ubloxUseSAT;
+
+#ifdef USE_GPS_UBLOX
+    uint8_t tempBaudrateIndex;      // baud rate index currently being probed during detection
+    uint32_t lastMessageSent;       // time the last UBX command was sent (millis)
+    uint8_t platformVersion;        // ubloxVersion_e
+    bool ubloxM7orAbove;            // NAV-PVT capable
+    bool ubloxM8orAbove;            // NAV-SAT capable
+    bool ubloxM9orAbove;            // CFG-VALSET interface (M9, M10)
+    uint8_t monVerTries;            // MON-VER polls sent
+    uint8_t updateRateHz;           // navigation rate programmed into the module
+    uint16_t nackCount;             // UBX commands refused by the module (debug)
+#endif
 } gpsData_t;
 
 #define GPS_PACKET_LOG_ENTRY_COUNT 21 // To make this useful we should log as many packets as we can fit characters a single line of a OLED display.
@@ -134,6 +158,9 @@ void gpsUpdate(timeUs_t currentTimeUs);
 bool gpsNewFrame(uint8_t c);
 bool gpsIsHealthy(void); // Check for healthy communications
 bool gpsUsesFbusTransport(void);
+#ifdef USE_GPS_UBLOX
+const char *gpsGetUbloxVersionStr(void);
+#endif
 struct serialPort_s;
 void gpsEnablePassthrough(struct serialPort_s *gpsPassthroughPort);
 void onGpsNewData(void);
```
