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

#include <stdbool.h>
#include <stdint.h>
#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "platform.h"

#ifdef USE_GPS

#include "build/build_config.h"
#include "build/debug.h"

#include "common/axis.h"
#include "common/gps_conversion.h"
#include "common/maths.h"
#include "common/utils.h"

#include "config/feature.h"

#include "drivers/light_led.h"
#include "drivers/time.h"

#include "io/beeper.h"
#include "io/dashboard.h"
#include "io/gps.h"
#include "io/serial.h"

#include "config/config.h"
#include "fc/runtime_config.h"

#include "flight/imu.h"
#include "flight/pid.h"
#include "flight/gps_rescue.h"

#include "scheduler/scheduler.h"

#include "sensors/sensors.h"

#define LOG_ERROR        '?'
#define LOG_IGNORED      '!'
#define LOG_SKIPPED      '>'
#define LOG_NMEA_GGA     'g'
#define LOG_NMEA_RMC     'r'
#define LOG_UBLOX_SOL    'O'
#define LOG_UBLOX_STATUS 'S'
#define LOG_UBLOX_SVINFO 'I'
#define LOG_UBLOX_POSLLH 'P'
#define LOG_UBLOX_VELNED 'V'
#define LOG_UBLOX_MONVER 'M'

#define DEBUG_SERIAL_BAUD  0 // set to 1 to debug serial port baud config (/100)
#define DEBUG_UBLOX_INIT   0 // set to 1 to debug ublox initialization
#define DEBUG_UBLOX_FRAMES 0 // set to 1 to debug ublox received frames

char gpsPacketLog[GPS_PACKET_LOG_ENTRY_COUNT];
static char *gpsPacketLogChar = gpsPacketLog;
// **********************
// GPS
// **********************
int32_t GPS_home[2];
uint16_t GPS_distanceToHome;        // distance to home point in meters
int16_t GPS_directionToHome;        // direction to home or hol point in degrees
uint32_t GPS_distanceFlownInCm;     // distance flown since armed in centimeters
int16_t GPS_verticalSpeedInCmS;     // vertical speed in cm/s
float dTnav;             // Delta Time in milliseconds for navigation computations, updated with every good GPS read
int16_t nav_takeoff_bearing;

#define GPS_DISTANCE_FLOWN_MIN_SPEED_THRESHOLD_CM_S 15 // 5.4Km/h 3.35mph

gpsSolutionData_t gpsSol;
uint32_t GPS_packetCount = 0;
uint32_t GPS_svInfoReceivedCount = 0; // SV = Space Vehicle, counter increments each time SV info is received.
uint8_t GPS_update = 0;             // toogle to distinct a GPS position update (directly or via MSP)

uint8_t GPS_numCh;                              // Details on numCh/svinfo in gps.h
uint8_t GPS_svinfo_chn[GPS_SV_MAXSATS_M8N];
uint8_t GPS_svinfo_svid[GPS_SV_MAXSATS_M8N];
uint8_t GPS_svinfo_quality[GPS_SV_MAXSATS_M8N];
uint8_t GPS_svinfo_cno[GPS_SV_MAXSATS_M8N];

// GPS timeout for wrong baud rate/disconnection/etc in milliseconds (default 2.5second)
#define GPS_TIMEOUT (2500)
// How many entries in gpsInitData array below
#define GPS_INIT_ENTRIES (GPS_BAUDRATE_MAX + 1)
#define GPS_BAUDRATE_CHANGE_DELAY (200)
// Timeout for waiting for an ACK/NAK from the module
#define UBLOX_ACK_TIMEOUT_MS            (150)
// Consecutive missing ACKs before the link is declared dead (a single lost ACK is tolerated)
#define UBLOX_ACK_MAX_TIMEOUTS          (4)
// Active baud rate detection via MON-VER (Betaflight 4.5 approach)
#define UBLOX_BAUD_DETECT_INTERVAL_MS   (330)
#define UBLOX_BAUD_DETECT_TRIES         (3)
// Time to wait after the baud rate switch before talking UBX (M8 and older need up to ~1s, M10 ~200ms)
#define UBLOX_BAUD_SETTLE_MS            (500)
// Time to wait after entering the CONFIGURE state before the first command
#define UBLOX_CONFIG_SETTLE_MS          (500)
// Minimum time between two configuration commands
#define GPS_CONFIG_CHANGE_INTERVAL_MS   (60)
// MON-VER fallback retry interval and number of attempts in CONFIGURE state
#define UBLOX_MONVER_RETRY_MS           (330)
#define UBLOX_MONVER_MAX_TRIES          (5)

static serialPort_t *gpsPort;

typedef struct gpsInitData_s {
    uint8_t index;
    uint8_t baudrateIndex; // see baudRate_e
    const char *ubx;
    const char *mtk;
} gpsInitData_t;

// NMEA will cycle through these until valid data is received
static const gpsInitData_t gpsInitData[] = {
    { GPS_BAUDRATE_115200,  BAUD_115200, "$PUBX,41,1,0003,0001,115200,0*1E\r\n", "$PMTK251,115200*1F\r\n" },
    { GPS_BAUDRATE_57600,    BAUD_57600, "$PUBX,41,1,0003,0001,57600,0*2D\r\n", "$PMTK251,57600*2C\r\n" },
    { GPS_BAUDRATE_38400,    BAUD_38400, "$PUBX,41,1,0003,0001,38400,0*26\r\n", "$PMTK251,38400*27\r\n" },
    { GPS_BAUDRATE_19200,    BAUD_19200, "$PUBX,41,1,0003,0001,19200,0*23\r\n", "$PMTK251,19200*22\r\n" },
    // 9600 is not enough for 5Hz updates - leave for compatibility to dumb NMEA that only runs at this speed
    { GPS_BAUDRATE_9600,      BAUD_9600, "$PUBX,41,1,0003,0001,9600,0*16\r\n", "" }
};

#define GPS_INIT_DATA_ENTRY_COUNT (sizeof(gpsInitData) / sizeof(gpsInitData[0]))

#define DEFAULT_BAUD_RATE_INDEX 0

#ifdef USE_GPS_UBLOX
enum {
    PREAMBLE1 = 0xB5,
    PREAMBLE2 = 0x62,
    CLASS_NAV = 0x01,
    CLASS_ACK = 0x05,
    CLASS_CFG = 0x06,
    CLASS_MON = 0x0A,
    MSG_ACK_NACK = 0x00,
    MSG_ACK_ACK = 0x01,
    MSG_POSLLH = 0x2,
    MSG_STATUS = 0x3,
    MSG_SOL = 0x6,
    MSG_PVT = 0x7,
    MSG_VELNED = 0x12,
    MSG_SVINFO = 0x30,
    MSG_SAT = 0x35,
    MSG_CFG_MSG = 0x1,
    MSG_CFG_PRT = 0x00,
    MSG_CFG_RATE = 0x08,
    MSG_CFG_SET_RATE = 0x01,
    MSG_CFG_SBAS = 0x16,
    MSG_CFG_NAV_SETTINGS = 0x24,
    MSG_CFG_PMS = 0x86,
    MSG_CFG_VALSET = 0x8A,
    MSG_CFG_GNSS = 0x3E,
    MSG_MON_VER = 0x04
} ubx_protocol_bytes;

// The message id alone is not unique, always dispatch on class + id
#define UBX_CLSMSG(cls, id)     ((((uint16_t)(cls)) << 8) | (uint16_t)(id))

// CFG-VALSET (M9/M10) configuration key IDs
typedef enum {
    CFG_RATE_MEAS = 0x30210001,                 // U2
    CFG_RATE_NAV = 0x30210002,                  // U2
    CFG_RATE_TIMEREF = 0x20210003,              // E1
    CFG_NAVSPG_UTCSTANDARD = 0x2011001c,        // E1
    CFG_NAVSPG_DYNMODEL = 0x20110021,           // E1
    CFG_SBAS_USE_RANGING = 0x10360003,          // L
    CFG_SBAS_USE_DIFFCORR = 0x10360004,         // L
    CFG_SBAS_USE_INTEGRITY = 0x10360005,        // L
    CFG_SBAS_PRNSCANMASK = 0x50360006,          // X8
    CFG_SIGNAL_SBAS_ENA = 0x10310020,           // L
    CFG_SIGNAL_GAL_ENA = 0x10310021,            // L
    CFG_PM_OPERATEMODE = 0x20d00001,            // E1
    CFG_MSGOUT_NMEA_ID_VTG_UART1 = 0x209100b1,  // U1
    CFG_MSGOUT_NMEA_ID_GSV_UART1 = 0x209100c5,  // U1
    CFG_MSGOUT_NMEA_ID_GLL_UART1 = 0x209100ca,  // U1
    CFG_MSGOUT_NMEA_ID_GGA_UART1 = 0x209100bb,  // U1
    CFG_MSGOUT_NMEA_ID_GSA_UART1 = 0x209100c0,  // U1
    CFG_MSGOUT_NMEA_ID_RMC_UART1 = 0x209100ac,  // U1
    CFG_MSGOUT_UBX_NAV_PVT_UART1 = 0x20910007,  // U1
    CFG_MSGOUT_UBX_NAV_SAT_UART1 = 0x20910016,  // U1
} ubxValKey_e;

#define UBX_VAL_LAYER_RAM       0x01
#define UBLOX_VALSET_MAX_SIZE   64

#define UBX_POWER_MODE_FULL     0x00

#define SBAS_SEARCH_ALL         0x0
#define SBAS_SEARCH_PRN(prn)    (1ULL << ((prn) - 120))

#define UBLOX_MODE_ENABLED    0x1
#define UBLOX_MODE_TEST       0x2

#define UBLOX_USAGE_RANGE     0x1
#define UBLOX_USAGE_DIFFCORR  0x2
#define UBLOX_USAGE_INTEGRITY 0x4

#define UBLOX_GNSS_ENABLE     0x1
#define UBLOX_GNSS_DEFAULT_SIGCFGMASK 0x10000

#define UBLOX_DYNMODE_PEDESTRIAN  3
#define UBLOX_DYNMODE_AIRBORNE_1G 6
#define UBLOX_DYNMODE_AIRBORNE_4G 8

typedef struct {
    uint8_t preamble1;
    uint8_t preamble2;
    uint8_t msg_class;
    uint8_t msg_id;
    uint16_t length;
} ubx_header;

typedef struct {
    uint8_t gnssId;
    uint8_t resTrkCh;
    uint8_t maxTrkCh;
    uint8_t reserved1;
    uint32_t flags;
} ubx_configblock;

typedef struct {
    uint8_t msgClass;
    uint8_t msgID;
} ubx_poll_msg;

typedef struct {
    uint8_t msgClass;
    uint8_t msgID;
    uint8_t rate;
} ubx_cfg_msg;

typedef struct {
    uint16_t measRate;
    uint16_t navRate;
    uint16_t timeRef;
} ubx_cfg_rate;

typedef struct {
    uint8_t mode;
    uint8_t usage;
    uint8_t maxSBAS;
    uint8_t scanmode2;
    uint32_t scanmode1;
} ubx_cfg_sbas;

typedef struct {
    uint8_t msgVer;
    uint8_t numTrkChHw;
    uint8_t numTrkChUse;
    uint8_t numConfigBlocks;
    ubx_configblock configblocks[7];
} ubx_cfg_gnss;

typedef struct {
    uint16_t mask;
    uint8_t dynModel;
    uint8_t fixMode;
    int32_t fixedAlt;
    uint32_t fixedAltVar;
    int8_t minElev;
    uint8_t drLimit;
    uint16_t pDOP;
    uint16_t tDOP;
    uint16_t pAcc;
    uint16_t tAcc;
    uint8_t staticHoldThresh;
    uint8_t dgnssTimeout;
    uint8_t cnoThreshNumSVs;
    uint8_t cnoThresh;
    uint8_t reserved0[2];
    uint16_t staticHoldMaxDist;
    uint8_t utcStandard;
    uint8_t reserved1[5];
} ubx_cfg_nav5;

typedef struct {
    uint8_t version;
    uint8_t layer;
    uint8_t reserved[2];
    uint8_t cfgData[UBLOX_VALSET_MAX_SIZE];
} ubx_cfg_valset;

