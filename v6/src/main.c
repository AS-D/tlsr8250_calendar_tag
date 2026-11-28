/**
 * @file    main.c
 * @brief   固件入口（替换 SDK 的 vendor/acl_peripheral_demo/main.c + vendor/common/main.c）
 *
 * 只做三件事：开机初始化 -> 开中断 -> 死循环里跑 BLE 协议栈和应用逻辑。
 * 刷屏、走时、落盘都在 app.c；BLE 在 ble_app.c；显示驱动在 epd_ssd1680.c。
 */
#include "tl_common.h"
#include "drivers.h"
#include "stack/ble/ble.h"

#include "app_cfg.h"
#include "ble_app.h"
#include "app.h"
#include "epd_ssd1680.h"    /* CFG_MIN_REFRESH 最小刷屏程序需要 */

/* SDK 的完整睡眠入口（在预编译 lib 里，头文件未导出）。
 * 它会判断 sleep mask，允许时让芯片进 suspend，直到下一个 BLE 事件唤醒。
 * 必须在主循环每轮调用：只设 mask 而不调它，芯片会一直在 active 空转。
 * 不声明会有 implicit declaration 警告，且会让构建脚本误判为编译失败。 */
extern int blt_sleep_process(void);

/* ─────────────────────────────────────────────────────────────────────── */
/* 中断入口：所有 BLE/RF/定时器中断都从这里进                              */
/* ─────────────────────────────────────────────────────────────────────── */
_attribute_ram_code_ void irq_handler(void)
{
    blc_sdk_irq_handler();
}

/* ─────────────────────────────────────────────────────────────────────── */
/* 三色灯：这块板是共阳，低电平点亮。不闪灯时全部输出高电平（灭），防止漏电 */
/* ─────────────────────────────────────────────────────────────────────── */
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

/* ─────────────────────────────────────────────────────────────────────── */
_attribute_no_inline_ static void user_init(void)
{
    led_all_off();
    wd_stop();

#if (CFG_DIAG_BOOT_BLINK)
    /* 诊断：开机绿灯快闪 3 次，肉眼确认新固件确实在跑。
     * 共阳低电平点亮；闪完恢复高电平熄灭。约 1.2 秒后进入正常初始化。*/
    for (int i = 0; i < 6; i++) {
        gpio_write(GPIO_PB5, (i & 1) ? 1 : 0);   /* 偶亮奇灭 */
        unsigned int t0 = clock_time();
        while (clock_time() - t0 < 200000u) { } /* ~200ms @16MHz */
    }
    gpio_write(GPIO_PB5, 1);
#endif

    /* 读 flash 容量、配置自定义扇区地址，然后加载 MAC/校准参数。
     * 顺序不能换：后者依赖前者算出来的扇区地址。*/
    blc_readFlashSize_autoConfigCustomFlashSector();
    blc_app_loadCustomizedParameters_normal();

    /* BLE 栈 + 广播（先开广播，后面刷屏时手机也能连上）*/
    ble_app_init();

    /* 屏 + 时间起点（默认不刷屏，见 app_cfg.h 的 CFG_BOOT_REFRESH）*/
    app_init();
}

int main(void)
{
#if (CFG_MIN_REFRESH)
    /* 绿灯（PB5，共阳低点亮）：闪 n 次，每次 on/off 各 ms */
    #define HB(n, ms) do {                                             \
        int _k;                                                        \
        for (_k = 0; _k < (n); _k++) {                                 \
            gpio_write(GPIO_PB5, 0); WaitMs(ms);                       \
            gpio_write(GPIO_PB5, 1); WaitMs(ms);                       \
        }                                                              \
    } while (0)

#if (CFG_MIN_V5)
    /* ── 最小刷屏程序 v5：v3 失败版的裸框架，只把断电时间 500ms→2000ms ──
     * v1 无 POR 失败；v2 加 500ms 断电仍失败；v3 补 wd_stop 仍失败；
     * v4 复用完整 user_init() 成功，但其中恰好含 1.6s 绿灯心跳的断电时间。
     * 本版不初始化 BLE/RF/flash/中断，只保留 cpu/clock/gpio/wd 和
     * “上电→深睡→PB1拉高断电 2s→重新上电→刷三色条”，用于验证
     * v1~v3 的真实根因是否只是“放电时间不够”。*/
    cpu_wakeup_init();
    clock_init(SYS_CLK_TYPE);
    gpio_init(1);
    wd_stop();                  /* SDK cstartup 默认 1 秒看门狗，必须先关 */
    led_all_off();
    HB(2, 200);                 /* 程序确实在跑 */

    EPD_InitGpio();             /* PB1 拉低，升压轨上电 20ms */
    EPD_Reset();
    EPD_WriteCmd(0x10);
    EPD_WriteData(0x01);
    WaitMs(2);
    gpio_write(GPIO_PB1, 1);    /* PB1 拉高，升压轨断电 */
    WaitMs(2000);               /* ★ 唯一改动：500ms → 2000ms */
    HB(2, 120);                 /* 断电等待结束 */

    EPD_Init();                 /* PB1 重新拉低上电 → RST → 0x12 → 配置 */
    HB(3, 100);                 /* 开始刷 */

    {
        static unsigned char bw[EPD_PLANE_BYTES];
        static unsigned char red[EPD_PLANE_BYTES];
        EPD_MakePattern_TriBars(bw, red);
        EPD_Display(bw, red);
    }

    gpio_write(GPIO_PB5, 0);    /* 刷完：绿灯常亮 */
    while (1) { }
