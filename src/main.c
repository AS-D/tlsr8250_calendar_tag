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

/* SDK 的完整睡眠入口（在预编译 lib 里，头文件未导出）。
 * 它会判断 sleep mask，允许时让芯片进 suspend，直到下一个 BLE 事件唤醒，
 * 醒来后走 blt_pm_process_sleep_wakeup 把射频/时钟恢复好。
 * 必须在主循环每轮调用：只设 mask 而不调它，芯片会一直在 active 空转，
 * 待机电流约 0.5mA，而不是标称的 0.065mA。*/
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