typedef struct {
    uint8_t version;
    uint8_t powerSetupValue;
    uint16_t period;
    uint16_t onTime;
    uint8_t reserved1[2];
} ubx_cfg_pms;

typedef struct {
    char swVersion[30];
    char hwVersion[10];
    // followed by n * 30 byte extension strings
} ubx_mon_ver;

typedef union {
    ubx_poll_msg poll_msg;
    ubx_cfg_msg cfg_msg;
    ubx_cfg_rate cfg_rate;
    ubx_cfg_nav5 cfg_nav5;
    ubx_cfg_sbas cfg_sbas;
    ubx_cfg_gnss cfg_gnss;
    ubx_cfg_valset cfg_valset;
    ubx_cfg_pms cfg_pms;
} ubx_payload;

typedef struct {
    ubx_header header;
    ubx_payload payload;
} __attribute__((packed)) ubx_message;

#endif // USE_GPS_UBLOX

typedef enum {
    GPS_STATE_UNKNOWN,
    GPS_STATE_INITIALIZING,
    GPS_STATE_INITIALIZED,
    GPS_STATE_CHANGE_BAUD,
    GPS_STATE_CONFIGURE,
    GPS_STATE_RECEIVING_DATA,
    GPS_STATE_LOST_COMMUNICATION,
    GPS_STATE_COUNT
} gpsState_e;

// Max time to wait for received data
#define GPS_MAX_WAIT_DATA_RX 30

gpsData_t gpsData;

static void shiftPacketLog(void)
{
    uint32_t i;

    for (i = ARRAYLEN(gpsPacketLog) - 1; i > 0 ; i--) {
        gpsPacketLog[i] = gpsPacketLog[i-1];
    }
}

static bool isConfiguratorConnected(void) {
    return (getArmingDisableFlags() & ARMING_DISABLED_MSP);
}

static void gpsNewData(uint16_t c);
#ifdef USE_GPS_NMEA
static bool gpsNewFrameNMEA(char c);
#endif
#ifdef USE_GPS_UBLOX
static bool gpsNewFrameUBLOX(uint8_t data);
#endif

static void gpsSetState(gpsState_e state)
{
    gpsData.lastMessage = millis();
    sensorsClear(SENSOR_GPS);

    gpsData.state = state;
    gpsData.state_position = 0;
    gpsData.state_ts = millis();
    gpsData.ackState = UBLOX_ACK_IDLE;
    gpsData.ackTimeoutCounter = 0;
}

bool gpsUsesFbusTransport(void)
{
#if defined(USE_FBUS_MASTER) || defined(USE_SPORT_MASTER)
    if (gpsConfig()->provider != GPS_FBUS) {
        return false;
    }

    return findSerialPortConfig(FUNCTION_FBUS_MASTER) != NULL
        || findSerialPortConfig(FUNCTION_SPORT_MASTER) != NULL;
#else
    return false;
#endif
}

#ifdef USE_GPS_UBLOX
static void ubloxResetPlatformInfo(void)
{
    gpsData.platformVersion = UBX_VERSION_UNDEF;
    gpsData.ubloxM7orAbove = false;
    gpsData.ubloxM8orAbove = false;
    gpsData.ubloxM9orAbove = false;
    gpsData.ubloxUsePVT = true;
    gpsData.ubloxUseSAT = true;
    gpsData.monVerTries = 0;
}
#endif

void gpsInit(void)
{
    gpsData.baudrateIndex = 0;
    gpsData.errors = 0;
    gpsData.timeouts = 0;
#ifdef USE_GPS_UBLOX
    ubloxResetPlatformInfo();
    gpsData.lastMessageSent = 0;
    gpsData.updateRateHz = 5;
    gpsData.nackCount = 0;
    gpsData.tempBaudrateIndex = 0;
#endif

    memset(gpsPacketLog, 0x00, sizeof(gpsPacketLog));

    // init gpsData structure. if we're not actually enabled, don't bother doing anything else
    gpsSetState(GPS_STATE_UNKNOWN);

    gpsData.lastMessage = millis();

    if (gpsConfig()->provider == GPS_MSP || gpsUsesFbusTransport()) { // no serial port is used when GPS is fed by MSP or FBUS
        gpsSetState(GPS_STATE_INITIALIZED);
        return;
    }

    const serialPortConfig_t *gpsPortConfig = findSerialPortConfig(FUNCTION_GPS);
    if (!gpsPortConfig) {
        return;
    }

    while (gpsInitData[gpsData.baudrateIndex].baudrateIndex != gpsPortConfig->gps_baudrateIndex) {
        gpsData.baudrateIndex++;
        if (gpsData.baudrateIndex >= GPS_INIT_DATA_ENTRY_COUNT) {
            gpsData.baudrateIndex = DEFAULT_BAUD_RATE_INDEX;
            break;
        }
    }
#ifdef USE_GPS_UBLOX
    gpsData.tempBaudrateIndex = gpsData.baudrateIndex;
#endif

    portMode_e mode = MODE_RXTX;
#if defined(GPS_NMEA_TX_ONLY)
    if (gpsConfig()->provider == GPS_NMEA) {
        mode &= ~MODE_TX;
    }
#endif

    // no callback - buffer will be consumed in gpsUpdate()
    gpsPort = openSerialPort(gpsPortConfig->identifier, FUNCTION_GPS, NULL, NULL, baudRates[gpsInitData[gpsData.baudrateIndex].baudrateIndex], mode, SERIAL_NOT_INVERTED);
    if (!gpsPort) {
        return;
    }

    // signal GPS "thread" to initialize when it gets to it
    gpsSetState(GPS_STATE_INITIALIZING);
}

#ifdef USE_GPS_NMEA
void gpsInitNmea(void)
{
#if !defined(GPS_NMEA_TX_ONLY)
    uint32_t now;
#endif
    switch (gpsData.state) {
        case GPS_STATE_INITIALIZING:
#if !defined(GPS_NMEA_TX_ONLY)
           now = millis();
           if (now - gpsData.state_ts < 1000) {
               return;
           }
           gpsData.state_ts = now;
           if (gpsData.state_position < 1) {
               serialSetBaudRate(gpsPort, 4800);
               gpsData.state_position++;
           } else if (gpsData.state_position < 2) {
               // print our FIXED init string for the baudrate we want to be at
               serialPrint(gpsPort, "$PSRF100,1,115200,8,1,0*05\r\n");
               gpsData.state_position++;
           } else {
               // we're now (hopefully) at the correct rate, next state will switch to it
               gpsSetState(GPS_STATE_CHANGE_BAUD);
           }
           break;
#endif
        case GPS_STATE_CHANGE_BAUD:
#if !defined(GPS_NMEA_TX_ONLY)
           now = millis();
           if (now - gpsData.state_ts < 1000) {
               return;
           }
           gpsData.state_ts = now;
           if (gpsData.state_position < 1) {
               serialSetBaudRate(gpsPort, baudRates[gpsInitData[gpsData.baudrateIndex].baudrateIndex]);
               gpsData.state_position++;
           } else if (gpsData.state_position < 2) {
               serialPrint(gpsPort, "$PSRF103,00,6,00,0*23\r\n");
               gpsData.state_position++;
           } else
#else
           {
               serialSetBaudRate(gpsPort, baudRates[gpsInitData[gpsData.baudrateIndex].baudrateIndex]);
           }
#endif
               gpsSetState(GPS_STATE_RECEIVING_DATA);
            break;
    }
}
#endif // USE_GPS_NMEA

#ifdef USE_GPS_UBLOX
static void ubloxSendByteUpdateChecksum(const uint8_t data, uint8_t *checksumA, uint8_t *checksumB)
{
    *checksumA += data;
    *checksumB += *checksumA;
    serialWrite(gpsPort, data);
}

static void ubloxSendDataUpdateChecksum(const uint8_t *data, uint8_t len, uint8_t *checksumA, uint8_t *checksumB)
{
    while (len--) {
        ubloxSendByteUpdateChecksum(*data, checksumA, checksumB);
        data++;
    }
}

static void ubloxSendMessage(const uint8_t *data, uint8_t len)
{
    uint8_t checksumA = 0, checksumB = 0;
    serialWrite(gpsPort, data[0]);
    serialWrite(gpsPort, data[1]);
    ubloxSendDataUpdateChecksum(&data[2], len - 2, &checksumA, &checksumB);
    serialWrite(gpsPort, checksumA);
    serialWrite(gpsPort, checksumB);

    // Save state for ACK waiting
    gpsData.ackWaitingMsgId = data[3]; //save message id for ACK
    gpsData.ackState = UBLOX_ACK_WAITING;
    gpsData.lastMessageSent = millis();
}

static void ubloxSendConfigMessage(ubx_message *message, uint8_t msg_id, uint8_t length)
{
    message->header.preamble1 = PREAMBLE1;
    message->header.preamble2 = PREAMBLE2;
    message->header.msg_class = CLASS_CFG;
    message->header.msg_id = msg_id;
    message->header.length = length;
    ubloxSendMessage((const uint8_t *) message, length + 6);
}

static void ubloxSendClassPollMessage(uint8_t msg_class, uint8_t msg_id)
{
    ubx_message tx_buffer;
    tx_buffer.header.preamble1 = PREAMBLE1;
    tx_buffer.header.preamble2 = PREAMBLE2;
    tx_buffer.header.msg_class = msg_class;
    tx_buffer.header.msg_id = msg_id;
    tx_buffer.header.length = 0;
    ubloxSendMessage((const uint8_t *) &tx_buffer, 6);
}

static void ubloxSendPollMessage(uint8_t msg_id)
{
    ubloxSendClassPollMessage(CLASS_CFG, msg_id);
}

// ---------------------------------------------------------------------------
// UBX-CFG-VALSET helpers (u-blox M9 / M10 configuration interface)
// ---------------------------------------------------------------------------

static uint8_t ubloxValSize(uint32_t key)
{
    // bits 30..28 of the key ID hold the value size class
    switch ((key >> 28) & 0x07) {
    case 1:
    case 2:
        return 1;
    case 3:
        return 2;
    case 4:
        return 4;
    case 5:
        return 8;
    default:
        return 0;
    }
}

static void ubloxValSetInit(ubx_message *msg, uint8_t *offset)
{
    memset(&msg->payload.cfg_valset, 0, sizeof(ubx_cfg_valset));
    msg->payload.cfg_valset.layer = UBX_VAL_LAYER_RAM;
    *offset = 0;
}

static bool ubloxValSetAdd(ubx_message *msg, uint8_t *offset, uint32_t key, uint64_t value)
{
    const uint8_t size = ubloxValSize(key);

    if (size == 0 || (*offset + 4 + size) > UBLOX_VALSET_MAX_SIZE) {
        return false;
    }

    uint8_t *p = &msg->payload.cfg_valset.cfgData[*offset];
    for (uint8_t i = 0; i < 4; i++) {
        p[i] = (uint8_t)(key >> (8 * i));
    }
    for (uint8_t i = 0; i < size; i++) {
        p[4 + i] = (uint8_t)(value >> (8 * i));
    }

    *offset += 4 + size;
    return true;
}

static void ubloxValSetSend(ubx_message *msg, uint8_t offset)
{
    ubloxSendConfigMessage(msg, MSG_CFG_VALSET, offsetof(ubx_cfg_valset, cfgData) + offset);
}

static void ubloxValSetSingle(uint32_t key, uint64_t value)
{
    ubx_message tx_buffer;
    uint8_t offset;

    ubloxValSetInit(&tx_buffer, &offset);
    ubloxValSetAdd(&tx_buffer, &offset, key, value);
    ubloxValSetSend(&tx_buffer, offset);
}

// ---------------------------------------------------------------------------
// Version aware configuration commands
// ---------------------------------------------------------------------------

static uint8_t ubloxDynModel(bool airborne)
{
    if (!airborne) {
        return UBLOX_DYNMODE_PEDESTRIAN;
    }
#if defined(GPS_UBLOX_MODE_AIRBORNE_1G)
    return UBLOX_DYNMODE_AIRBORNE_1G;
#else
    return UBLOX_DYNMODE_AIRBORNE_4G;
#endif
}

