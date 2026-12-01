#include "tl_common.h"
#include "drivers.h"
#include "stack/ble/ble.h"
#include "stack/ble/service/ble_ll_ota.h"
#include "app_config.h"

extern void user_init_normal(void);
extern void user_init_deepRetn(void);
extern void main_loop(void);

_attribute_ram_code_ void irq_handler(void) {
    irq_blt_sdk_handler();
}

_attribute_ram_code_ int main(void) {
    /* 内部 32K RC：deep retention 唤醒的时钟源（开源骨架一致） */
    blc_pm_select_internal_32k_crystal();
    /* OTA 分区：dual-bank 124KB @ 0x00000 / 0x20000。必须在 cpu_wakeup_init()
     * 之前调用，让 cpu_wakeup_no_deepretn_back_init() 正确初始化 ota_program_offset。
     * 固件约 60KB，两个 bank 都装得下，且不碰 0x76000 的原厂 MAC。 */
    bls_ota_set_fwSize_and_fwBootAddr(124, 0x20000);
    cpu_wakeup_init();

    /* 关键：判断是否 deep retention 唤醒，走快速恢复分支 */
    int deepRetWakeUp = pm_is_MCU_deepRetentionWakeup();

    rf_drv_init(RF_MODE_BLE_1M);
    gpio_init(!deepRetWakeUp);

#if (CLOCK_SYS_CLOCK_HZ == 16000000)
    clock_init(SYS_CLK_16M_Crystal);
#elif (CLOCK_SYS_CLOCK_HZ == 24000000)
    clock_init(SYS_CLK_24M_Crystal);
#endif

    blc_app_loadCustomizedParameters();

    if (deepRetWakeUp) {
        user_init_deepRetn();
    } else {
        user_init_normal();
    }

    while (1) {
        main_loop();
    }
}
