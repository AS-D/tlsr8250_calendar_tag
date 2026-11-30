#pragma once

#if defined(__cplusplus)
extern "C" {
#endif

/* Feature select: 16K Deep Retention low-power idle + Telink OTA */
#define BLE_APP_PM_ENABLE               1
#define PM_DEEPSLEEP_RETENTION_ENABLE   1
#define BLE_REMOTE_SECURITY_ENABLE      0
#define BLE_OTA_FW_CHECK_EN             1

/* System clock: 24MHz external crystal */
#define CLOCK_SYS_CLOCK_HZ              24000000

enum {
    CLOCK_SYS_CLOCK_1S  = CLOCK_SYS_CLOCK_HZ,
    CLOCK_SYS_CLOCK_1MS = (CLOCK_SYS_CLOCK_1S / 1000),
    CLOCK_SYS_CLOCK_1US = (CLOCK_SYS_CLOCK_1S / 1000000),
};

/* Hardware watchdog: 刷屏阻塞 ~20s，必须关掉，否则 2s 狗把芯片反复复位 */
#define MODULE_WATCHDOG_ENABLE          0
#define WATCHDOG_INIT_TIMEOUT           2000

/* Keep SWS digital pullup */
#define PA7_DATA_OUT                    1

/* ── 日历价签应用配置（从旧工程 app_cfg.h 搬来）───────────────────────── */
#define CFG_TZ_HOURS            8           /* 北京时间 */
#define CFG_REFRESH_RF_OFF      1           /* 刷屏期间 RF 静默，峰值电流低 */
#define CFG_MIN_REFRESH         0
#define CFG_MIN_V5              0
#define CFG_MIN_POLL            0
#define CFG_BOOT_REFRESH        0           /* 上电不刷，等对时 */
#define CFG_DAY_REFRESH         1           /* 跨天自动刷 */

/* 编译时注入的兜底起点（Makefile 可 -D 覆盖）*/
#ifndef BUILD_EPOCH
#define BUILD_EPOCH     1767225600u
#endif

#include "vendor/common/default_config.h"

#if defined(__cplusplus)
}
#endif