static void ubloxSendNAV5Message(bool airborne)
{
    ubx_message tx_buffer;

    if (gpsData.ubloxM9orAbove) {
        // M9/M10: legacy CFG-NAV5 is deprecated, use CFG-VALSET instead
        uint8_t offset;
        ubloxValSetInit(&tx_buffer, &offset);
        ubloxValSetAdd(&tx_buffer, &offset, CFG_NAVSPG_DYNMODEL, ubloxDynModel(airborne));
        ubloxValSetAdd(&tx_buffer, &offset, CFG_NAVSPG_UTCSTANDARD, 0); // auto
        ubloxValSetSend(&tx_buffer, offset);
        return;
    }

    memset(&tx_buffer, 0, sizeof(tx_buffer));
    tx_buffer.payload.cfg_nav5.mask = 0xFFFF;
    tx_buffer.payload.cfg_nav5.dynModel = ubloxDynModel(airborne);
    tx_buffer.payload.cfg_nav5.fixMode = 3;
    tx_buffer.payload.cfg_nav5.fixedAlt = 0;
    tx_buffer.payload.cfg_nav5.fixedAltVar = 10000;
    tx_buffer.payload.cfg_nav5.minElev = 5;
    tx_buffer.payload.cfg_nav5.drLimit = 0;
    tx_buffer.payload.cfg_nav5.pDOP = 250;
    tx_buffer.payload.cfg_nav5.tDOP = 250;
    tx_buffer.payload.cfg_nav5.pAcc = 100;
    tx_buffer.payload.cfg_nav5.tAcc = 300;
    tx_buffer.payload.cfg_nav5.staticHoldThresh = 0;
    tx_buffer.payload.cfg_nav5.dgnssTimeout = 60;
    tx_buffer.payload.cfg_nav5.cnoThreshNumSVs = 0;
    tx_buffer.payload.cfg_nav5.cnoThresh = 0;
    tx_buffer.payload.cfg_nav5.staticHoldMaxDist = 200;
    tx_buffer.payload.cfg_nav5.utcStandard = 0;

    ubloxSendConfigMessage(&tx_buffer, MSG_CFG_NAV_SETTINGS, sizeof(ubx_cfg_nav5));
}

// Legacy CFG-MSG (M5..M8)
static void ubloxSetMessageRate(uint8_t messageClass, uint8_t messageID, uint8_t rate)
{
    ubx_message tx_buffer;
    tx_buffer.payload.cfg_msg.msgClass = messageClass;
    tx_buffer.payload.cfg_msg.msgID = messageID;
    tx_buffer.payload.cfg_msg.rate = rate;
    ubloxSendConfigMessage(&tx_buffer, MSG_CFG_MSG, sizeof(ubx_cfg_msg));
}

static void ubloxDisableNmeaValSet(void)
{
    ubx_message tx_buffer;
    uint8_t offset;

    ubloxValSetInit(&tx_buffer, &offset);
    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_GGA_UART1, 0);
    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_VTG_UART1, 0);
    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_GSV_UART1, 0);
    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_GLL_UART1, 0);
    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_GSA_UART1, 0);
    ubloxValSetAdd(&tx_buffer, &offset, CFG_MSGOUT_NMEA_ID_RMC_UART1, 0);
    ubloxValSetSend(&tx_buffer, offset);
}

// NAV-SAT / NAV-SVINFO output divisor
static void ubloxSetSatInfoRate(uint8_t divisor)
{
    if (gpsData.ubloxM9orAbove) {
        ubloxValSetSingle(CFG_MSGOUT_UBX_NAV_SAT_UART1, divisor);
    } else if (gpsData.ubloxUseSAT) {
        ubloxSetMessageRate(CLASS_NAV, MSG_SAT, divisor);
    } else {
        ubloxSetMessageRate(CLASS_NAV, MSG_SVINFO, divisor);
    }
}

static void ubloxSetNavRate(uint8_t rateHz, uint16_t navRate, uint8_t timeRef)
{
    const uint16_t measRateMs = 1000 / MAX(rateHz, (uint8_t)1);

    if (gpsData.ubloxM9orAbove) {
        ubx_message tx_buffer;
        uint8_t offset;

        ubloxValSetInit(&tx_buffer, &offset);
        ubloxValSetAdd(&tx_buffer, &offset, CFG_RATE_MEAS, measRateMs);
        ubloxValSetAdd(&tx_buffer, &offset, CFG_RATE_NAV, navRate);
        ubloxValSetAdd(&tx_buffer, &offset, CFG_RATE_TIMEREF, timeRef);
        ubloxValSetSend(&tx_buffer, offset);
    } else {
        ubx_message tx_buffer;
        tx_buffer.payload.cfg_rate.measRate = measRateMs;
        tx_buffer.payload.cfg_rate.navRate = navRate;
        tx_buffer.payload.cfg_rate.timeRef = timeRef;
        ubloxSendConfigMessage(&tx_buffer, MSG_CFG_RATE, sizeof(ubx_cfg_rate));
    }
}

// Safe navigation update rate for the detected module generation and configured UART baud rate
static uint8_t ubloxGetUpdateRateHz(void)
{
    // M9/M10 handle 10 Hz reliably with multi-GNSS; M8 and older stay at 5 Hz (safe with Galileo)
    const uint8_t targetHz = gpsData.ubloxM9orAbove ? 10 : 5;

    // NAV-PVT is 100 bytes; keep the link below ~50% load (10 bits per byte on the wire)
    const uint32_t baud = baudRates[gpsInitData[gpsData.baudrateIndex].baudrateIndex];
    const uint32_t maxByBaud = MAX(baud / 2000U, 1U);

    return (uint8_t) MIN((uint32_t)targetHz, maxByBaud);
}

static void ubloxSetSbas(void)
{
    const bool sbasEnabled = (gpsConfig()->sbasMode != SBAS_NONE);

    if (gpsData.ubloxM9orAbove) {
        ubx_message tx_buffer;
        uint8_t offset;
        uint64_t mask = SBAS_SEARCH_ALL;

        switch (gpsConfig()->sbasMode) {
        case SBAS_EGNOS:
            mask = SBAS_SEARCH_PRN(123) | SBAS_SEARCH_PRN(126) | SBAS_SEARCH_PRN(136);
            break;
        case SBAS_WAAS:
            mask = SBAS_SEARCH_PRN(131) | SBAS_SEARCH_PRN(133) | SBAS_SEARCH_PRN(135) | SBAS_SEARCH_PRN(138);
            break;
        case SBAS_MSAS:
            mask = SBAS_SEARCH_PRN(129) | SBAS_SEARCH_PRN(137);
            break;
        case SBAS_GAGAN:
            mask = SBAS_SEARCH_PRN(127) | SBAS_SEARCH_PRN(128) | SBAS_SEARCH_PRN(132);
            break;
        default:
            break;
        }

        ubloxValSetInit(&tx_buffer, &offset);
        ubloxValSetAdd(&tx_buffer, &offset, CFG_SIGNAL_SBAS_ENA, sbasEnabled);
        ubloxValSetAdd(&tx_buffer, &offset, CFG_SBAS_USE_RANGING, 1);
        ubloxValSetAdd(&tx_buffer, &offset, CFG_SBAS_USE_DIFFCORR, 1);
        ubloxValSetAdd(&tx_buffer, &offset, CFG_SBAS_USE_INTEGRITY, gpsConfig()->sbas_integrity ? 1 : 0);
        ubloxValSetAdd(&tx_buffer, &offset, CFG_SBAS_PRNSCANMASK, mask);
        ubloxValSetSend(&tx_buffer, offset);
        return;
    }

    ubx_message tx_buffer;

    //NOTE: default ublox config for sbas mode is: UBLOX_MODE_ENABLED, test is disabled
    tx_buffer.payload.cfg_sbas.mode = UBLOX_MODE_TEST;
    if (sbasEnabled) {
        tx_buffer.payload.cfg_sbas.mode |= UBLOX_MODE_ENABLED;
    }

    //NOTE: default ublox config for sbas mode is: UBLOX_USAGE_RANGE | UBLOX_USAGE_DIFFCORR, integrity is disabled
    tx_buffer.payload.cfg_sbas.usage = UBLOX_USAGE_RANGE | UBLOX_USAGE_DIFFCORR;
    if (gpsConfig()->sbas_integrity) {
        tx_buffer.payload.cfg_sbas.usage |= UBLOX_USAGE_INTEGRITY;
    }

    tx_buffer.payload.cfg_sbas.maxSBAS = 3;
    tx_buffer.payload.cfg_sbas.scanmode2 = 0;
    switch (gpsConfig()->sbasMode) {
        case SBAS_AUTO:
            tx_buffer.payload.cfg_sbas.scanmode1 = 0;
            break;
        case SBAS_EGNOS:
            tx_buffer.payload.cfg_sbas.scanmode1 = 0x00010048; //PRN123, PRN126, PRN136
            break;
        case SBAS_WAAS:
            tx_buffer.payload.cfg_sbas.scanmode1 = 0x0004A800; //PRN131, PRN133, PRN135, PRN138
            break;
        case SBAS_MSAS:
            tx_buffer.payload.cfg_sbas.scanmode1 = 0x00020200; //PRN129, PRN137
            break;
        case SBAS_GAGAN:
            tx_buffer.payload.cfg_sbas.scanmode1 = 0x00001180; //PRN127, PRN128, PRN132
            break;
        default:
            tx_buffer.payload.cfg_sbas.scanmode1 = 0;
            break;
    }
    ubloxSendConfigMessage(&tx_buffer, MSG_CFG_SBAS, sizeof(ubx_cfg_sbas));
}

// M9/M10: keep factory constellation set, explicitly enable Galileo if requested
static bool ubloxSetGnssValSet(void)
{
    if (!gpsConfig()->gps_ublox_use_galileo) {
        return false;
    }
    ubloxValSetSingle(CFG_SIGNAL_GAL_ENA, 1);
    return true;
}

// Make sure the module is not stuck in a power-save mode (full power gives the best acquisition/tracking)
static bool ubloxSendPowerMode(void)
{
    if (gpsData.ubloxM9orAbove) {
        ubloxValSetSingle(CFG_PM_OPERATEMODE, UBX_POWER_MODE_FULL);
        return true;
    } else if (gpsData.ubloxM8orAbove) {
        ubx_message tx_buffer;
        memset(&tx_buffer, 0, sizeof(tx_buffer));
        tx_buffer.payload.cfg_pms.version = 0;
        tx_buffer.payload.cfg_pms.powerSetupValue = UBX_POWER_MODE_FULL;
        ubloxSendConfigMessage(&tx_buffer, MSG_CFG_PMS, sizeof(ubx_cfg_pms));
        return true;
    }
    return false;       // M7 and below: leave at default
}

// ---------------------------------------------------------------------------
// Configuration state machine
// ---------------------------------------------------------------------------

typedef enum {
    UBLOX_CFG_DETECT_UNIT = 0,  // MON-VER fallback if not already detected during baud probe
    UBLOX_CFG_SLOW_NAV_RATE,    // 1Hz while configuring
    UBLOX_CFG_DISABLE_NMEA,     // M9+: one VALSET
    UBLOX_CFG_NMEA_VTG,         // legacy CFG-MSG
    UBLOX_CFG_NMEA_GSV,
    UBLOX_CFG_NMEA_GLL,
    UBLOX_CFG_NMEA_GGA,
    UBLOX_CFG_NMEA_GSA,
    UBLOX_CFG_NMEA_RMC,
    UBLOX_CFG_NAV_MODEL,
    UBLOX_CFG_POWER_MODE,
    UBLOX_CFG_SBAS,
    UBLOX_CFG_MSG_PVT,
    UBLOX_CFG_MSG_SOL,
    UBLOX_CFG_MSG_POSLLH,
    UBLOX_CFG_MSG_STATUS,
    UBLOX_CFG_MSG_VELNED,
    UBLOX_CFG_MSG_SAT,
    UBLOX_CFG_NAV_RATE,         // final navigation update rate
    UBLOX_CFG_GNSS,
    UBLOX_CFG_COMPLETE,
} ubloxCfgStep_e;

