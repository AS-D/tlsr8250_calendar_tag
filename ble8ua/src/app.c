/**
 * @file    app.c  —— 日历价签移植到开源 ble_sdk（16K Deep Retention / 目标 8uA）
 *
 * 骨架完全照抄 aesl0213c-tlsr8250 的 05_ble_epd（PM 机制一行不改）：
 *   - 空闲时 bls_pm_setSuspendMask(SUSPEND_ADV | DEEPSLEEP_RETENTION_ADV)
 *   - main_loop 只调 blt_sdk_main_loop()，不调 blt_sleep_process()
 *   - deepRet 唤醒走 user_init_deepRetn() 快速恢复
 * 只把 GATT 换成我们的对时服务，屏/走时/日历接我们自己的驱动。
 */
#include "tl_common.h"
#include "drivers.h"
#include "stack/ble/ble.h"
#include "stack/ble/service/ble_ll_ota.h"
#include "app_config.h"
#include "epd_ssd1680.h"
#include "display.h"
#include "calendar.h"
#include "app_time.h"

/* ---------------- 常量 ---------------- */
#define MY_RF_POWER_INDEX     RF_POWER_P3p01dBm
#define MAC_ADDR              0x76000          /* 原厂 MAC 存放地址 */
#define ADV_NAME_CHARS        'c','a','l','e','n','d','a','r','_','t','a','g'
#define ADV_NAME_LEN          12
#define CFG_ADV_INTERVAL      ADV_INTERVAL_10_24S  /* 10.24s，SDK 最长广播间隔（OTA 测试用） */

/* ---------------- BLE RX/TX FIFO：必须在 16K retention 段 ---------------- */
_attribute_data_retention_ u8 blt_rxfifo_b[200 * 4] = {0};
_attribute_data_retention_ my_fifo_t blt_rxfifo = { 200, 4, 0, 0, blt_rxfifo_b };
_attribute_data_retention_ u8 blt_txfifo_b[64 * 8] = {0};
_attribute_data_retention_ my_fifo_t blt_txfifo = { 64, 8, 0, 0, blt_txfifo_b };

/* ---------------- 需跨 deep retention 保持的状态 ---------------- */
_attribute_data_retention_ static u8  s_mac[6];
_attribute_data_retention_ static u8  s_dev_name[16] = "calendar_tag";

/* 运行时状态：唤醒后重建即可 */
static volatile int s_ble_connected = 0;
static volatile int s_pending_refresh = 0;   /* 对时/跨天后置 1，main_loop 刷屏 */
static volatile int s_ota_active = 0;        /* OTA 进行中：禁止睡眠，保持全速+RF */

/* ---------------- GATT UUID ---------------- */
static const u16 primaryServiceUUID = GATT_UUID_PRIMARY_SERVICE;
static const u16 characterUUID      = GATT_UUID_CHARACTER;
static const u16 userDescUUID       = GATT_UUID_CHAR_USER_DESC;
static const u16 gapServiceUUID     = SERVICE_UUID_GENERIC_ACCESS;
static const u16 devNameUUID        = GATT_UUID_DEVICE_NAME;
static const u16 appearanceUUID     = GATT_UUID_APPEARANCE;
static const u16 my_appearance      = 0x0000;

/* 对时服务：沿用 Telink SPP UUID，手机端既有脚本不用改 */
static const u8 tsServiceUUID[16] = TELINK_SPP_UUID_SERVICE;
static const u8 tsDataUUID[16]    = TELINK_SPP_DATA_CLIENT2SERVER;

/* Telink 标准 OTA 服务：升级工具（Telink BDT / 手机 OTA）按此 UUID 识别 */
static const u8 otaServiceUUID[16] = TELINK_OTA_UUID_SERVICE;
static const u8 otaCharUUID[16]    = TELINK_SPP_DATA_OTA;
static const u8 otaDescStr[]       = "OTA";
static const u8 propOTA            = CHAR_PROP_READ | CHAR_PROP_WRITE_WITHOUT_RSP;
static u8 s_ota_val[20] = {0};

static const u8 propRead    = CHAR_PROP_READ;
static const u8 propWriteNR = CHAR_PROP_WRITE_WITHOUT_RSP;

