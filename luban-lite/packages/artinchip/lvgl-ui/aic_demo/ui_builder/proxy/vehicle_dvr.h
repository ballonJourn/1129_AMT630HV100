#ifndef VEHICLE_DVR_H
#define VEHICLE_DVR_H

#include <stdint.h>
#include <stdbool.h>

/* 【PLACEHOLDER】行车记录仪操作接口 —— 设计稿 1.6：拍照 / 录制 / 加锁 / 录音 / 前后切换 / 回放 / 循环时间 / 设置。
 *
 * 现状（D211）：预览已有（vehicle_dvr_preview_start/stop、vehicle_get_dvr_playing，见 vehicle_data.h）；
 * 其余操作和状态都没有代理层接口。中间层 mw/dvr/mw_dvr.h 里已有可对应的函数，接入时参考：
 *   录制状态   dvr_get_rec_status()        开始/停止录像  dvr_api_rec_start() / dvr_api_rec_stop()
 *   加锁状态   dvr_get_lock_status()       录音状态       dvr_get_mic_status()
 *   视图(前后) dvr_get_view_mode()         其它命令       dvr_send_normal_cmd(cmd_id, cmd_par)
 *   视频/照片数量 dvr_get_video_list_count() / dvr_get_photo_list_count()
 * 这些命令会真实操作外接 USB 行车记录仪，没有真机不能验证，所以这里先不接，实现恒为"不可用"。
 */
typedef enum {
    VEHICLE_DVR_CAM_FRONT = 0,
    VEHICLE_DVR_CAM_REAR,
} vehicle_dvr_cam_e;

typedef struct {
    bool              online;          ///< 记录仪是否在线
    bool              recording;       ///< 正在录制
    bool              locked;          ///< 当前录像已加锁
    bool              mic_on;          ///< 录音开
    vehicle_dvr_cam_e camera;          ///< 当前视图：前 / 后
    uint16_t          loop_minutes;    ///< 循环录制时长（分钟），0 表示未知
} vehicle_dvr_state_t;

/** 取记录仪状态；不可用返回 false，out 清零 */
bool vehicle_dvr_get_state(vehicle_dvr_state_t *out);

/* 控制：0:已受理 -1:不可用 */
int vehicle_dvr_take_photo(void);
int vehicle_dvr_record_toggle(void);
int vehicle_dvr_lock_toggle(void);
int vehicle_dvr_mic_toggle(void);
int vehicle_dvr_switch_camera(void);
int vehicle_dvr_enter_playback(void);
int vehicle_dvr_set_loop_minutes(uint16_t minutes);

#endif