static void ubloxLegacyNavMessage(uint8_t msgId)
{
    // With NAV-PVT in use the older NAV messages are switched off, otherwise they are the data source
    ubloxSetMessageRate(CLASS_NAV, msgId, gpsData.ubloxUsePVT ? 0 : 1);
}

static void ubloxConfigureStep(void)
{
    const bool valset = gpsData.ubloxM9orAbove;
    const uint32_t now = millis();

    switch (gpsData.state_position) {
        case UBLOX_CFG_DETECT_UNIT:
            if (gpsData.platformVersion != UBX_VERSION_UNDEF) {
                gpsData.state_position++;
                break;
            }
            if (gpsData.monVerTries == 0 || (now - gpsData.lastMessageSent) >= UBLOX_MONVER_RETRY_MS) {
                if (gpsData.monVerTries >= UBLOX_MONVER_MAX_TRIES) {
                    // No answer: treat as an unknown (old) module and use the legacy command set
                    gpsData.state_position++;
                    break;
                }
                ubloxSendClassPollMessage(CLASS_MON, MSG_MON_VER);
                gpsData.ackState = UBLOX_ACK_IDLE;      // a poll is answered with data, not with ACK
                gpsData.monVerTries++;
            }
            break;
        case UBLOX_CFG_SLOW_NAV_RATE:
            ubloxSetNavRate(1, 1, 1);
            break;
        case UBLOX_CFG_DISABLE_NMEA:
            if (valset) {
                ubloxDisableNmeaValSet();
            } else {
                gpsData.state_position++;
            }
            break;
        case UBLOX_CFG_NMEA_VTG:
            if (valset) {
                gpsData.state_position = UBLOX_CFG_NAV_MODEL;   // already done by VALSET
            } else {
                ubloxSetMessageRate(0xF0, 0x05, 0); // VTG: Course over ground and Ground speed
            }
            break;
        case UBLOX_CFG_NMEA_GSV:
            ubloxSetMessageRate(0xF0, 0x03, 0); // GSV: GNSS Satellites in View
            break;
        case UBLOX_CFG_NMEA_GLL:
            ubloxSetMessageRate(0xF0, 0x01, 0); // GLL: Latitude and longitude
            break;
        case UBLOX_CFG_NMEA_GGA:
            ubloxSetMessageRate(0xF0, 0x00, 0); // GGA: Global positioning system fix data
            break;
        case UBLOX_CFG_NMEA_GSA:
            ubloxSetMessageRate(0xF0, 0x02, 0); // GSA: GNSS DOP and Active Satellites
            break;
        case UBLOX_CFG_NMEA_RMC:
            ubloxSetMessageRate(0xF0, 0x04, 0); // RMC: Recommended Minimum data
            break;
        case UBLOX_CFG_NAV_MODEL:
            ubloxSendNAV5Message(gpsConfig()->gps_ublox_mode == UBLOX_AIRBORNE);
            break;
        case UBLOX_CFG_POWER_MODE:
            if (!ubloxSendPowerMode()) {
                gpsData.state_position++;
            }
            break;
        case UBLOX_CFG_SBAS:
            ubloxSetSbas();
            break;
        case UBLOX_CFG_MSG_PVT:
            if (!gpsData.ubloxUsePVT) {
                gpsData.state_position++;
            } else if (valset) {
                ubloxValSetSingle(CFG_MSGOUT_UBX_NAV_PVT_UART1, 1);
            } else {
                ubloxSetMessageRate(CLASS_NAV, MSG_PVT, 1);
            }
            break;
        case UBLOX_CFG_MSG_SOL:
            if (valset) {
                gpsData.state_position++;               // NAV-SOL does not exist on M9+
            } else {
                ubloxLegacyNavMessage(MSG_SOL);
            }
            break;
        case UBLOX_CFG_MSG_POSLLH:
            if (valset) {
                gpsData.state_position++;
            } else {
                ubloxLegacyNavMessage(MSG_POSLLH);
            }
            break;
        case UBLOX_CFG_MSG_STATUS:
            if (valset) {
                gpsData.state_position++;
            } else {
                ubloxLegacyNavMessage(MSG_STATUS);
            }
            break;
        case UBLOX_CFG_MSG_VELNED:
            if (valset) {
                gpsData.state_position++;
            } else {
                ubloxLegacyNavMessage(MSG_VELNED);
            }
            break;
        case UBLOX_CFG_MSG_SAT:
            ubloxSetSatInfoRate(5);                     // every 5th cycle, switched off again when flying
            break;
        case UBLOX_CFG_NAV_RATE:
            gpsData.updateRateHz = ubloxGetUpdateRateHz();
            ubloxSetNavRate(gpsData.updateRateHz, 1, 1);
            break;
        case UBLOX_CFG_GNSS:
            if (valset) {
                if (!ubloxSetGnssValSet()) {
                    gpsData.state_position++;
                }
            } else if ((gpsConfig()->sbasMode == SBAS_NONE) || (gpsConfig()->gps_ublox_use_galileo)) {
                ubloxSendPollMessage(MSG_CFG_GNSS);     // the answer is handled in UBLOX_parse_gps()
            } else {
                gpsData.state_position++;
            }
            break;
        case UBLOX_CFG_COMPLETE:
        default:
            gpsSetState(GPS_STATE_RECEIVING_DATA);
            break;
    }
}

static void ubloxProcessAck(void)
{
    switch (gpsData.ackState) {
        case UBLOX_ACK_IDLE:
            break;
        case UBLOX_ACK_WAITING:
            if ((millis() - gpsData.lastMessageSent) > UBLOX_ACK_TIMEOUT_MS) {
                if (++gpsData.ackTimeoutCounter >= UBLOX_ACK_MAX_TIMEOUTS) {
                    // module is really not answering: go back to baud rate detection
                    gpsSetState(GPS_STATE_LOST_COMMUNICATION);
                } else {
                    // one missing ACK is not fatal, carry on with the next step
                    gpsData.state_position++;
                    gpsData.ackState = UBLOX_ACK_IDLE;
                }
            }
            break;
        case UBLOX_ACK_GOT_ACK:
            gpsData.ackTimeoutCounter = 0;
            gpsData.state_position++;
            gpsData.ackState = UBLOX_ACK_IDLE;
            break;
        case UBLOX_ACK_GOT_NACK:
            gpsData.ackTimeoutCounter = 0;
            gpsData.nackCount++;
            gpsData.ackState = UBLOX_ACK_IDLE;

            if (gpsData.state_position == UBLOX_CFG_MSG_PVT) {
                if (gpsData.ubloxM9orAbove) {
                    // Module refused CFG-VALSET: fall back to the legacy command set
                    gpsData.ubloxM9orAbove = false;
                    gpsData.state_position = UBLOX_CFG_NMEA_VTG;
                    break;
                }
                if (gpsData.ubloxUsePVT && gpsData.platformVersion == UBX_VERSION_UNDEF) {
                    gpsData.ubloxUsePVT = false;        // very old module: use NAV-SOL/POSLLH/VELNED
                    break;
                }
            } else if (gpsData.state_position == UBLOX_CFG_MSG_SAT) {
                if (gpsData.ubloxUseSAT && gpsData.platformVersion == UBX_VERSION_UNDEF && !gpsData.ubloxM9orAbove) {
                    gpsData.ubloxUseSAT = false;        // retry with NAV-SVINFO
                    break;
                }
            }

            // Any other NACK is not fatal. Skip the setting and carry on.
            gpsData.state_position++;
            break;
    }
}

void gpsInitUblox(void)
{
    uint32_t now;

    // Wait until GPS transmit buffer is empty
    if (!isSerialTransmitBufferEmpty(gpsPort))
        return;

    switch (gpsData.state) {
        case GPS_STATE_INITIALIZING:
            // If autoconfig is disabled, skip baud probing and go straight to the configured baud rate
            if (gpsConfig()->autoConfig == GPS_AUTOCONFIG_OFF) {
                gpsSetState(GPS_STATE_CHANGE_BAUD);
                break;
            }

            // Active baud rate detection via MON-VER (Betaflight 4.5 approach):
            // Once the module replies to MON-VER, switch it to the user's configured baud rate.
            if (gpsData.platformVersion != UBX_VERSION_UNDEF) {
                serialPrint(gpsPort, gpsInitData[gpsData.baudrateIndex].ubx);
                gpsData.tempBaudrateIndex = gpsData.baudrateIndex;
                gpsSetState(GPS_STATE_CHANGE_BAUD);
                break;
            }

            now = millis();
            if (gpsData.state_position > 0 && (now - gpsData.state_ts) < UBLOX_BAUD_DETECT_INTERVAL_MS) {
                return;
            }
            gpsData.state_ts = now;

            if (gpsData.state_position < UBLOX_BAUD_DETECT_TRIES) {
                // Ensure the serial port is at the baud rate we are currently probing
                const baudRate_e probeBaudIdx = gpsInitData[gpsData.tempBaudrateIndex].baudrateIndex;
                if (lookupBaudRateIndex(serialGetBaudRate(gpsPort)) != probeBaudIdx) {
                    serialSetBaudRate(gpsPort, baudRates[probeBaudIdx]);
#if DEBUG_SERIAL_BAUD
                    debug[0] = baudRates[probeBaudIdx] / 100;
#endif
                }
                ubloxSendClassPollMessage(CLASS_MON, MSG_MON_VER);
                gpsData.ackState = UBLOX_ACK_IDLE; // MON-VER is answered with data, not ACK
                gpsData.state_position++;
            } else {
                // No MON-VER reply at this baud rate: try the next baud rate (wrapping 115200 -> 9600 -> 19200 -> ...)
                gpsData.state_position = 0;
                if (gpsData.tempBaudrateIndex == 0) {
                    gpsData.tempBaudrateIndex = GPS_BAUDRATE_MAX;
                } else {
                    gpsData.tempBaudrateIndex--;
                }
                const baudRate_e nextBaudIdx = gpsInitData[gpsData.tempBaudrateIndex].baudrateIndex;
                serialSetBaudRate(gpsPort, baudRates[nextBaudIdx]);
#if DEBUG_SERIAL_BAUD
                debug[0] = baudRates[nextBaudIdx] / 100;
#endif
            }
            break;

        case GPS_STATE_CHANGE_BAUD:
            now = millis();
            // give the module time to settle after the baud rate switch (M8 and older need the most)
            if (gpsConfig()->autoConfig == GPS_AUTOCONFIG_ON && (now - gpsData.state_ts) < UBLOX_BAUD_SETTLE_MS)
                return;

            serialSetBaudRate(gpsPort, baudRates[gpsInitData[gpsData.baudrateIndex].baudrateIndex]);
#if DEBUG_SERIAL_BAUD
            debug[0] = baudRates[gpsInitData[gpsData.baudrateIndex].baudrateIndex] / 100;
#endif
            gpsData.monVerTries = 0;
            gpsData.lastMessageSent = now;
            gpsSetState(GPS_STATE_CONFIGURE);
            break;

        case GPS_STATE_CONFIGURE:
            // Either use specific config file for GPS or let dynamically upload config
            if (gpsConfig()->autoConfig == GPS_AUTOCONFIG_OFF) {
                gpsSetState(GPS_STATE_RECEIVING_DATA);
                break;
            }

            now = millis();
            // let the connection stabilise before the first command
            if (now - gpsData.state_ts < UBLOX_CONFIG_SETTLE_MS)
                return;

            if (gpsData.ackState == UBLOX_ACK_IDLE) {
                // pace the commands, the module needs some time to apply each one
                if ((now - gpsData.lastMessageSent) >= GPS_CONFIG_CHANGE_INTERVAL_MS) {
                    ubloxConfigureStep();
                }
            }

            ubloxProcessAck();

#if DEBUG_UBLOX_INIT
            debug[3] = gpsData.platformVersion;
#endif
            break;
    }
}
#endif // USE_GPS_UBLOX

void gpsInitHardware(void)
{
    switch (gpsConfig()->provider) {
    case GPS_NMEA:
#ifdef USE_GPS_NMEA
        gpsInitNmea();
#endif
        break;

    case GPS_UBLOX:
#ifdef USE_GPS_UBLOX
        gpsInitUblox();
#endif
        break;
    default:
        break;
    }
}

