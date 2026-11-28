/**
 * @file    ble_app.h
 * @brief   本工程自己的 BLE 从机（不再依赖 vendor/acl_peripheral_demo）
 */
#ifndef __BLE_APP_H__
#define __BLE_APP_H__

/* 链路层 + 主机栈初始化、注册 ATT 表、打开广播。
 * 必须在 main() 的 user_init 里调用一次。 */
void ble_app_init(void);

/* 广播开关（对时完可以关掉省电，目前常开）*/
void ble_app_adv(int on);

/* 刷屏前让 RF 完全静默：断开当前连接 + 关广播 + 等断连真正完成。
 * 目的是把 RF 尖峰从刷屏电流里拿掉（和 v6 无连接刷屏等价）。
 * 刷完必须调 ble_app_resume() 恢复广播，否则手机再也连不上。*/
void ble_app_quiesce(void);
void ble_app_resume(void);

#endif /* __BLE_APP_H__ */