static const u8 gapNameCharVal[5] = {
    CHAR_PROP_READ, U16_LO(3), U16_HI(3),
    U16_LO(GATT_UUID_DEVICE_NAME), U16_HI(GATT_UUID_DEVICE_NAME)
};
static const u8 gapAppearCharVal[5] = {
    CHAR_PROP_READ, U16_LO(5), U16_HI(5),
    U16_LO(GATT_UUID_APPEARANCE), U16_HI(GATT_UUID_APPEARANCE)
};

/* 对时特征声明值：属性1 + 句柄2 + 128位 UUID 16 = 19 字节 */
static const u8 tsDataCharVal[19] = {
    CHAR_PROP_WRITE_WITHOUT_RSP,
    0x00, 0x00,
    0x11,0x2B,0x0d,0x0c,0x0b,0x0a,0x09,0x08,
    0x07,0x06,0x05,0x04,0x03,0x02,0x01,0x00
};

/* 写回调前置声明（属性表引用它们，定义在后面）*/
static int on_ts_write(void *p);
static int my_ota_write(void *p);
static void update_pm_mask(void);

/* 特征 backing value */
static u8 s_ts_value[20] = {0};
static const u8 tsDesc[] = "timestamp";

enum {
    ATT_H_START = 0,
    /* GAP: 1..5 */
    GAP_PS_H, GAP_NAME_CD_H, GAP_NAME_DP_H, GAP_APPEAR_CD_H, GAP_APPEAR_DP_H,
    /* 对时 Service: 6..9 */
    TS_PS_H, TS_CD_H, TS_DP_H, TS_DESC_H,
    /* Telink OTA Service: 10..13 */
    OTA_PS_H, OTA_CD_H, OTA_DP_H, OTA_DESC_H,
    ATT_END_H,
};

/* ---------------- GATT 属性表 ---------------- */
static attribute_t my_Attributes[] = {
    { ATT_END_H - 1, 0, 0, 0, 0, 0, 0, 0 },   /* total count */

    /* GAP Service (1..5) */
    { 5, ATT_PERMISSIONS_READ, 2, 2, (u8 *)&primaryServiceUUID, (u8 *)&gapServiceUUID, 0, 0 },
    { 0, ATT_PERMISSIONS_READ, 2, sizeof(gapNameCharVal), (u8 *)&characterUUID, (u8 *)gapNameCharVal, 0, 0 },
    { 0, ATT_PERMISSIONS_READ, 2, ADV_NAME_LEN, (u8 *)&devNameUUID, s_dev_name, 0, 0 },
    { 0, ATT_PERMISSIONS_READ, 2, sizeof(gapAppearCharVal), (u8 *)&characterUUID, (u8 *)gapAppearCharVal, 0, 0 },
    { 0, ATT_PERMISSIONS_READ, 2, sizeof(my_appearance), (u8 *)&appearanceUUID, (u8 *)&my_appearance, 0, 0 },

    /* 对时 Service：128-bit Telink SPP (6..9) */
    { 4, ATT_PERMISSIONS_READ, 2, 16, (u8 *)&primaryServiceUUID, (u8 *)tsServiceUUID, 0, 0 },
    { 0, ATT_PERMISSIONS_READ, 2, sizeof(tsDataCharVal), (u8 *)&characterUUID, (u8 *)tsDataCharVal, 0, 0 },
    { 0, ATT_PERMISSIONS_RDWR, 16, sizeof(s_ts_value), (u8 *)tsDataUUID, s_ts_value, on_ts_write, 0 },
    { 0, ATT_PERMISSIONS_READ, 2, sizeof(tsDesc) - 1, (u8 *)&userDescUUID, (u8 *)tsDesc, 0, 0 },

    /* Telink 标准 OTA Service (10..13)：照抄开源 05_ble_epd */
    { 4, ATT_PERMISSIONS_READ, 2, 16, (u8 *)&primaryServiceUUID, (u8 *)otaServiceUUID, 0, 0 },
    { 0, ATT_PERMISSIONS_READ, 2, 1, (u8 *)&characterUUID, (u8 *)&propOTA, 0, 0 },
    { 0, ATT_PERMISSIONS_RDWR, 16, sizeof(s_ota_val), (u8 *)otaCharUUID, s_ota_val, my_ota_write, otaRead },
    { 0, ATT_PERMISSIONS_READ, 2, sizeof(otaDescStr) - 1, (u8 *)&userDescUUID, (u8 *)otaDescStr, 0, 0 },
};