static void updateGpsIndicator(timeUs_t currentTimeUs)
{
    static uint32_t GPSLEDTime;
    if ((int32_t)(currentTimeUs - GPSLEDTime) >= 0 && (gpsSol.numSat >= 5)) {
        GPSLEDTime = currentTimeUs + 150000;
        LED1_TOGGLE;
    }
}

void gpsUpdate(timeUs_t currentTimeUs)
{
    static gpsState_e gpsStateDurationUs[GPS_STATE_COUNT];
    timeUs_t executeTimeUs;
    gpsState_e gpsCurrentState = gpsData.state;

    // read out available GPS bytes
    if (gpsPort) {
        while (serialRxBytesWaiting(gpsPort)) {
            if (cmpTimeUs(micros(), currentTimeUs) > GPS_MAX_WAIT_DATA_RX) {
                // Wait 1ms and come back
                rescheduleTask(TASK_SELF, TASK_PERIOD_HZ(TASK_GPS_RATE_FAST));
                return;
            }
            gpsNewData(serialRead(gpsPort));
        }
        // Restore default task rate
        rescheduleTask(TASK_SELF, TASK_PERIOD_HZ(TASK_GPS_RATE));
    }

    // GPS data received via MSP or FBUS
    if (GPS_update & GPS_MSP_UPDATE) {
        if (gpsConfig()->provider == GPS_MSP || gpsUsesFbusTransport()) {
            gpsSetState(GPS_STATE_RECEIVING_DATA);
            if (gpsUsesFbusTransport()) {
                sensorsSet(SENSOR_GPS);
            }
            onGpsNewData();
        }
        GPS_update &= ~GPS_MSP_UPDATE;
    }

#if DEBUG_UBLOX_INIT
    debug[0] = gpsData.state;
    debug[1] = gpsData.state_position;
    debug[2] = gpsData.ackState;
#endif

    switch (gpsData.state) {
        case GPS_STATE_UNKNOWN:
        case GPS_STATE_INITIALIZED:
            break;

        case GPS_STATE_INITIALIZING:
        case GPS_STATE_CHANGE_BAUD:
        case GPS_STATE_CONFIGURE:
            // Skip hardware initialization for MSP and FBUS GPS (no serial port)
            if (gpsConfig()->provider != GPS_MSP && !gpsUsesFbusTransport()) {
                gpsInitHardware();
            }
            break;

        case GPS_STATE_LOST_COMMUNICATION:
            gpsData.timeouts++;
            if (gpsConfig()->autoBaud) {
                // try another rate
                gpsData.baudrateIndex++;
                gpsData.baudrateIndex %= GPS_INIT_ENTRIES;
            }
            gpsSol.numSat = 0;
            DISABLE_STATE(GPS_FIX);
#ifdef USE_GPS_UBLOX
            ubloxResetPlatformInfo();
            gpsData.tempBaudrateIndex = gpsData.baudrateIndex;
#endif
            // Don't try to reinitialize MSP/FBUS GPS on timeout
            if (gpsConfig()->provider != GPS_MSP && !gpsUsesFbusTransport()) {
                gpsSetState(GPS_STATE_INITIALIZING);
            }
            break;

        case GPS_STATE_RECEIVING_DATA:
            // check for no data/gps timeout/cable disconnection etc
            // Skip timeout check for MSP/FBUS GPS (data comes from other sources)
            if (gpsConfig()->provider != GPS_MSP && !gpsUsesFbusTransport()) {
                if (millis() - gpsData.lastMessage > GPS_TIMEOUT) {
                    gpsSetState(GPS_STATE_LOST_COMMUNICATION);
#ifdef USE_GPS_UBLOX
                } else {
                    if (gpsConfig()->provider == GPS_UBLOX && gpsConfig()->autoConfig == GPS_AUTOCONFIG_ON) { // Only if UBLOX + autoconfig is enabled
                        switch (gpsData.state_position) {
                            case 0:
                                if (!isConfiguratorConnected()) {
                                    ubloxSetSatInfoRate(0); // disable SAT/SVINFO MSG
                                    gpsData.state_position = 1;
                                }
                                break;
                            case 1:
                                if (STATE(GPS_FIX) && (gpsConfig()->gps_ublox_mode == UBLOX_DYNAMIC)) {
                                    ubloxSendNAV5Message(true);
                                    gpsData.state_position = 2;
                                }
                                if (isConfiguratorConnected()) {
                                    gpsData.state_position = 2;
                                }
                                break;
                            case 2:
                                if (isConfiguratorConnected()) {
                                    ubloxSetSatInfoRate(5); // set SAT/SVINFO MSG rate (every 5 cycles)
                                    gpsData.state_position = 0;
                                }
                                break;
                        }
                    }
#endif //USE_GPS_UBLOX
                }
            }
            break;
    }

    executeTimeUs = micros() - currentTimeUs;

    if (executeTimeUs > gpsStateDurationUs[gpsCurrentState]) {
        gpsStateDurationUs[gpsCurrentState] = executeTimeUs;
    }
    schedulerSetNextStateTime(gpsStateDurationUs[gpsData.state]);

    if (sensors(SENSOR_GPS)) {
        updateGpsIndicator(currentTimeUs);
    }
    if (!ARMING_FLAG(ARMED) && !gpsConfig()->gps_set_home_point_once) {
        DISABLE_STATE(GPS_FIX_HOME);
    }

    uint8_t minSats = 5;

#if defined(USE_GPS_RESCUE)
    if (gpsRescueIsConfigured()) {
        updateGPSRescueState();
        minSats = gpsRescueConfig()->minSats;
    }
#endif

    static bool hasFix = false;
    if (STATE(GPS_FIX)) {
        if (gpsIsHealthy() && gpsSol.numSat >= minSats && !hasFix) {
            // ready beep sequence on fix or requirements for gps rescue met.
            beeper(BEEPER_READY_BEEP);
            hasFix = true;
        }
    } else {
        hasFix = false;
    }
}

static void gpsNewData(uint16_t c)
{
    if (!gpsNewFrame(c)) {
        return;
    }

    if (gpsData.state == GPS_STATE_RECEIVING_DATA) {
        // new data received and parsed, we're in business
        gpsData.lastLastMessage = gpsData.lastMessage;
        gpsData.lastMessage = millis();
        sensorsSet(SENSOR_GPS);
    }

    GPS_update ^= GPS_DIRECT_TICK;

#if DEBUG_UBLOX_INIT
    debug[3] = GPS_update;
#endif

    onGpsNewData();
}

bool gpsNewFrame(uint8_t c)
{
    switch (gpsConfig()->provider) {
    case GPS_NMEA:          // NMEA
#ifdef USE_GPS_NMEA
        return gpsNewFrameNMEA(c);
#endif
        break;
    case GPS_UBLOX:         // UBX binary
#ifdef USE_GPS_UBLOX
        return gpsNewFrameUBLOX(c);
#endif
        break;
    default:
        break;
    }
    return false;
}

// Check for healthy communications
bool gpsIsHealthy(void)
{
    return (gpsData.state == GPS_STATE_RECEIVING_DATA);
}

/* This is a light implementation of a GPS frame decoding
   This should work with most of modern GPS devices configured to output 5 frames.
   It assumes there are some NMEA GGA frames to decode on the serial bus
   Now verifies checksum correctly before applying data

   Here we use only the following data :
     - latitude
     - longitude
     - GPS fix is/is not ok
     - GPS num sat (4 is enough to be +/- reliable)
     // added by Mis
     - GPS altitude (for OSD displaying)
     - GPS speed (for OSD displaying)
*/

#define NO_FRAME   0
#define FRAME_GGA  1
#define FRAME_RMC  2
#define FRAME_GSV  3


// This code is used for parsing NMEA data

/* Alex optimization
  The latitude or longitude is coded this way in NMEA frames
  dm.f   coded as degrees + minutes + minute decimal
  Where:
    - d can be 1 or more char long. generally: 2 char long for latitude, 3 char long for longitude
    - m is always 2 char long
    - f can be 1 or more char long
  This function converts this format in a unique unsigned long where 1 degree = 10 000 000

  EOS increased the precision here, even if we think that the gps is not precise enough, with 10e5 precision it has 76cm resolution
  with 10e7 it's around 1 cm now. Increasing it further is irrelevant, since even 1cm resolution is unrealistic, however increased
  resolution also increased precision of nav calculations
static uint32_t GPS_coord_to_degrees(char *coordinateString)
{
    char *p = s, *d = s;
    uint8_t min, deg = 0;
    uint16_t frac = 0, mult = 10000;

    while (*p) {                // parse the string until its end
        if (d != s) {
            frac += (*p - '0') * mult;  // calculate only fractional part on up to 5 digits  (d != s condition is true when the . is located)
            mult /= 10;
        }
        if (*p == '.')
            d = p;              // locate '.' char in the string
        p++;
    }
    if (p == s)
        return 0;
    while (s < d - 2) {
        deg *= 10;              // convert degrees : all chars before minutes ; for the first iteration, deg = 0
        deg += *(s++) - '0';
    }
    min = *(d - 1) - '0' + (*(d - 2) - '0') * 10;       // convert minutes : 2 previous char before '.'
    return deg * 10000000UL + (min * 100000UL + frac) * 10UL / 6;
}
*/

// helper functions
#ifdef USE_GPS_NMEA
static uint32_t grab_fields(char *src, uint8_t mult)
{                               // convert string to uint32
    uint32_t i;
    uint32_t tmp = 0;
    int isneg = 0;
    for (i = 0; src[i] != 0; i++) {
        if ((i == 0) && (src[0] == '-')) { // detect negative sign
            isneg = 1;
            continue; // jump to next character if the first one was a negative sign
        }
        if (src[i] == '.') {
            i++;
            if (mult == 0) {
                break;
            } else {
                src[i + mult] = 0;
            }
        }
        tmp *= 10;
        if (src[i] >= '0' && src[i] <= '9') {
            tmp += src[i] - '0';
        }
        if (i >= 15) {
            return 0; // out of bounds
        }
    }
    return isneg ? -tmp : tmp;    // handle negative altitudes
}

typedef struct gpsDataNmea_s {
    int32_t latitude;
    int32_t longitude;
    uint8_t numSat;
    int32_t altitudeCm;
    uint16_t speed;
    uint16_t hdop;
    uint16_t ground_course;
    uint32_t time;
    uint32_t date;
} gpsDataNmea_t;

