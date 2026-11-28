# v6 最小刷屏程序 —— 完整源码

v6 不是独立工程，而是本工程用一组编译宏切出来的最小刷屏模式：

```
CFG_MIN_REFRESH = 1     // 进最小刷屏分支，绕开 BLE 对时 / 走时 / app_loop
CFG_MIN_V5      = 0     // 不用 v5 裸框架，用 v4 完整初始化框架
CFG_MIN_POLL    = 1     // EPD_WaitBusy 用纯 clock_time 轮询，不调 blt_sleep_process
```

构建命令：

```
powershell -ExecutionPolicy Bypass -File .\build.ps1 -MinRefreshPoll
产物：out/calendar_tag_minpoll.bin
```

下面把 v6 实际执行的路径按文件完整列出（已把条件编译展开成线性代码，和工程里的源码逐条对应）。

---

## 1. main.c —— v6 入口

```c
#include "tl_common.h"
#include "drivers.h"
#include "stack/ble/ble.h"

#include "app_cfg.h"
#include "ble_app.h"
#include "app.h"
#include "epd_ssd1680.h"

extern int blt_sleep_process(void);

/* 中断入口：所有 BLE/RF/定时器中断都从这里进 */
_attribute_ram_code_ void irq_handler(void)
{
    blc_sdk_irq_handler();
}

/* 三色灯：共阳，低电平点亮 */
static void led_all_off(void)
{
    gpio_set_func(GPIO_PB4, AS_GPIO);
    gpio_set_output_en(GPIO_PB4, 1);
    gpio_write(GPIO_PB4, 1);

    gpio_set_func(GPIO_PB5, AS_GPIO);
    gpio_set_output_en(GPIO_PB5, 1);
    gpio_write(GPIO_PB5, 1);

    gpio_set_func(GPIO_PC4, AS_GPIO);
    gpio_set_output_en(GPIO_PC4, 1);
    gpio_write(GPIO_PC4, 1);
}

/* 与正常固件逐条一致的 user_init */
_attribute_no_inline_ static void user_init(void)
{
    led_all_off();
    wd_stop();

    /* 读 flash 容量、配置自定义扇区地址，然后加载 MAC/校准参数。
     * 顺序不能换：后者依赖前者算出来的扇区地址。*/
    blc_readFlashSize_autoConfigCustomFlashSector();
    blc_app_loadCustomizedParameters_normal();

    /* BLE 栈 + 广播 */
    ble_app_init();

    /* 屏 + 时间起点（CFG_BOOT_REFRESH=0，不刷屏）*/
    app_init();
}

int main(void)
{
    /* 绿灯闪 n 次，每次 on/off 各 ms */
    #define HB(n, ms) do {                                             \
        int _k;                                                        \
        for (_k = 0; _k < (n); _k++) {                                 \
            gpio_write(GPIO_PB5, 0); WaitMs(ms);                       \
            gpio_write(GPIO_PB5, 1); WaitMs(ms);                       \
        }                                                              \
    } while (0)

    /* ---- 与正常固件逐条一致的初始化 ---- */
    blc_pm_select_internal_32k_crystal();
    cpu_wakeup_init();
    clock_init(SYS_CLK_TYPE);
    rf_drv_ble_init();
    gpio_init(1);

    user_init();        /* led灭 + wd_stop + flash配置 + BLE + app_init(屏断电) */
    irq_enable();

    HB(2, 400);         /* 初始化完成：慢闪 2 下 */

    /* ---- 复现断电版的 app_refresh()：EPD_Init → 刷 → DeInit ---- */
    EPD_Init();         /* PB1 拉低上电 → RST → 0x12 → 配置 */
    HB(3, 120);         /* EPD_Init 完成，开始刷：快闪 3 下 */

    {
        static unsigned char bw[EPD_PLANE_BYTES];
        static unsigned char red[EPD_PLANE_BYTES];
        EPD_MakePattern_TriBars(bw, red);       /* 上白 / 中黑 / 下红 */
        EPD_Display(bw, red);                   /* 内部等 BUSY 释放 */
        EPD_DeInit();                           /* 断电版：0x10 深睡 + PB1 拉高 */
    }

    /* v6 新增：用灯色报告 BUSY 计时结果 */
    {
        int bt = EPD_GetBusyTicks();
        if (bt > 0 && bt < EPD_BUSY_TIMEOUT_MS) {
            gpio_write(GPIO_PB5, 0);            /* 绿：BUSY 正常释放 */
        } else if (bt >= EPD_BUSY_TIMEOUT_MS) {
            gpio_write(GPIO_PB4, 0);            /* 红：BUSY 一直没释放，超时 */
        } else {
            gpio_write(GPIO_PC4, 0);            /* 蓝：BUSY 从头到尾没拉起 */
        }
    }

    while (1) { }       /* 刷完死循环，不进主循环、不跑 blt_sleep_process */
}
```

