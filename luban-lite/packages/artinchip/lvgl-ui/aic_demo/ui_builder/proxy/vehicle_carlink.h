#ifndef VEHICLE_CARLINK_H
#define VEHICLE_CARLINK_H

#include <stdbool.h>
#include <stddef.h>

/* 【PLACEHOLDER】手机互联（亿联）配对信息 —— 设计稿 1.2「亿联未连接」：
 *   "设备名称：ABCD-1234"、"扫码连接"（二维码）、"扫描二维码下载 APP"。
 *
 * 现状：连接状态已有（数据总线 VEH_CARLINK_CONNECTED，由 carlink 模块写入），设备名和二维码内容没有接口。
 * 待确认：设备名 / 二维码的内容从 carlink 的哪里取（VEH_CARLINK_URL_STATUS 表示"有 url"，疑似与二维码有关）。
 * 本文件只定接口，实现恒为"不可用"。
 */

/** 本机设备名（如 "ABCD-1234"）；不可用返回 false，buf 置空串 */
/** 亿联是否已连接（数据总线 VEH_CARLINK_CONNECTED） */
bool vehicle_carlink_is_connected(void);

bool vehicle_carlink_get_device_name(char *buf, size_t len);

/** 二维码要编码的内容；不可用返回 false，buf 置空串 */
bool vehicle_carlink_get_qr_payload(char *buf, size_t len);


/* 后端：carlink 模块（third/carlink）能给出设备名 / 二维码内容后注册，界面和本文件都不用改（和 vehicle_bt 一样）。
 * 未注册时这两个接口仍是"不可用"。 */
typedef struct {
    bool (*get_device_name)(char *buf, size_t len);
    bool (*get_qr_payload)(char *buf, size_t len);
} vehicle_carlink_backend_t;
void vehicle_carlink_register_backend(const vehicle_carlink_backend_t *ops);

#endif