static bool gpsNewFrameNMEA(char c)
{
    static gpsDataNmea_t gps_Msg;

    uint8_t frameOK = 0;
    static uint8_t param = 0, offset = 0, parity = 0;
    static char string[15];
    static uint8_t checksum_param, gps_frame = NO_FRAME;
    static uint8_t svMessageNum = 0;
    uint8_t svSatNum = 0, svPacketIdx = 0, svSatParam = 0;

    switch (c) {
        case '$':
            param = 0;
            offset = 0;
            parity = 0;
            break;
        case ',':
        case '*':
            string[offset] = 0;
            if (param == 0) {       //frame identification
                gps_frame = NO_FRAME;
                if (0 == strcmp(string, "GPGGA") || 0 == strcmp(string, "GNGGA")) {
                    gps_frame = FRAME_GGA;
                } else if (0 == strcmp(string, "GPRMC") || 0 == strcmp(string, "GNRMC")) {
                    gps_frame = FRAME_RMC;
                } else if (0 == strcmp(string, "GPGSV")) {
                    gps_frame = FRAME_GSV;
                }
            }

            switch (gps_frame) {
                case FRAME_GGA:        //************* GPGGA FRAME parsing
                    switch (param) {
            //          case 1:             // Time information
            //              break;
                        case 2:
                            gps_Msg.latitude = GPS_coord_to_degrees(string);
                            break;
                        case 3:
                            if (string[0] == 'S')
                                gps_Msg.latitude *= -1;
                            break;
                        case 4:
                            gps_Msg.longitude = GPS_coord_to_degrees(string);
                            break;
                        case 5:
                            if (string[0] == 'W')
                                gps_Msg.longitude *= -1;
                            break;
                        case 6:
                            gpsSetFixState(string[0] > '0');
                            break;
                        case 7:
                            gps_Msg.numSat = grab_fields(string, 0);
                            break;
                        case 8:
                            gps_Msg.hdop = grab_fields(string, 1) * 100;          // hdop
                            break;
                        case 9:
                            gps_Msg.altitudeCm = grab_fields(string, 1) * 10;     // altitude in centimeters. Note: NMEA delivers altitude with 1 or 3 decimals. It's safer to cut at 0.1m and multiply by 10
                            break;
                    }
                    break;
                case FRAME_RMC:        //************* GPRMC FRAME parsing
                    switch (param) {
                        case 1:
                            gps_Msg.time = grab_fields(string, 2); // UTC time hhmmss.ss
                            break;
                        case 7:
                            gps_Msg.speed = ((grab_fields(string, 1) * 5144L) / 1000L);    // speed in cm/s added by Mis
                            break;
                        case 8:
                            gps_Msg.ground_course = (grab_fields(string, 1));      // ground course deg * 10
                            break;
                        case 9:
                            gps_Msg.date = grab_fields(string, 0); // date dd/mm/yy
                            break;
                    }
                    break;
                case FRAME_GSV:
                    switch (param) {
                      /*case 1:
                            // Total number of messages of this type in this cycle
                            break; */
                        case 2:
                            // Message number
                            svMessageNum = grab_fields(string, 0);
                            break;
                        case 3:
                            // Total number of SVs visible
                            GPS_numCh = grab_fields(string, 0);
                            if (GPS_numCh > GPS_SV_MAXSATS_LEGACY) {
                                GPS_numCh = GPS_SV_MAXSATS_LEGACY;
                            }
                            break;
                    }
                    if (param < 4)
                        break;

                    svPacketIdx = (param - 4) / 4 + 1; // satellite number in packet, 1-4
                    svSatNum    = svPacketIdx + (4 * (svMessageNum - 1)); // global satellite number
                    svSatParam  = param - 3 - (4 * (svPacketIdx - 1)); // parameter number for satellite

                    if (svSatNum > GPS_SV_MAXSATS_LEGACY)
                        break;

                    switch (svSatParam) {
                        case 1:
                            // SV PRN number
                            GPS_svinfo_chn[svSatNum - 1]  = svSatNum;
                            GPS_svinfo_svid[svSatNum - 1] = grab_fields(string, 0);
                            break;
                      /*case 2:
                            // Elevation, in degrees, 90 maximum
                            break;
                        case 3:
                            // Azimuth, degrees from True North, 000 through 359
                            break; */
                        case 4:
                            // SNR, 00 through 99 dB (null when not tracking)
                            GPS_svinfo_cno[svSatNum - 1] = grab_fields(string, 0);
                            GPS_svinfo_quality[svSatNum - 1] = 0; // only used by ublox
                            break;
                    }

                    GPS_svInfoReceivedCount++;

                    break;
            }

            param++;
            offset = 0;
            if (c == '*')
                checksum_param = 1;
            else
                parity ^= c;
            break;
        case '\r':
        case '\n':
            if (checksum_param) {   //parity checksum
                shiftPacketLog();
                uint8_t checksum = 16 * ((string[0] >= 'A') ? string[0] - 'A' + 10 : string[0] - '0') + ((string[1] >= 'A') ? string[1] - 'A' + 10 : string[1] - '0');
                if (checksum == parity) {
                    *gpsPacketLogChar = LOG_IGNORED;
                    GPS_packetCount++;
                    switch (gps_frame) {
                    case FRAME_GGA:
                      *gpsPacketLogChar = LOG_NMEA_GGA;
                      frameOK = 1;
                      if (STATE(GPS_FIX)) {
                            gpsSol.llh.lat = gps_Msg.latitude;
                            gpsSol.llh.lon = gps_Msg.longitude;
                            gpsSol.numSat = gps_Msg.numSat;
                            gpsSol.llh.altCm = gps_Msg.altitudeCm;
                            gpsSol.hdop = gps_Msg.hdop;
                        }
                        break;
                    case FRAME_RMC:
                        *gpsPacketLogChar = LOG_NMEA_RMC;
                        gpsSol.groundSpeed = gps_Msg.speed;
                        gpsSol.groundCourse = gps_Msg.ground_course;
#ifdef USE_RTC_TIME
                        // This check will miss 00:00:00.00, but we shouldn't care - next report will be valid
                        if(!rtcHasTime() && gps_Msg.date != 0 && gps_Msg.time != 0) {
                            dateTime_t temp_time;
                            temp_time.year = (gps_Msg.date % 100) + 2000;
                            temp_time.month = (gps_Msg.date / 100) % 100;
                            temp_time.day = (gps_Msg.date / 10000) % 100;
                            temp_time.hours = (gps_Msg.time / 1000000) % 100;
                            temp_time.minutes = (gps_Msg.time / 10000) % 100;
                            temp_time.seconds = (gps_Msg.time / 100) % 100;
                            temp_time.millis = (gps_Msg.time & 100) * 10;
                            rtcSetDateTime(&temp_time);
                        }
#endif
                        break;
                    } // end switch
                } else {
                    *gpsPacketLogChar = LOG_ERROR;
                }
            }
            checksum_param = 0;
            break;
        default:
            if (offset < 15)
                string[offset++] = c;
            if (!checksum_param)
                parity ^= c;
    }
    return frameOK;
}
#endif // USE_GPS_NMEA

#ifdef USE_GPS_UBLOX
// UBX support
typedef struct {
    uint32_t time;              // GPS msToW
    int32_t longitude;
    int32_t latitude;
    int32_t altitude_ellipsoid;
    int32_t altitudeMslMm;
    uint32_t horizontal_accuracy;
    uint32_t vertical_accuracy;
} ubx_nav_posllh;

typedef struct {
    uint32_t time;              // GPS msToW
    uint8_t fix_type;
    uint8_t fix_status;
    uint8_t differential_status;
    uint8_t res;
    uint32_t time_to_first_fix;
    uint32_t uptime;            // milliseconds
} ubx_nav_status;

typedef struct {
    uint32_t time;
    int32_t time_nsec;
    int16_t week;
    uint8_t fix_type;
    uint8_t fix_status;
    int32_t ecef_x;
    int32_t ecef_y;
    int32_t ecef_z;
    uint32_t position_accuracy_3d;
    int32_t ecef_x_velocity;
    int32_t ecef_y_velocity;
    int32_t ecef_z_velocity;
    uint32_t speed_accuracy;
    uint16_t position_DOP;
    uint8_t res;
    uint8_t satellites;
    uint32_t res2;
} ubx_nav_solution;

typedef struct {
    uint32_t time;
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t min;
    uint8_t sec;
    uint8_t valid;
    uint32_t tAcc;
    int32_t nano;
    uint8_t fixType;
    uint8_t flags;
    uint8_t flags2;
    uint8_t numSV;
    int32_t lon;
    int32_t lat;
    int32_t height;
    int32_t hMSL;
    uint32_t hAcc;
    uint32_t vAcc;
    int32_t velN;
    int32_t velE;
    int32_t velD;
    int32_t gSpeed;
    int32_t headMot;
    uint32_t sAcc;
    uint32_t headAcc;
    uint16_t pDOP;
    uint8_t flags3;
    uint8_t reserved0[5];
    int32_t headVeh;
    int16_t magDec;
    uint16_t magAcc;
} ubx_nav_pvt;

typedef struct {
    uint32_t time;              // GPS msToW
    int32_t ned_north;
    int32_t ned_east;
    int32_t ned_down;
    uint32_t speed_3d;
    uint32_t speed_2d;
    int32_t heading_2d;
    uint32_t speed_accuracy;
    uint32_t heading_accuracy;
} ubx_nav_velned;

typedef struct {
    uint8_t chn;                // Channel number, 255 for SVx not assigned to channel
    uint8_t svid;               // Satellite ID
    uint8_t flags;              // Bitmask
    uint8_t quality;            // Bitfield
    uint8_t cno;                // Carrier to Noise Ratio (Signal Strength) // dbHz, 0-55.
    uint8_t elev;               // Elevation in integer degrees
    int16_t azim;               // Azimuth in integer degrees
    int32_t prRes;              // Pseudo range residual in centimetres
} ubx_nav_svinfo_channel;

typedef struct {
    uint8_t gnssId;
    uint8_t svId;               // Satellite ID
    uint8_t cno;                // Carrier to Noise Ratio (Signal Strength) // dbHz, 0-55.
    int8_t elev;                // Elevation in integer degrees
    int16_t azim;               // Azimuth in integer degrees
    int16_t prRes;              // Pseudo range residual in decimetres
    uint32_t flags;             // Bitmask
} ubx_nav_sat_sv;

typedef struct {
    uint32_t time;              // GPS Millisecond time of week
    uint8_t numCh;              // Number of channels
    uint8_t globalFlags;        // Bitmask, Chip hardware generation 0:Antaris, 1:u-blox 5, 2:u-blox 6
    uint16_t reserved2;         // Reserved
    ubx_nav_svinfo_channel channel[GPS_SV_MAXSATS_M8N];         // 32 satellites * 12 byte
} ubx_nav_svinfo;

typedef struct {
    uint32_t time;              // GPS Millisecond time of week
    uint8_t version;
    uint8_t numSvs;
    uint8_t reserved0[2];
    ubx_nav_sat_sv svs[GPS_SV_MAXSATS_M9N];
} ubx_nav_sat;

typedef struct {
    uint8_t clsId;               // Class ID of the acknowledged message
    uint8_t msgId;               // Message ID of the acknowledged message
} ubx_ack;

enum {
    FIX_NONE = 0,
    FIX_DEAD_RECKONING = 1,
    FIX_2D = 2,
    FIX_3D = 3,
    FIX_GPS_DEAD_RECKONING = 4,
    FIX_TIME = 5
} ubs_nav_fix_type;

enum {
    NAV_STATUS_FIX_VALID = 1,
    NAV_STATUS_TIME_WEEK_VALID = 4,
    NAV_STATUS_TIME_SECOND_VALID = 8
} ubx_nav_status_bits;

enum {
    NAV_VALID_DATE = 1,
    NAV_VALID_TIME = 2
} ubx_nav_pvt_valid;

// Packet checksum accumulators
static uint8_t _ck_a;
static uint8_t _ck_b;

// State machine state
static bool _skip_packet;
static uint8_t _step;
static uint8_t _msg_id;
static uint16_t _payload_length;
static uint16_t _payload_counter;

static bool next_fix;
static uint8_t _class;

// do we have new position information?
static bool _new_position;

// do we have new speed information?
static bool _new_speed;

// Example packet sizes from UBlox u-center from a Glonass capable GPS receiver.
//15:17:55  R -> UBX NAV-STATUS,  Size  24,  'Navigation Status'
//15:17:55  R -> UBX NAV-POSLLH,  Size  36,  'Geodetic Position'
//15:17:55  R -> UBX NAV-VELNED,  Size  44,  'Velocity in WGS 84'
//15:17:55  R -> UBX NAV-CLOCK,  Size  28,  'Clock Status'
//15:17:55  R -> UBX NAV-AOPSTATUS,  Size  24,  'AOP Status'
//15:17:55  R -> UBX 03-09,  Size 208,  'Unknown'
//15:17:55  R -> UBX 03-10,  Size 336,  'Unknown'
//15:17:55  R -> UBX NAV-SOL,  Size  60,  'Navigation Solution'
//15:17:55  R -> UBX NAV,  Size 100,  'Navigation'
//15:17:55  R -> UBX NAV-SVINFO,  Size 328,  'Satellite Status and Information'

// Largest payload we receive is NAV-SAT (8 + 12*numSvs). Size for up to 64 SVs (M9/M10 multi-GNSS).
#define UBLOX_PAYLOAD_SIZE (8 + 12 * 64)


// Receive buffer
static union {
    ubx_nav_posllh posllh;
    ubx_nav_status status;
    ubx_nav_solution solution;
    ubx_nav_velned velned;
    ubx_nav_pvt pvt;
    ubx_nav_svinfo svinfo;
    ubx_nav_sat sat;
    ubx_cfg_gnss gnss;
    ubx_ack ack;
    ubx_mon_ver mon_ver;
    uint8_t bytes[UBLOX_PAYLOAD_SIZE];
} _buffer;