**关键点**：v6 刷完就 `while(1)` 死循环，主循环里的 `blc_sdk_main_loop()` / `blt_sleep_process()` 一概不跑；开机后也没有任何手机连接进来。所以刷屏全程 RF 静默，峰值只有 EPD 升压的 8~9mA。

---

## 2. epd_ssd1680.c —— v6 的 EPD_WaitBusy

v6 唯一和 v4 不同的地方就在这里：BUSY 等待走纯 `clock_time()` 轮询，**不调 `blt_sleep_process()`**。

```c
static int g_busy_ticks = 0;
int EPD_GetBusyTicks(void) { return g_busy_ticks; }

void EPD_WaitBusy(int max_ms)
{
    g_busy_ticks = 0;
    while (EPD_BUSY_ACTIVE_HIGH ? gpio_read(EPD_PIN_BUSY)
                              : !gpio_read(EPD_PIN_BUSY)) {
        unsigned int t0 = clock_time();
        unsigned int dt;

        /* v6：纯软件空转 1ms 轮询 BUSY（16MHz tick -> 16000 = 1ms）*/
        while (clock_time() - t0 < 16000u) { }

        dt = (clock_time() - t0) / 16000u;
        if (dt == 0) dt = 1;
        g_busy_ticks += (int)dt;
        max_ms -= (int)dt;
        if (max_ms <= 0) break;
    }
}
```

其余 EPD 函数（`EPD_InitGpio` / `EPD_Reset` / `EPD_Init` / `EPD_Display` / `EPD_DeInit` / `EPD_MakePattern_TriBars`）v4 与 v6 机器码逐条一致，见工程源码。

PB1 电源处理（v6 与日常固件完全一致，**没有常态拉低**）：

```c
void EPD_InitGpio(void)
{
    /* ... 6 根信号线设为 GPIO，BUSY 加上拉 ... */

#if EPD_USE_PWR_PIN
    gpio_set_func(EPD_PIN_PWR, AS_GPIO);
    gpio_set_output_en(EPD_PIN_PWR, 1);
    /* P-channel LOW = rail ON，等升压电容充电 */
    gpio_write(EPD_PIN_PWR, EPD_PWR_ACTIVE_LEVEL);   /* = 0 */
    EPD_DELAY_MS(20);
#endif
}

void EPD_DeInit(void)
{
    EPD_WriteCmd(0x10);        /* deep sleep */
    EPD_WriteData(0x01);
    EPD_DELAY_MS(2);

#if EPD_USE_PWR_PIN
    gpio_write(EPD_PIN_PWR, !EPD_PWR_ACTIVE_LEVEL); /* 拉高 = 断电 */
#endif
}
```

---

## 3. epd_conf.h —— 引脚配置

```c
#define EPD_WIDTH   128
#define EPD_HEIGHT  250
#define EPD_PLANE_BYTES  ((EPD_WIDTH * EPD_HEIGHT) / 8)

/* 实测引脚（FPC -> 芯片 GPIO）*/
#define EPD_PIN_CS      GPIO_PD2    /* pin12 */
#define EPD_PIN_CLK     GPIO_PD7    /* pin13 */
#define EPD_PIN_MOSI    GPIO_PB7    /* pin14 */
#define EPD_PIN_DC      GPIO_PD3    /* pin11 */
#define EPD_PIN_RST     GPIO_PA1    /* pin10 */
#define EPD_PIN_BUSY    GPIO_PA0    /* pin9  */

/* 屏电源：PB1 -> R10 -> Q3(P-channel) gate，低导通 / 高断电 */
#define EPD_USE_PWR_PIN      1
#define EPD_PIN_PWR          GPIO_PB1
#define EPD_PWR_ACTIVE_LEVEL 0

#define EPD_USE_BS1_PIN      0
#define EPD_BUSY_ACTIVE_HIGH 1

#define EPD_SPI_DELAY_US     2
#define EPD_RESET_PULSE_MS   10
#define EPD_BUSY_TIMEOUT_MS  30000
#define EPD_GATE_LINES_LO    0xF9
#define EPD_GATE_LINES_HI    0x00
#define EPD_BORDER_WAVEFORM  0x05
#define EPD_DATA_ENTRY_MODE  0x01
```