#else
    /* ── 最小刷屏程序 v4：复用断电版的完整初始化框架 ───────────────── */
    /* ---- 与正常固件逐条一致的初始化 ---- */
#if (BLE_APP_PM_ENABLE)
    blc_pm_select_internal_32k_crystal();
#endif
    cpu_wakeup_init();
    clock_init(SYS_CLK_TYPE);
    rf_drv_ble_init();
    gpio_init(1);

    user_init();        /* led灭 + wd_stop + flash配置 + BLE + app_init(屏断电) */
    irq_enable();

#if CFG_PWR_INVERT_REFRESH
    /* 反相实验：先补一次开机 POR（拉低上电 20ms → 拉高断电），
     * 之后刷屏全程保持 PB1 断电，命令照发，Display 结束才拉低。 */
    gpio_set_func(GPIO_PB1, AS_GPIO);
    gpio_set_output_en(GPIO_PB1, 1);
    gpio_write(GPIO_PB1, 0); WaitMs(20);
    gpio_write(GPIO_PB1, 1);
#endif

    HB(2, 400);         /* 初始化完成：慢闪 2 下 */

    /* ---- 复现断电版的 app_refresh()：EPD_Init → 刷 → DeInit ---- */
#if CFG_PWR_INVERT_REFRESH
    EPD_Init();         /* PB1 保持高（断电），RST + 0x12 + 配置命令照发 */
    HB(3, 120);         /* EPD_Init 完成，开始刷：快闪 3 下 */
    {
        /* 验证版：全白（bw 全 0 / red 全 0），与残留三色条明显区分。
         * 若最终屏变全白 → 断电发命令确实生效；若还是三色条 → 是残留假象。 */
        EPD_Clear();                /* = EPD_Display(NULL, NULL) 全白无红 */
        EPD_DeInit();               /* 0x10 深睡（屏收不到），PB1 保持高 */
        gpio_write(GPIO_PB1, 0);    /* ★ 刷完才拉低上电 */
        WaitMs(20);
    }
#else
    EPD_Init();         /* PB1 重新拉低上电 → RST → 0x12 → 配置 */
    HB(3, 120);         /* EPD_Init 完成，开始刷：快闪 3 下 */

    {
        static unsigned char bw[EPD_PLANE_BYTES];
        static unsigned char red[EPD_PLANE_BYTES];
        EPD_MakePattern_TriBars(bw, red);       /* 上白 / 中黑 / 下红 */
        EPD_Display(bw, red);                   /* 内部等 BUSY 释放 */
        EPD_DeInit();                           /* 断电版：0x10 深睡 + PB1 拉高 */
    }
#endif

#if (CFG_MIN_POLL)
    /* 用灯色报告 BUSY 计时结果，定位“屏没响应”还是“刷完但看不见” */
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
#else
    gpio_write(GPIO_PB5, 0);    /* 刷完：绿灯常亮 */
#endif
    while (1) { }
#endif
#endif

#if (CFG_DIAG_PURE_SLEEP)
    /* ── 纯睡眠诊断 ─────────────────────────────────────────────────
     * 完全绕开 BLE 栈、屏驱动和应用逻辑：不广播、不初始化协议栈、
     * 连主循环都不进，只在 cpu_sleep_wakeup 上死睡 10 秒一循环。
     * 这样测到的就是"这颗芯片 + 这块板 + 屏断电"的真实底电流。
     * 唯一需要动的是 PB1：拉高把屏的 boost 关掉，否则屏会混进来。*/
    extern void blc_pm_select_internal_32k_crystal(void);

    cpu_wakeup_init();
    clock_init(SYS_CLK_TYPE);
    /* PM_WAKEUP_TIMER 靠 32k tick 计时，没有 32k 时钟源它就永远判"已到点"、
     * 立刻返回 —— 等于死循环空转（上一版 3.2mA 就是这个原因）。*/
    blc_pm_select_internal_32k_crystal();
    gpio_init(1);
    gpio_set_func(GPIO_PB1, AS_GPIO);
    gpio_set_output_en(GPIO_PB1, 1);
    gpio_write(GPIO_PB1, 1);           /* P-MOS 高 = boost 断 */

    while (1) {
        cpu_sleep_wakeup(SUSPEND_MODE, PM_WAKEUP_TIMER, 327680);  /* 10 s */
    }
#endif

#if (BLE_APP_PM_ENABLE)
    blc_pm_select_internal_32k_crystal();
#endif

    cpu_wakeup_init();
    clock_init(SYS_CLK_TYPE);
    rf_drv_ble_init();
    gpio_init(1);

    user_init();

    irq_enable();

    while (1) {
        blc_sdk_main_loop();        /* BLE 协议栈心跳，不阻塞 */
        app_loop();                 /* 走时 / 对时处理 / 刷屏决策 */
#if (BLE_APP_PM_ENABLE)
        blt_sleep_process();        /* 空闲瞬间进 suspend，广播事件自动唤醒 */
#endif
    }
    return 0;
}