void _update_checksum(uint8_t *data, uint8_t len, uint8_t *ck_a, uint8_t *ck_b)
{
    while (len--) {
        *ck_a += *data;
        *ck_b += *ck_a;
        data++;
    }
}

static const uint32_t ubloxHwVersionMap[UBX_VERSION_COUNT] = {
    [UBX_VERSION_UNDEF] = 0xFFFFFFFF,
    [UBX_VERSION_M5]    = 0x00040005,
    [UBX_VERSION_M6]    = 0x00040007,
    [UBX_VERSION_M7]    = 0x00070000,
    [UBX_VERSION_M8]    = 0x00080000,
    [UBX_VERSION_M9]    = 0x00190000,
    [UBX_VERSION_M10]   = 0x000A0000,
};

static const char * const ubloxVersionNames[UBX_VERSION_COUNT] = {
    [UBX_VERSION_UNDEF] = "UNKNOWN",
    [UBX_VERSION_M5]    = "M5",
    [UBX_VERSION_M6]    = "M6",
    [UBX_VERSION_M7]    = "M7",
    [UBX_VERSION_M8]    = "M8",
    [UBX_VERSION_M9]    = "M9",
    [UBX_VERSION_M10]   = "M10",
};

const char *gpsGetUbloxVersionStr(void)
{
    if (gpsData.platformVersion < UBX_VERSION_COUNT) {
        return ubloxVersionNames[gpsData.platformVersion];
    }
    return ubloxVersionNames[UBX_VERSION_UNDEF];
}

static void ubloxHandleMonVer(void)
{
    // Accept MON-VER during baud rate detection (INITIALIZING) or fallback detection (CONFIGURE)
    if (gpsData.platformVersion != UBX_VERSION_UNDEF
        || (gpsData.state != GPS_STATE_INITIALIZING && gpsData.state != GPS_STATE_CONFIGURE)
        || _payload_length < sizeof(ubx_mon_ver)) {
        return;
    }

    ubloxVersion_e version = UBX_VERSION_UNDEF;
    char text[31];

    memcpy(text, _buffer.mon_ver.hwVersion, sizeof(_buffer.mon_ver.hwVersion));
    text[sizeof(_buffer.mon_ver.hwVersion)] = '\0';
    const uint32_t hw = strtoul(text, NULL, 16);

    for (unsigned i = UBX_VERSION_M5; i < UBX_VERSION_COUNT; i++) {
        if (hw == ubloxHwVersionMap[i]) {
            version = (ubloxVersion_e) i;
            break;
        }
    }

    if (version == UBX_VERSION_UNDEF) {
        // Unknown hwVersion (clones, new parts): fall back to the protocol version in the extension strings
        for (uint16_t offset = sizeof(ubx_mon_ver); (offset + 30) <= _payload_length; offset += 30) {
            memcpy(text, &_buffer.bytes[offset], 30);
            text[30] = '\0';
            if (strncmp(text, "PROTVER=", 8) == 0) {
                const uint32_t protVer = strtoul(&text[8], NULL, 10);
                if (protVer >= 34) {
                    version = UBX_VERSION_M10;
                } else if (protVer >= 32) {
                    version = UBX_VERSION_M9;
                }
                break;
            }
        }
    }

    gpsData.platformVersion = version;
    gpsData.ubloxM7orAbove = (version >= UBX_VERSION_M7);
    gpsData.ubloxM8orAbove = (version >= UBX_VERSION_M8);
    gpsData.ubloxM9orAbove = (version >= UBX_VERSION_M9);

    if (version != UBX_VERSION_UNDEF) {
        gpsData.ubloxUsePVT = gpsData.ubloxM7orAbove;
        gpsData.ubloxUseSAT = gpsData.ubloxM8orAbove;
    }
}

static bool UBLOX_parse_gps(void)
{
    uint32_t i;

    *gpsPacketLogChar = LOG_IGNORED;

    switch (UBX_CLSMSG(_class, _msg_id)) {
    case UBX_CLSMSG(CLASS_NAV, MSG_POSLLH):
        *gpsPacketLogChar = LOG_UBLOX_POSLLH;
        //i2c_dataset.time                = _buffer.posllh.time;
        gpsSol.llh.lon = _buffer.posllh.longitude;
        gpsSol.llh.lat = _buffer.posllh.latitude;
        gpsSol.llh.altCm = _buffer.posllh.altitudeMslMm / 10;  //alt in cm
        gpsSetFixState(next_fix);
        _new_position = true;
        break;
    case UBX_CLSMSG(CLASS_NAV, MSG_STATUS):
        *gpsPacketLogChar = LOG_UBLOX_STATUS;
        next_fix = (_buffer.status.fix_status & NAV_STATUS_FIX_VALID) && (_buffer.status.fix_type == FIX_3D);
        if (!next_fix)
            DISABLE_STATE(GPS_FIX);
        break;
    case UBX_CLSMSG(CLASS_NAV, MSG_SOL):
        *gpsPacketLogChar = LOG_UBLOX_SOL;
        next_fix = (_buffer.solution.fix_status & NAV_STATUS_FIX_VALID) && (_buffer.solution.fix_type == FIX_3D);
        if (!next_fix)
            DISABLE_STATE(GPS_FIX);
        gpsSol.numSat = _buffer.solution.satellites;
        gpsSol.hdop = _buffer.solution.position_DOP;
#ifdef USE_RTC_TIME
        //set clock, when gps time is available
        if(!rtcHasTime() && (_buffer.solution.fix_status & NAV_STATUS_TIME_SECOND_VALID) && (_buffer.solution.fix_status & NAV_STATUS_TIME_WEEK_VALID)) {
            //calculate rtctime: week number * ms in a week + ms of week + fractions of second + offset to UNIX reference year - 18 leap seconds
            rtcTime_t temp_time = (((int64_t) _buffer.solution.week)*7*24*60*60*1000) + _buffer.solution.time + (_buffer.solution.time_nsec/1000000) + 315964800000LL - 18000;
            rtcSet(&temp_time);
        }
#endif
        break;
    case UBX_CLSMSG(CLASS_NAV, MSG_VELNED):
        *gpsPacketLogChar = LOG_UBLOX_VELNED;
        gpsSol.speed3d = _buffer.velned.speed_3d;       // cm/s
        gpsSol.groundSpeed = _buffer.velned.speed_2d;    // cm/s
        gpsSol.groundCourse = (uint16_t) (_buffer.velned.heading_2d / 10000);     // Heading 2D deg * 100000 rescaled to deg * 10
        _new_speed = true;
        break;
    case UBX_CLSMSG(CLASS_NAV, MSG_PVT):
        *gpsPacketLogChar = LOG_UBLOX_SOL;
        next_fix = (_buffer.pvt.flags & NAV_STATUS_FIX_VALID) && (_buffer.pvt.fixType == FIX_3D);
        gpsSol.llh.lon = _buffer.pvt.lon;
        gpsSol.llh.lat = _buffer.pvt.lat;
        gpsSol.llh.altCm = _buffer.pvt.hMSL / 10;  //alt in cm
        gpsSetFixState(next_fix);
        _new_position = true;
        gpsSol.numSat = _buffer.pvt.numSV;
        gpsSol.hdop = _buffer.pvt.pDOP;
        gpsSol.speed3d = (uint16_t) sqrtf(sqf(_buffer.pvt.gSpeed / 10.0f) + sqf(_buffer.pvt.velD / 10.0f));
        gpsSol.groundSpeed = _buffer.pvt.gSpeed / 10;    // cm/s
        gpsSol.groundCourse = (uint16_t) (_buffer.pvt.headMot / 10000);     // Heading 2D deg * 100000 rescaled to deg * 10
        _new_speed = true;
#ifdef USE_RTC_TIME
        //set clock, when gps time is available
        if (!rtcHasTime() && (_buffer.pvt.valid & NAV_VALID_DATE) && (_buffer.pvt.valid & NAV_VALID_TIME)) {
            dateTime_t dt;
            dt.year = _buffer.pvt.year;
            dt.month = _buffer.pvt.month;
            dt.day = _buffer.pvt.day;
            dt.hours = _buffer.pvt.hour;
            dt.minutes = _buffer.pvt.min;
            dt.seconds = _buffer.pvt.sec;
            dt.millis = (_buffer.pvt.nano > 0) ? _buffer.pvt.nano / 1000 : 0; //up to 5ms of error
            rtcSetDateTime(&dt);
        }
#endif
        break;
    case UBX_CLSMSG(CLASS_NAV, MSG_SVINFO):
        *gpsPacketLogChar = LOG_UBLOX_SVINFO;
        GPS_numCh = _buffer.svinfo.numCh;
        // If we're getting NAV-SVINFO is because we're dealing with an old receiver that does not support NAV-SAT, so we'll only
        // save up to GPS_SV_MAXSATS_LEGACY channels so the BF Configurator knows it's receiving the old sat list info format.
        if (GPS_numCh > GPS_SV_MAXSATS_LEGACY)
            GPS_numCh = GPS_SV_MAXSATS_LEGACY;
        for (i = 0; i < GPS_numCh; i++) {
            GPS_svinfo_chn[i] = _buffer.svinfo.channel[i].chn;
            GPS_svinfo_svid[i] = _buffer.svinfo.channel[i].svid;
            GPS_svinfo_quality[i] =_buffer.svinfo.channel[i].quality;
            GPS_svinfo_cno[i] = _buffer.svinfo.channel[i].cno;
        }
        for (i = GPS_numCh; i < GPS_SV_MAXSATS_LEGACY; i++) {
            GPS_svinfo_chn[i] = 0;
            GPS_svinfo_svid[i] = 0;
            GPS_svinfo_quality[i] = 0;
            GPS_svinfo_cno[i] = 0;
        }
        GPS_svInfoReceivedCount++;
        break;
    case UBX_CLSMSG(CLASS_NAV, MSG_SAT):
        *gpsPacketLogChar = LOG_UBLOX_SVINFO; // The logger won't show this is NAV-SAT instead of NAV-SVINFO
        GPS_numCh = _buffer.sat.numSvs;
        // We can receive here upto GPS_SV_MAXSATS_M9N channels, but since the majority of receivers currently in use are M8N or older,
        // it would be a waste of RAM to size the arrays that big. For now, they're sized GPS_SV_MAXSATS_M8N which means M9N won't show
        // all their channel information on BF Configurator. When M9N's are more widespread it would be a good time to increase those arrays.
        if (GPS_numCh > GPS_SV_MAXSATS_M8N)
            GPS_numCh = GPS_SV_MAXSATS_M8N;
        for (i = 0; i < GPS_numCh; i++) {
            GPS_svinfo_chn[i] = _buffer.sat.svs[i].gnssId;
            GPS_svinfo_svid[i] = _buffer.sat.svs[i].svId;
            GPS_svinfo_cno[i] = _buffer.sat.svs[i].cno;
            GPS_svinfo_quality[i] =_buffer.sat.svs[i].flags;
        }
        for (i = GPS_numCh; i < GPS_SV_MAXSATS_M8N; i++) {
            GPS_svinfo_chn[i] = 255;
            GPS_svinfo_svid[i] = 0;
            GPS_svinfo_quality[i] = 0;
            GPS_svinfo_cno[i] = 0;
        }

        // Setting the number of channels higher than GPS_SV_MAXSATS_LEGACY is the only way to tell BF Configurator we're sending the
        // enhanced sat list info without changing the MSP protocol. Also, we're sending the complete list each time even if it's empty, so
        // BF Conf can erase old entries shown on screen when channels are removed from the list.
        GPS_numCh = GPS_SV_MAXSATS_M8N;
        GPS_svInfoReceivedCount++;
        break;
    case UBX_CLSMSG(CLASS_CFG, MSG_CFG_GNSS):
        {
            bool isSBASenabled = false;
            bool isM8NwithDefaultConfig = false;

            if ((_buffer.gnss.numConfigBlocks >= 2) &&
                (_buffer.gnss.configblocks[1].gnssId == 1) && //SBAS
                (_buffer.gnss.configblocks[1].flags & UBLOX_GNSS_ENABLE)) { //enabled

                isSBASenabled = true;
            }

            if ((_buffer.gnss.numTrkChHw == 32) &&  //M8N
                (_buffer.gnss.numTrkChUse == 32) &&
                (_buffer.gnss.numConfigBlocks == 7) &&
                (_buffer.gnss.configblocks[2].gnssId == 2) && //Galileo
                (_buffer.gnss.configblocks[2].resTrkCh == 4) && //min channels
                (_buffer.gnss.configblocks[2].maxTrkCh == 8) && //max channels
                !(_buffer.gnss.configblocks[2].flags & UBLOX_GNSS_ENABLE)) { //disabled

                isM8NwithDefaultConfig = true;
            }

            const uint16_t messageSize = 4 + (_buffer.gnss.numConfigBlocks * sizeof(ubx_configblock));

            ubx_message tx_buffer;
            memcpy(&tx_buffer.payload, &_buffer, messageSize);

            if (isSBASenabled && (gpsConfig()->sbasMode == SBAS_NONE)) {
                tx_buffer.payload.cfg_gnss.configblocks[1].flags &= ~UBLOX_GNSS_ENABLE; //Disable SBAS
            }

            if (isM8NwithDefaultConfig && gpsConfig()->gps_ublox_use_galileo) {
                tx_buffer.payload.cfg_gnss.configblocks[2].flags |= UBLOX_GNSS_ENABLE; //Enable Galileo
            }

            ubloxSendConfigMessage(&tx_buffer, MSG_CFG_GNSS, messageSize);
        }
        break;
    case UBX_CLSMSG(CLASS_MON, MSG_MON_VER):
        *gpsPacketLogChar = LOG_UBLOX_MONVER;
        ubloxHandleMonVer();
        break;
    case UBX_CLSMSG(CLASS_ACK, MSG_ACK_ACK):
        if ((gpsData.ackState == UBLOX_ACK_WAITING) && (_buffer.ack.msgId == gpsData.ackWaitingMsgId)) {
            gpsData.ackState = UBLOX_ACK_GOT_ACK;
        }
        break;
    case UBX_CLSMSG(CLASS_ACK, MSG_ACK_NACK):
        if ((gpsData.ackState == UBLOX_ACK_WAITING) && (_buffer.ack.msgId == gpsData.ackWaitingMsgId)) {
            gpsData.ackState = UBLOX_ACK_GOT_NACK;
        }
        break;
    default:
        return false;
    }

    // we only return true when we get new position and speed data
    // this ensures we don't use stale data
    if (_new_position && _new_speed) {
        _new_speed = _new_position = false;
        return true;
    }
    return false;
}