---

## 4. app_cfg.h —— v6 相关宏

```c
#define CHIP_TYPE               CHIP_TYPE_825x
#define CLOCK_SYS_CLOCK_HZ      32000000

#define BLE_APP_PM_ENABLE               1
#define PM_DEEPSLEEP_RETENTION_ENABLE   0
#define CFG_BOOT_REFRESH                0
#define CFG_LED_DEBUG                   0
#define CFG_DAY_REFRESH                 1
#define CFG_LED_HEARTBEAT               0
#define CFG_TZ_HOURS                    8

/* 广播间隔 1600 = 1000ms；注意 v6 不跑主循环，广播实际不会发出去 */
#define CFG_ADV_INTERVAL        1600

/* 这三个宏由 build.ps1 -MinRefreshPoll 从命令行注入 */
#define CFG_MIN_REFRESH         1
#define CFG_MIN_V5              0
#define CFG_MIN_POLL            1
```

---

## 5. build.ps1 —— 相关片段

```powershell
param(
    [switch]$MinRefresh,
    [switch]$MinRefreshV5,
    [switch]$MinRefreshPoll,   # v6
    [string]$Sdk = ""
)

$suffix = if ($MinRefreshPoll) { "_minpoll" }
          elseif ($MinRefreshV5) { "_minv5" }
          elseif ($MinRefresh) { "_minrefresh" }
          else { "" }
$elf = Join-Path $root "out\calendar_tag$suffix.elf"
$bin = Join-Path $root "out\calendar_tag$suffix.bin"

$CFLAGS = @(
    "-ffunction-sections", "-fdata-sections",
    "-I$($root)\src", "-I$sdk", "-I$($sdk)\build\B85",
    "-I$($sdk)\vendor\common", "-I$($sdk)\drivers\B85", "-I$($sdk)\common",
    "-DCHIP_TYPE=CHIP_TYPE_825x",
    "-DBUILD_EPOCH=$epoch",
    "-DCFG_MIN_REFRESH=$(if ($MinRefresh -or $MinRefreshV5 -or $MinRefreshPoll) { 1 } else { 0 })",
    "-DCFG_MIN_V5=$(if ($MinRefreshV5) { 1 } else { 0 })",
    "-DCFG_MIN_POLL=$(if ($MinRefreshPoll) { 1 } else { 0 })",
    "-include", $cfg,
    "-Wall", "-O2", "-fpack-struct", "-fshort-enums",
    "-finline-small-functions", "-std=gnu99", "-fshort-wchar", "-fms-extensions"
)
```

---

## 6. v6 成功的必要条件（诊断结论）

v1~v5 失败、v6 成功的唯一实质差异是 **v6 复用了完整的 `user_init()` 初始化组**：

- `blc_pm_select_internal_32k_crystal()`
- `rf_drv_ble_init()`（写 analog 0x30=0x36、RF 寄存器）
- `blc_readFlashSize_autoConfigCustomFlashSector()` + `blc_app_loadCustomizedParameters_normal()`（flash 校准参数）
- `ble_app_init()`（含 `blc_initMacAddress` 读 flash）
- `app_init()` / `irq_enable()`

搭裸框架绕开这些，屏驱动依赖的电气状态没建立，表现为绿灯流程正常但屏无反应。已排除的假设：BUSY 等待方式（v6 纯轮询照样刷成）、断电时长（v5 断电 2000ms 失败）、屏驱动代码（v5/v6 逐条一致）、看门狗（v3/v5 都关了）。