/* ---------------- 对时写回调 ---------------- */
/* 协议：value[0]=0x01, value[1..4]=Unix 秒小端 */
static int on_ts_write(void *p)
{
    rf_packet_att_write_t *w = (rf_packet_att_write_t *)p;
    u16 len;
    u8 *v;
    unsigned int epoch;

    (void)w;
    /* 开源 SDK 的回调包结构与旧 SDK 一致：l2capLen - 3 = value 长度 */
    len = (u16)(w->l2capLen - 3);
    if (w->l2capLen < 8) return 0;
    v = &w->value;
    if (len < 5 || v[0] != 0x01) return 0;

    epoch = (unsigned int)v[1]
          | ((unsigned int)v[2] << 8)
          | ((unsigned int)v[3] << 16)
          | ((unsigned int)v[4] << 24);
    if (epoch < 1600000000u) return 0;

    app_time_set(epoch);
    s_pending_refresh = 1;
    return 0;
}

/* ---------------- OTA 回调 ---------------- */
static int my_ota_write(void *p)
{
    s_ota_active = 1;
    update_pm_mask();
    return otaWrite(p);
}

static void on_ota_start(void)
{
    s_ota_active = 1;
    update_pm_mask();
}

static void on_ota_result(int result)
{
    (void)result;
    s_ota_active = 0;
    update_pm_mask();
}

/* ---------------- PM mask：照抄开源 ---------------- */
static void update_pm_mask(void)
{
    if (s_ble_connected || s_ota_active || s_pending_refresh) {
        bls_pm_setSuspendMask(SUSPEND_DISABLE);
    } else {
        bls_pm_setSuspendMask(SUSPEND_ADV | DEEPSLEEP_RETENTION_ADV);
    }
}

/* ---------------- BLE 事件回调 ---------------- */
static void on_ble_connect(u8 e, u8 *p, int n)
{
    (void)e; (void)p; (void)n;
    s_ble_connected = 1;
    update_pm_mask();
    blc_att_requestMtuSizeExchange(BLS_CONN_HANDLE, 185);
    bls_l2cap_requestConnParamUpdate(12, 24, 0, 400);
}

static void on_ble_terminate(u8 e, u8 *p, int n)
{
    (void)e; (void)p; (void)n;
    s_ble_connected = 0;
    s_ota_active = 0;    /* 连接中断：OTA 状态复位，避免卡在全速不睡 */
    update_pm_mask();
}

_attribute_ram_code_ static void user_set_rf_power(u8 e, u8 *p, int n)
{
    (void)e; (void)p; (void)n;
    rf_set_power_level_index(MY_RF_POWER_INDEX);
}

/* ---------------- 广播数据 ---------------- */
static void setup_advertising(void)
{
    u8 adv[32];
    int i = 0;
    adv[i++] = 0x02; adv[i++] = 0x01; adv[i++] = 0x06;   /* Flags */
    adv[i++] = ADV_NAME_LEN + 1; adv[i++] = 0x09;   /* DT_COMPLETE_LOCAL_NAME */
    memcpy(&adv[i], s_dev_name, ADV_NAME_LEN); i += ADV_NAME_LEN;
    bls_ll_setAdvData(adv, (u8)i);

    /* Scan Response 必须显式设置：否则 SDK 库默认 scan rsp 里带
     * "Telink Remote"（Complete Local Name），手机扫描读到它，
     * 现象就是搜到的名字是 telink remote 而不是 calendar_tag。
     * 开源原版 app.c 也设了 scan rsp，移植时漏掉，这里补回。 */
    u8 rsp[32];
    int j = 0;
    rsp[j++] = ADV_NAME_LEN + 1; rsp[j++] = 0x09;   /* Complete Local Name */
    memcpy(&rsp[j], s_dev_name, ADV_NAME_LEN); j += ADV_NAME_LEN;
    bls_ll_setScanRspData(rsp, (u8)j);
}