static bool gpsNewFrameUBLOX(uint8_t data)
{
    bool parsed = false;

    switch (_step) {
        case 0: // Sync char 1 (0xB5)
            if (PREAMBLE1 == data) {
                _skip_packet = false;
                _step++;
            }
            break;
        case 1: // Sync char 2 (0x62)
            if (PREAMBLE2 != data) {
                // a repeated preamble 1 may be the real start of a frame
                _step = (PREAMBLE1 == data) ? 1 : 0;
                break;
            }
            _step++;
            break;
        case 2: // Class
            _step++;
            _class = data;
            _ck_b = _ck_a = data;   // reset the checksum accumulators
            break;
        case 3: // Id
            _step++;
            _ck_b += (_ck_a += data);       // checksum byte
            _msg_id = data;
#if DEBUG_UBLOX_FRAMES
    debug[2] = _msg_id;
#endif
            break;
        case 4: // Payload length (part 1)
            _step++;
            _ck_b += (_ck_a += data);       // checksum byte
            _payload_length = data; // payload length low byte
            break;
        case 5: // Payload length (part 2)
            _step++;
            _ck_b += (_ck_a += data);       // checksum byte
            _payload_length += (uint16_t)(data << 8);
#if DEBUG_UBLOX_FRAMES
    debug[3] = _payload_length;
#endif
            if (_payload_length > UBLOX_PAYLOAD_SIZE) {
                // Corrupted header. Swallowing up to 64KB of "payload" would blind the parser for seconds,
                // so drop the frame and look for the next preamble right away.
                gpsData.errors++;
                _step = (PREAMBLE1 == data) ? 1 : 0;
                break;
            }
            _payload_counter = 0;   // prepare to receive payload
            if (_payload_length == 0) {
                _step = 7;
            }
            break;
        case 6:
            _ck_b += (_ck_a += data);       // checksum byte
            if (_payload_counter < UBLOX_PAYLOAD_SIZE) {
                _buffer.bytes[_payload_counter] = data;
            }
            if (++_payload_counter >= _payload_length) {
                _step++;
            }
            break;
        case 7:
            if (_ck_a != data) {
                // bad checksum: resync immediately, the next frame may already have started
                shiftPacketLog();
                *gpsPacketLogChar = LOG_ERROR;
                gpsData.errors++;
                _step = (PREAMBLE1 == data) ? 1 : 0;
                break;
            }
            _step++;
            break;
        case 8:
            _step = 0;

            shiftPacketLog();

            if (_ck_b != data) {
                *gpsPacketLogChar = LOG_ERROR;
                gpsData.errors++;
                if (PREAMBLE1 == data) {
                    _step = 1;
                }
                break;              // bad checksum
            }

            GPS_packetCount++;

            if (_skip_packet) {
                *gpsPacketLogChar = LOG_SKIPPED;
                break;
            }

            if (UBLOX_parse_gps()) {
                parsed = true;
            }
    }
    return parsed;
}
#endif // USE_GPS_UBLOX

static void gpsHandlePassthrough(uint8_t data)
{
     gpsNewData(data);
 #ifdef USE_DASHBOARD
     if (featureIsEnabled(FEATURE_DASHBOARD)) {
         dashboardUpdate(micros());
     }
 #endif

 }

void gpsEnablePassthrough(serialPort_t *gpsPassthroughPort)
{
    waitForSerialPortToFinishTransmitting(gpsPort);
    waitForSerialPortToFinishTransmitting(gpsPassthroughPort);

    if (!(gpsPort->mode & MODE_TX))
        serialSetMode(gpsPort, gpsPort->mode | MODE_TX);

#ifdef USE_DASHBOARD
    if (featureIsEnabled(FEATURE_DASHBOARD)) {
        dashboardShowFixedPage(PAGE_GPS);
    }
#endif

    serialPassthrough(gpsPort, gpsPassthroughPort, &gpsHandlePassthrough, NULL);
}

float GPS_scaleLonDown = 1.0f;  // this is used to offset the shrinking longitude as we go towards the poles

void GPS_calc_longitude_scaling(int32_t lat)
{
    float rads = (fabsf((float)lat) / 10000000.0f) * 0.0174532925f;
    GPS_scaleLonDown = cos_approx(rads);
}

////////////////////////////////////////////////////////////////////////////////////
// Calculate the distance flown and vertical speed from gps position data
//
static void GPS_calculateDistanceFlownVerticalSpeed(bool initialize)
{
    static int32_t lastCoord[2] = { 0, 0 };
    static int32_t lastAlt;
    static int32_t lastMillis;

    int currentMillis = millis();

    if (initialize) {
        GPS_distanceFlownInCm = 0;
        GPS_verticalSpeedInCmS = 0;
    } else {
        if (STATE(GPS_FIX_HOME) && ARMING_FLAG(ARMED)) {
            uint16_t speed = gpsConfig()->gps_use_3d_speed ? gpsSol.speed3d : gpsSol.groundSpeed;
            // Only add up movement when speed is faster than minimum threshold
            if (speed > GPS_DISTANCE_FLOWN_MIN_SPEED_THRESHOLD_CM_S) {
                uint32_t dist;
                int32_t dir;
                GPS_distance_cm_bearing(&gpsSol.llh.lat, &gpsSol.llh.lon, &lastCoord[GPS_LATITUDE], &lastCoord[GPS_LONGITUDE], &dist, &dir);
                if (gpsConfig()->gps_use_3d_speed) {
                    dist = sqrtf(sqf(gpsSol.llh.altCm - lastAlt) + sqf(dist));
                }
                GPS_distanceFlownInCm += dist;
            }
        }
        GPS_verticalSpeedInCmS = (gpsSol.llh.altCm - lastAlt) * 1000 / (currentMillis - lastMillis);
        GPS_verticalSpeedInCmS = constrain(GPS_verticalSpeedInCmS, -1500, 1500);
    }
    lastCoord[GPS_LONGITUDE] = gpsSol.llh.lon;
    lastCoord[GPS_LATITUDE] = gpsSol.llh.lat;
    lastAlt = gpsSol.llh.altCm;
    lastMillis = currentMillis;
}

void GPS_reset_home_position(void)
{
    if (!STATE(GPS_FIX_HOME) || !gpsConfig()->gps_set_home_point_once) {
        if (STATE(GPS_FIX) && gpsSol.numSat >= 5) {
            GPS_home[GPS_LATITUDE] = gpsSol.llh.lat;
            GPS_home[GPS_LONGITUDE] = gpsSol.llh.lon;
            GPS_calc_longitude_scaling(gpsSol.llh.lat); // need an initial value for distance and bearing calc
            // Set ground altitude
            ENABLE_STATE(GPS_FIX_HOME);
        }
    }
    GPS_calculateDistanceFlownVerticalSpeed(true); //Initialize
}

////////////////////////////////////////////////////////////////////////////////////
#define DISTANCE_BETWEEN_TWO_LONGITUDE_POINTS_AT_EQUATOR_IN_HUNDREDS_OF_KILOMETERS 1.113195f
#define TAN_89_99_DEGREES 5729.57795f
// Get distance between two points in cm
// Get bearing from pos1 to pos2, returns an 1deg = 100 precision
void GPS_distance_cm_bearing(int32_t *currentLat1, int32_t *currentLon1, int32_t *destinationLat2, int32_t *destinationLon2, uint32_t *dist, int32_t *bearing)
{
    float dLat = *destinationLat2 - *currentLat1; // difference of latitude in 1/10 000 000 degrees
    float dLon = (float)(*destinationLon2 - *currentLon1) * GPS_scaleLonDown;
    *dist = sqrtf(sq(dLat) + sq(dLon)) * DISTANCE_BETWEEN_TWO_LONGITUDE_POINTS_AT_EQUATOR_IN_HUNDREDS_OF_KILOMETERS;

    *bearing = 9000.0f + atan2_approx(-dLat, dLon) * TAN_89_99_DEGREES;      // Convert the output radians to 100xdeg
    if (*bearing < 0)
        *bearing += 36000;
}

void GPS_calculateDistanceAndDirectionToHome(void)
{
    if (STATE(GPS_FIX_HOME)) {      // If we don't have home set, do not display anything
        uint32_t dist;
        int32_t dir;
        GPS_distance_cm_bearing(&gpsSol.llh.lat, &gpsSol.llh.lon, &GPS_home[GPS_LATITUDE], &GPS_home[GPS_LONGITUDE], &dist, &dir);
        GPS_distanceToHome = dist / 100;
        GPS_directionToHome = dir / 100;
    } else {
        GPS_distanceToHome = 0;
        GPS_directionToHome = 0;
    }
}

void onGpsNewData(void)
{
    if (!(STATE(GPS_FIX) && gpsSol.numSat >= 5)) {
        return;
    }

    //
    // Calculate time delta for navigation loop, range 0-1.0f, in seconds
    //
    // Time for calculating x,y speed and navigation pids
    static uint32_t nav_loopTimer;
    dTnav = (float)(millis() - nav_loopTimer) / 1000.0f;
    nav_loopTimer = millis();
    // prevent runup from bad GPS
    dTnav = MIN(dTnav, 1.0f);

    GPS_calculateDistanceAndDirectionToHome();
    if (ARMING_FLAG(ARMED)) {
        GPS_calculateDistanceFlownVerticalSpeed(false);
    }

#ifdef USE_GPS_RESCUE
    rescueNewGpsData();
#endif
}

void gpsSetFixState(bool state)
{
    if (state) {
        ENABLE_STATE(GPS_FIX);
        ENABLE_STATE(GPS_FIX_EVER);
    } else {
        DISABLE_STATE(GPS_FIX);
    }
}
#endif
