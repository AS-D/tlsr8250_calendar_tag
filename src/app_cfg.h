/**
 * @file    app_cfg.h
 * @brief   本工程**唯一**的编译期配置（替代 vendor/acl_peripheral_demo/app_config.h）
 *
 * 通过编译参数 `-include src/app_cfg.h` 强制预包含：
 * 这样 SDK 的每个 .c 也在编译前先拿到这些宏，不用改 SDK 源码，
 * 也不用再定义 __PROJECT_ACL_PER_DEMO__ 让 tl_common.h 去拉 demo 的配置。
 *
 * 想让固件换个行为，只改本文件里的宏，不需要动 SDK、也不需要动 .c。
 */
#ifndef __APP_CFG_H__
#define __APP_CFG_H__

/* ── 芯片与主频 ────────────────────────────────────────────────────────── */
#ifndef CHIP_TYPE
#define CHIP_TYPE               CHIP_TYPE_825x
#endif
/* 系统时钟，**不是晶振频率**。板上晶振是 24.000MHz（丝印 24.000CZ），
 * TLSR825x 用 PLL 倍频：32MHz = 24M × 4/3，合法。
 * 这个 SDK 的默认值也是 32000000（app_common.h 的兜底 define）。
 * 但 SDK 的 clock_time_exceed() 把 1µs 写死成 16 个 tick，也就是说它预期
 * 系统定时器跑 16MHz；这个假设到底和 32MHz 主频配不配，还**没有实测过**。
 * 若实际定时器不是 16MHz，所有 WaitMs/sleep_us 和 EPD_WaitBusy 里的
 * /16000 会一起成比例跑偏 —— 那才是要一起改的，光改这个数不够。*/
#define CLOCK_SYS_CLOCK_HZ      32000000

/* ── BLE 连接规模与缓冲（只做从机，保留 1 个主机槽给协议栈用）────────── */
#define ACL_CENTRAL_MAX_NUM     1
#define ACL_PERIPHR_MAX_NUM     1

#define ACL_CONN_MAX_RX_OCTETS  27
#define ACL_MASTER_MAX_TX_OCTETS 27
#define ACL_SLAVE_MAX_TX_OCTETS 27
#define ACL_RX_FIFO_NUM         8               /* 必须是 2^n，且 >= 4 */
#define ACL_SLAVE_TX_FIFO_NUM   8               /* 必须是 2^n，且 >= 8 */
#define ATT_MTU_SLAVE_RX_MAX_SIZE  23
#define ATT_MTU_MASTER_RX_MAX_SIZE 23

/* ── 功率管理 ─────────────────────────────────────────────────────────── */
#define BLE_APP_PM_ENABLE               1       /* 允许 suspend 省电 */
#define PM_DEEPSLEEP_RETENTION_ENABLE   0       /* 不做 deep retention（我们不需要）*/

/* ── 本工程不需要的功能，全部关掉（省 flash、省电、少依赖）─────────────── */
#define BLE_OTA_SERVER_ENABLE           0
#define BLE_OTA_CLIENT_ENABLE           0
#define APP_FLASH_PROTECTION_ENABLE     0
#define UI_LED_ENABLE                   0
#define UI_KEYBOARD_ENABLE              0
#define UI_BUTTON_ENABLE                0

/* ── 调试输出全关 ─────────────────────────────────────────────────────── */
#define DEBUG_GPIO_ENABLE               0
#define UART_PRINT_DEBUG_ENABLE         0
#define UART_LOW_POWER_DEBUG_EN         0
#define APP_LOG_EN                      0
#define APP_SMP_LOG_EN                  0
#define APP_KEY_LOG_EN                  0
#define APP_CONTR_EVENT_LOG_EN          0
#define APP_HOST_EVENT_LOG_EN           0
#define APP_OTA_LOG_EN                  0
#define APP_FLASH_INIT_LOG_EN           0
#define APP_FLASH_PROT_LOG_EN           0

/* ── 应用行为开关（省电就改这几个）─────────────────────────────────────── */
/* 上电是否立刻刷一次屏。
 * 0 = 上电只把屏控制器初始化好，一个像素都不刷（屏上是断电保持的旧画面），
 *     等手机对时后再刷 —— 最省电，也避免每次换电池都全刷 20 秒。
 * 1 = 老行为：上电画当月月历并刷屏。 */
#define CFG_BOOT_REFRESH        0

/* 调试灯（PB4 红 / PB5 绿 / PC4 蓝，共阳低电平点亮）。
 * 0 = 全部熄灭且不闪，省电；1 = 开机用闪灯报刷屏结果。 */
#define CFG_LED_DEBUG           0

/* 跨天是否自动刷一次屏。
 * 1 = 每天 0 点后把当天月历刷上去（"今天"的红块才会跟着日期走，代价是一次三色全刷 ~20 秒）
 * 0 = 不刷，只在 BLE 对时后刷（更省电，但高亮会停在最后一次刷屏那天）*/
#define CFG_DAY_REFRESH         1

/* 广播名（手机/网关按这个名字搜）。实际字符列表在 ble_app.c 的 ADV_NAME_CHARS，
 * 这个宏只给 README / PC 端脚本做对照，改名字要两处一起改。 */
#define CFG_ADV_NAME            "calendar_tag"

/* 诊断心跳：PB5 绿灯每秒翻转一次，用来看主循环有没有在跑。
 * 正常：对时前、刷屏间隙、刷完之后都应该一秒一变；
 * 若出现长时间常亮/常灭，说明主循环被睡死了。
 * 诊断用，平时务必保持 0 —— 开着平均约 1~2mA，是待机掉电的大头。*/