static void init_identity(void)
{
    flash_read_page(MAC_ADDR, 6, s_mac);
    int all_ff = 1, all_00 = 1;
    for (int i = 0; i < 6; i++) {
        if (s_mac[i] != 0xFF) all_ff = 0;
        if (s_mac[i] != 0x00) all_00 = 0;
    }
    if (all_ff || all_00) {
        s_mac[0] = 0x50; s_mac[1] = 0x82; s_mac[2] = 0x21;
        s_mac[3] = 0x13; s_mac[4] = 0x02; s_mac[5] = 0xC4;
    }
    memcpy(s_dev_name, "calendar_tag", 13);
}

/* ---------------- 刷屏 ---------------- */
static unsigned char s_epd_inited = 0;
static void epd_ensure_init(void)
{
    if (s_epd_inited) return;
    s_epd_inited = 1;
    EPD_Init();
}

static void app_refresh(void)
{
    epd_ensure_init();
    calendar_draw(app_time_now());
    (void)display_present();
    EPD_DeInit();
    s_epd_inited = 0;
}

/* ---------------- 初始化 ---------------- */
void user_init_normal(void)
{
    EPD_InitGpio();
    EPD_Reset();
    EPD_DeInit();
    s_epd_inited = 0;

    app_time_init(BUILD_EPOCH);

    random_generator_init();
    init_identity();

    blc_ll_initBasicMCU();
    blc_ll_initStandby_module(s_mac);
    blc_ll_initAdvertising_module(s_mac);
    blc_ll_initConnection_module();
    blc_ll_initSlaveRole_module();
    blc_ll_initDataLengthExtension();

    bls_att_setAttributeTable((u8 *)my_Attributes);
    blc_att_setRxMtuSize(185);
    blc_l2cap_register_handler(blc_l2cap_packet_receive);

    /* Telink OTA：dual-bank 124KB @ 0x00000 / 0x20000
     * （bootAddr 在 main() 里 cpu_wakeup_init() 之前设置）。
     * clearNewFwDataArea 只在冷启动调一次，deepRet 唤醒路径不碰它 —— 待机电流不受影响。 */
    bls_ota_clearNewFwDataArea();
    bls_ota_registerStartCmdCb(on_ota_start);
    bls_ota_registerResultIndicateCb(on_ota_result);

    setup_advertising();
    bls_ll_setAdvParam(
        CFG_ADV_INTERVAL, CFG_ADV_INTERVAL,
        ADV_TYPE_CONNECTABLE_UNDIRECTED, OWN_ADDRESS_PUBLIC,
        0, NULL, BLT_ENABLE_ADV_ALL, ADV_FP_NONE
    );
    rf_set_power_level_index(MY_RF_POWER_INDEX);
    bls_app_registerEventCallback(BLT_EV_FLAG_CONNECT, &on_ble_connect);
    bls_app_registerEventCallback(BLT_EV_FLAG_TERMINATE, &on_ble_terminate);
    bls_app_registerEventCallback(BLT_EV_FLAG_SUSPEND_EXIT, &user_set_rf_power);
    bls_ll_setAdvEnable(1);

    blc_ll_initPowerManagement_module();
    blc_pm_setDeepsleepRetentionThreshold(95, 95);
    blc_pm_setDeepsleepRetentionEarlyWakeupTiming(240);
    blc_pm_setDeepsleepRetentionType(DEEPSLEEP_MODE_RET_SRAM_LOW16K);
    update_pm_mask();

    irq_enable();
}

void user_init_deepRetn(void)
{
    blc_ll_initBasicMCU();
    rf_set_power_level_index(MY_RF_POWER_INDEX);
    blc_ll_recoverDeepRetention();
    irq_enable();
}

/* ---------------- 主循环 ---------------- */
void main_loop(void)
{
    blt_sdk_main_loop();

    /* 跨天 tick：只对时过之后才可能返回 1 */
    if (app_time_tick()) {
#if CFG_DAY_REFRESH
        s_pending_refresh = 1;
#endif
    }

    if (s_pending_refresh) {
        s_pending_refresh = 0;
        update_pm_mask();          /* SUSPEND_DISABLE：刷屏期间不睡 */
        app_refresh();
        update_pm_mask();          /* 刷完恢复 deep retention mask */
    }
}