#define CFG_LED_HEARTBEAT       0

/* ── 耗电诊断开关（临时定位用，定位完改回默认值）─────────────────────── */
/* 开机绿灯快闪 3 次：肉眼确认新 bin 真的烧进去了、真的在跑。
 * 闪完就灭，不影响后续电流测量。正常固件设 0。 */
#define CFG_DIAG_BOOT_BLINK     0
/* 关掉 BLE 广播：把"广播/手机连接"这个耗电变量整个拿掉，
 * 测纯睡眠底电流。1=关广播（手机将无法发现/对时，仅诊断用）；
 * 定位完必须改回 0 恢复正常功能。 */
#define CFG_DIAG_ADV_OFF        0

/* 纯睡眠诊断：跳过 BLE 栈 / 屏 / 应用，主循环里直接 cpu_sleep_wakeup 死睡。
 * 用来把"芯片自己能不能睡到 µA 级"和"BLE 栈的睡眠调度"分开。
 * 1 = 只测芯片+硬件底电流（PB1 拉高关屏 boost，其余一律不配）；
 * 0 = 正常固件。定位完必须改回 0。*/
#define CFG_DIAG_PURE_SLEEP     0

/* 最小刷屏程序：完全绕开 BLE 栈 / 走时 / 对时 / app_loop，
 * 只做「时钟 + GPIO -> PB1 拉低常供电 -> EPD_Init -> 三色条 -> EPD_Display」。
 * 用于排查是否有其它程序干扰刷屏。1 = 最小刷屏；0 = 正常固件。
 * 用 #ifndef 包裹，允许 build.ps1 -MinRefresh 从命令行覆盖。 */
#ifndef CFG_MIN_REFRESH
#define CFG_MIN_REFRESH         0
#endif

/* 最小刷屏对照版 v5：只复现 v3 失败版的裸框架，但把刷屏前断电时间
 * 从 500ms 拉到 2000ms，用来验证 v1~v3 失败是否只是“放电不彻底”。
 * 1 = v5 裸框架 + 2 秒断电；0 = v4 完整框架。 */
#ifndef CFG_MIN_V5
#define CFG_MIN_V5              0
#endif

/* 最小刷屏对照版 v6：从已成功的 v4 完整框架出发，只把 EPD_WaitBusy()
 * 从 blt_sleep_process 睡眠轮询改成纯 clock_time 轮询，用来判断
 * “刷屏期间让芯片睡”本身是否就是必要条件。 */
#ifndef CFG_MIN_POLL
#define CFG_MIN_POLL            0
#endif

/* ── 日常固件：刷屏期间停 RF（照 v6 验证过的低电流做法）──────────────────
 * v6 实测：电池供电能正常刷，刷屏峰值电流只有 8~9mA（还带着 LED）。
 * 关键不是初始化差异，而是 v6 的 BUSY 等待走纯 clock_time 轮询，
 * 不调 blt_sleep_process() —— 刷屏那十几秒里 RF 一次都不发射。
 * 日常固件原来靠 blt_sleep_process()/EPD_Pump() 在刷屏期间维持广播，
 * 每次发射的尖峰叠加在 EPD 升压电流上，峰值高、CR2450 内阻压降大，
 * 电池供电就容易刷失败。
 *
 * 1 = 刷屏全程停 RF：EPD_WaitBusy() 用纯轮询，settle 阶段也不推 BLE 栈。
 *     代价是刷屏这十几秒手机搜不到/连不上，刷完立刻恢复广播。
 * 0 = 老行为：刷屏期间照常广播（峰值电流高）。 */
#ifndef CFG_REFRESH_RF_OFF
#define CFG_REFRESH_RF_OFF      1
#endif

/* 时区（小时）。**显示日期和"跨天刷新"共用这一个值**，
 * 改这里日历和跨天判断会一起变，不会出现"屏上是 1 号、逻辑还在 31 号"。
 * 中国 = 8。*/
#define CFG_TZ_HOURS            8

/* 广播间隔（单位 0.625ms）。
 * 实测：广播间隔本身不是耗电项（200ms→0.55mA，1s→0.35mA，10.24s→0.345mA）。
 * 但把广播整个关掉反而飙到 3.9mA —— 因为 blt_sleep_process() 靠"下一个已排定
 * 的 BLE 事件"决定睡多久，没有广播就没有睡点，函数直接返回，32MHz 全速空转。
 * 也就是说广播在这里的角色是"睡眠节拍器"，不是耗电元凶。
 *   320    = 200ms（~0.55mA）
 *   800    = 500ms
 *  1600    = 1000ms（~0.35mA 实测）
 *  16384   = 10.24s（BLE 规范上限）
 * 选 1600 而不是 16384 的原因：EPD_WaitBusy() 每轮调 blt_sleep_process()，
 * 它睡多久由广播间隔决定，等于"BUSY 轮询粒度"。10.24s 时屏 12 秒刷完也要
 * 等到 20 秒才退出，刷屏被无谓拖长；1s 时总时长贴近真实刷新时间，
 * 代价只有约 +5µA（0.345→0.35mA）。 */
#define CFG_ADV_INTERVAL        1600

/* SDK 公共默认配置（boards、DBG_CHN 宏、PM 默认值等）*/
#include "default_config.h"

#endif /* __APP_CFG_H__ */
