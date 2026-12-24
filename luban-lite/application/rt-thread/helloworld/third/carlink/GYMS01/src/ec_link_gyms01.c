/*
 * Copyright (C) 2020-2025 ArtInChip Technology Co. Ltd
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Desc: 手机互联(亿连 ECTinyPlus) D21x(D211) 平台适配层
 *
 * 与 D13x 版本(third/carlink/eclink_demo/src/ec_link.c)的差异:
 *  1. 使用 GYMS01 RV64 版 libECTinyPlus.a 与配套 inc 头文件(由 SConscript 按平台选择)
 *  2. IECCallBack 扩展为 14 个回调(OTA 拆分为 5 个, 新增天气/手机通知/BulkData),
 *     未使用的回调给空实现, 避免野指针
 *  3. ECConfig 增加扩展配置句柄: EC_createECConfig() -> ECConfig::handle,
 *     EC_initialize 后 EC_destroyECConfig() 释放
 *  4. ECQRInfo 增加 auth 加密方式字段
 *  5. EC_setLogInfo 必须在 EC_initialize 之前调用(否则丢失初始化阶段日志)
 */

#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include "aic_osal.h"
#include "mpp_fb.h"
#include "mpp_mem.h"
#include "frame_allocator.h"
#include "mpp_decoder.h"
#include "mpp_log.h"
#include "mpp_ge.h"
#include "lvgl/lvgl.h"
#include "ECTiny.h"
#include "ECTypes.h"
#include "dev_config.h"
#include "dev_state.h"
#include "vehicle_param.h"

#if MW_CARLINK_EC_ENABLE

#define SAVE_VIDEO_DATA_TO_FILE 0
#define EC_VIDEO_AREA 0
/* 二维码测试界面开关:
 * 1 = EC_initialize 后直接把二维码画在当前屏幕上(测试用, 不依赖 UI 页面);
 *     连接成功自动隐藏, 断开/手机退出自动恢复
 * 0 = 只上报 URL 到 vehicle data(VEH_CARLINK_URL_STATUS), 由 UI link_logic 页面渲染
 */
#define EC_QR_UI_TEST 0

#define EC_AP_TEST_SSID   "wifi_ECTinyPlus_d211"
#define EC_AP_TEST_PASSWORD   "12345678"
#define EC_RT_WLAN_DEVICE_AP_NAME  "wlan1"
#define EC_FRAME_SIZE 60*1024

static IECCallBack       mListener;
static IECVideoPlayer    mVideoPlayer;
static ECConfig          mConfig;
static ECMirrorConfig    mMirrorConfig;

static volatile bool mEcinit = false;

static struct aicfb_screeninfo g_screen_info = {0};

static struct mpp_fb *mMppfb = NULL;
static bool mPlay = false;
static struct mpp_decoder* mDec = NULL;
static rt_mutex_t video_mutex = NULL;

static uint64_t mLastTime = 0;
static int mFps = 0;
static uint64_t  timeDifference = 0;
static uint64_t  FRAME_INTERVAL_US = 66; // 25 FPS = 40ms
static uint32_t packSize = 0;
static uint16_t g_video_width = CARLINK_EC_WIDTH;
static uint16_t g_video_height = CARLINK_EC_HEIGHT;
static uint16_t g_video_x = 0;
static uint16_t g_video_y = 0;

static char carlink_url[256] = {0};

const char *get_carlink_url(void) {
    return carlink_url;
}

static long long get_now_us(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000000ll + tv.tv_usec;
}

static uint64_t get_now_ms_modern(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (ts.tv_nsec + 500000) / 1000000;
}

/* ============ 调试打印(联调用) ============
 * 统一前缀 [carlink], 带自 start_carlink 起的相对时间戳;
 * 全流程打点: AP启动 -> 手机扫码连接 -> CONNECT_SUCCEED -> 镜像授权/启动 -> 首帧
 * 排查时 grep "[carlink]" 即可看完整时间线
 */
#define EC_SDK_LOG_LEVEL  EC_LOG_LEVEL_INFO  /* 调试期开 INFO 看连接协商过程; 量产调回 EC_LOG_LEVEL_ERROR */

static int64_t g_ec_t0 = 0; /* start_carlink 时刻(us), 打相对时间戳用 */

#define EC_LOGT(fmt, ...)                                                   \
    do {                                                                    \
        long long _ms = (get_now_us() - g_ec_t0) / 1000;                    \
        printf("[carlink][%lld.%03llds] " fmt "\n", _ms / 1000, _ms % 1000, \
               ##__VA_ARGS__);                                              \
    } while (0)

static const char *ec_conn_status_str(ECConnectedStatus s)
{
    switch (s) {
    case EC_CONNECT_STATUS_DEVICE_ATTACHED:       return "DEVICE_ATTACHED";
    case EC_CONNECT_STATUS_DEVICE_DEATTACHED:     return "DEVICE_DEATTACHED";
    case EC_CONNECT_STATUS_CONNECTING:            return "CONNECTING";
    case EC_CONNECT_STATUS_CONNECT_FAILED:        return "CONNECT_FAILED";
    case EC_CONNECT_STATUS_CONNECT_SUCCEED:       return "CONNECT_SUCCEED";
    case EC_CONNECT_STATUS_DISCONNECTED:          return "DISCONNECTED";
    case EC_CONNECT_STATUS_APP_EXIT:              return "APP_EXIT";
    case EC_CONNECT_STATUS_INTERRUPTED_BY_APP:    return "INTERRUPTED_BY_APP";
    default:                                      return "UNKNOWN";
    }
}

static const char *ec_mirror_status_str(ECMirrorStatus s)
{
    switch (s) {
    case EC_MIRROR_STATUS_MIRROR_AUTH_PENDING:    return "MIRROR_AUTH_PENDING(等待手机确认投屏授权)";
    case EC_MIRROR_STATUS_MIRROR_STARTED:         return "MIRROR_STARTED";
    case EC_MIRROR_STATUS_MIRROR_FAILED:          return "MIRROR_FAILED";
    case EC_MIRROR_STATUS_MIRROR_STOPPED:         return "MIRROR_STOPPED";
    default:                                      return "UNKNOWN";
    }
}

static const char *ec_transport_str(ECTransportType t)
{
    switch (t) {
    case EC_TRANSPORT_ANDROID_WIFI:      return "ANDROID_WIFI";
    case EC_TRANSPORT_IOS_WIFI_APP:      return "IOS_WIFI_APP";
    case EC_TRANSPORT_IOS_WIFI_AIRPLAY:  return "IOS_WIFI_AIRPLAY";
    case EC_TRANSPORT_ANDROID_USB_ADB:   return "ANDROID_USB_ADB";
    case EC_TRANSPORT_ANDROID_USB_AOA:   return "ANDROID_USB_AOA";
    case EC_TRANSPORT_IOS_USB_EAP:       return "IOS_USB_EAP";
    case EC_TRANSPORT_IOS_USB_MUX:       return "IOS_USB_MUX";
    case EC_TRANSPORT_IOS_USB_AIRPLAY:   return "IOS_USB_AIRPLAY";
    case EC_TRANSPORT_IOS_USB_LIGHTNING: return "IOS_USB_LIGHTNING";
    default:                             return "UNKNOWN";
    }
}

static const char *ec_status_msg_str(int s)
{
    static const char *tbl[] = {
        "USER_NOT_AUTH_DEBUG",        /* 0: USB调试未授权 */
        "APP_NOT_RUNNING",            /* 1: 手机App未运行 */
        "APP_FOREGROUND",             /* 2: deprecated */
        "APP_FOREGROUND_SAME",        /* 3 */
        "APP_FOREGROUND_SPLIT",       /* 4 */
        "APP_BACKGROUND_SAME",        /* 5 */
        "APP_BACKGROUND_SPLIT",       /* 6 */
        "APP_SCREENLOCKED",           /* 7: 手机锁屏 */
        "APP_UNSCREENLOCKED",         /* 8 */
        "APP_NAVI_STARTED",           /* 9 */
        "APP_NAVI_STOPPED",           /* 10 */
        "SWITCH_AOA_FAIL",            /* 11 */
        "3RD_APP_H_NOT_SUPPORT",      /* 12 */
        "3RD_APP_H_SUPPORT",          /* 13 */
        "APP_VR_STARTED",             /* 14 */
        "APP_VR_STOPPED",             /* 15 */
        "ACQUIRE_BT_A2DP",            /* 16 */
        "ACQUIRE_BT_A2DP_NO_PLAY",    /* 17 */
        "SWITCH_TO_SYSTEM_MAIN_PAGE", /* 18 */
        "LAUNCH_PHONE_APP",           /* 19 */
        "APP_TALKIE_STARTED",         /* 20 */
        "APP_TALKIE_STOPPED",         /* 21 */
        "APP_MUSIC_PENDING",          /* 22 */
        "APP_MUSIC_PLAYING",          /* 23 */
        "APP_MUSIC_PAUSED",           /* 24 */
        "APP_MUSIC_STOPPED",          /* 25 */
        "SWITCH_TO_FRONT",            /* 26 */
        "OPEN_BT_PHONE",              /* 27 */
        "OPEN_BT_SETTING",            /* 28 */
        "TALKIE_MUTE",                /* 29 */
        "TALKIE_NON_MUTE",            /* 30 */
        "TALKIE_NON_LOGIN",           /* 31 */
        "SWITCH_EASYCONN_TO_BG",      /* 32 */
        "HU_BT_NOT_MATCH",            /* 33 */
        "ENABLE_UPLOAD_GPS",          /* 34 */
        "DISABLE_UPLOAD_GPS",         /* 35 */
        "ENABLE_ACCESSIBILITY",       /* 36 */
        "DISABLE_ACCESSIBILITY",      /* 37 */
        "START_DLNA_SERVICE",         /* 38 */
        "STOP_DLNA_SERVICE",          /* 39 */
    };
    if (s < 0 || s >= (int)(sizeof(tbl) / sizeof(tbl[0])))
        return "UNKNOWN";
    return tbl[s];
}

/* D21x 走 GE blt 渲染路径, 不使用 D13x 的 VE 直填 framebuffer 方式
 * (对应 D13x 版本中 #ifdef AIC_CHIP_D13X 的 USE_VE_FILL_FB 分支) */

static int ge_bitblt(struct ge_bitblt *blt)
{
    int ret = 0;
    struct mpp_ge *ge = mpp_ge_open();

    if (!ge) {
        loge("open ge device error\n");
    }

    ret = mpp_ge_bitblt(ge, blt);
    if (ret < 0) {
        loge("bitblt task failed\n");
        return ret;
    }

    ret = mpp_ge_emit(ge);
    if (ret < 0) {
        loge("emit task failed\n");
        return ret;
    }

    ret = mpp_ge_sync(ge);
    if (ret < 0) {
        loge("ge sync fail\n");
        return ret;
    }

    mpp_ge_close(ge);

    return 0;
}

#ifdef AIC_PAN_DISPLAY
static u32 g_fb_buf_index = 0;
#endif

static struct aicfb_screeninfo *get_screen_info(void)
{
    struct mpp_fb *fb = NULL;
    int ret;

    if (g_screen_info.width)
        return &g_screen_info;

    fb = mpp_fb_open();
    if (!fb)
        return NULL;

    ret = mpp_fb_ioctl(fb, AICFB_GET_SCREENINFO, &g_screen_info);
    if (ret) {
        loge("get screen info failed\n");
        return NULL;
    }

    mpp_fb_close(fb);
    return &g_screen_info;
}

static void ui_layer_buf_sync(void)
{
#ifdef AIC_PAN_DISPLAY
    struct ge_bitblt blt = {0};
    struct aicfb_screeninfo *info = NULL;
    uint8_t *src_buf = NULL, *dst_buf = NULL;

    info = get_screen_info();
    if (info == NULL)
        return;

    if (g_fb_buf_index) {
        src_buf = info->framebuffer + info->smem_len;
        dst_buf = info->framebuffer;
    } else {
        src_buf = info->framebuffer;
        dst_buf = info->framebuffer + info->smem_len;
    }

    blt.src_buf.buf_type    = MPP_PHY_ADDR;
    blt.src_buf.phy_addr[0] = (u32)(long)src_buf;
    blt.src_buf.format      = info->format;
    blt.src_buf.stride[0]   = info->stride;
    blt.src_buf.size.width  = info->width;
    blt.src_buf.size.height = info->height;
    blt.dst_buf.buf_type    = MPP_PHY_ADDR;
    blt.dst_buf.phy_addr[0] = (u32)(long)dst_buf;
    blt.dst_buf.format      = info->format;
    blt.dst_buf.stride[0]   = info->stride;
    blt.dst_buf.size.width  = info->width;
    blt.dst_buf.size.height = info->height;
    ge_bitblt(&blt);
#endif
}

static void render_frame(struct mpp_fb* fb, struct mpp_frame* frame,
                         u32 offset_x, u32 offset_y, u32 width, u32 height,
                         u32 layer_id)
{
    struct ge_bitblt blt;
    struct aicfb_screeninfo *info = NULL;
    struct aicfb_layer_data layer = {0};
#ifdef AIC_PAN_DISPLAY
    u32 disp_buf_addr;
    u32 fb0_buf_addr;
#endif
    u32 dst_buf_addr;

    info = get_screen_info();
    if (info == NULL)
        return;

    if (layer_id == AICFB_LAYER_TYPE_UI) {
        layer.layer_id = AICFB_LAYER_TYPE_UI;
        layer.rect_id = 0;
        if (mpp_fb_ioctl(fb, AICFB_GET_LAYER_CONFIG, &layer) < 0) {
            loge("get ui layer config failed\n");
            return;
        }

#ifdef AIC_PAN_DISPLAY
        disp_buf_addr = (u32)layer.buf.phy_addr[0];
        fb0_buf_addr = (u32)(unsigned long)info->framebuffer;
        /* Switch the double-buffer */
        if (disp_buf_addr == fb0_buf_addr) {
            dst_buf_addr = fb0_buf_addr + info->smem_len;
            g_fb_buf_index = 1;
        } else {
            dst_buf_addr = fb0_buf_addr;
            g_fb_buf_index = 0;
        }
#else
        dst_buf_addr = layer.buf.phy_addr[0];
#endif
    } else {
        layer.layer_id = AICFB_LAYER_TYPE_VIDEO;
        if (mpp_fb_ioctl(fb, AICFB_GET_LAYER_CONFIG, &layer) < 0) {
            loge("get video layer config failed\n");
            return;
        }
        dst_buf_addr = layer.buf.phy_addr[0];
    }

    memset(&blt, 0, sizeof(struct ge_bitblt));
    memcpy(&blt.src_buf, &frame->buf, sizeof(struct mpp_buf));

    blt.dst_buf.buf_type = MPP_PHY_ADDR;
    blt.dst_buf.phy_addr[0] = dst_buf_addr;
    blt.dst_buf.format = info->format;
    blt.dst_buf.stride[0] = info->stride;
    blt.dst_buf.size.width = info->width;
    blt.dst_buf.size.height = info->height;
    blt.dst_buf.crop_en = 1;

    blt.dst_buf.crop.x = offset_x;
    blt.dst_buf.crop.y = offset_y;
    blt.dst_buf.crop.width = blt.src_buf.crop.width;
    blt.dst_buf.crop.height = blt.src_buf.crop.height;

    ge_bitblt(&blt);

#ifdef AIC_PAN_DISPLAY
    if (layer_id == AICFB_LAYER_TYPE_UI) {
        /* display at last */
        mpp_fb_ioctl(fb, AICFB_PAN_DISPLAY, &g_fb_buf_index);
        mpp_fb_ioctl(fb, AICFB_WAIT_FOR_VSYNC, 0);
        ui_layer_buf_sync();
    }
#endif
}

/* ---------------- IECCallBack 14 个回调 ---------------- */

#if EC_QR_UI_TEST
/* 测试二维码界面: 画在 LVGL 当前活动屏幕上 */
static lv_obj_t *g_qr_test_obj = NULL;

static void ec_qrcode_test_show(void *arg)
{
    if (g_qr_test_obj != NULL || carlink_url[0] == '\0')
        return;

    lv_color_t bg_color = lv_color_white();
    lv_color_t fg_color = lv_color_black();

    g_qr_test_obj = lv_qrcode_create(lv_screen_active());
    lv_qrcode_set_dark_color(g_qr_test_obj, fg_color);
    lv_qrcode_set_light_color(g_qr_test_obj, bg_color);
    lv_qrcode_set_size(g_qr_test_obj, 300);
    lv_qrcode_update(g_qr_test_obj, carlink_url, strlen(carlink_url));
    lv_obj_center(g_qr_test_obj);
    lv_obj_set_style_border_color(g_qr_test_obj, bg_color, 0);
    lv_obj_set_style_border_width(g_qr_test_obj, 5, 0);
    printf("[carlink] QR test UI show, url=%s\n", carlink_url);
}

static void ec_qrcode_test_hide(void *arg)
{
    if (g_qr_test_obj == NULL)
        return;
    lv_obj_delete(g_qr_test_obj);
    g_qr_test_obj = NULL;
}
#endif

static uint64_t g_conn_ok_us = 0; /* CONNECT_SUCCEED 时刻, 用于算首帧延迟 */
static int g_first_frame_done = 0;

static void onECConnectStatus(ECConnectedStatus status, ECTransportType type) {
    EC_LOGT("onConnectStatus: %s, transport=%s", ec_conn_status_str(status), ec_transport_str(type));
    switch (status) {
        case EC_CONNECT_STATUS_DEVICE_ATTACHED: {
            break;
        }
        case EC_CONNECT_STATUS_DEVICE_DEATTACHED: {
            break;
        }
        case EC_CONNECT_STATUS_CONNECTING: {
            break;
        }
        case EC_CONNECT_STATUS_CONNECT_FAILED: {
            /* 常见原因: 手机未连上本机热点/扫码后未装App/App未放行 */
            EC_LOGT("hint: check phone joined AP ssid=%s, app installed/permission", EC_AP_TEST_SSID);
            break;
        }
        case EC_CONNECT_STATUS_CONNECT_SUCCEED: {
            g_conn_ok_us = get_now_us();
            g_first_frame_done = 0;
#if EC_QR_UI_TEST
            /* 手机已接入, 撤掉测试二维码再开始投屏 */
            lv_async_call(ec_qrcode_test_hide, NULL);
#endif
            // 开始投屏(必须在连接成功后调用)
            EC_LOGT(">>> EC_startMirror");
            EC_startMirror();
            break;
        }
        case EC_CONNECT_STATUS_DISCONNECTED: {
#if EC_QR_UI_TEST
            lv_async_call(ec_qrcode_test_show, NULL);
#endif
            EC_LOGT("mirror session ended");
            break;
        }
        case EC_CONNECT_STATUS_APP_EXIT: {
#if EC_QR_UI_TEST
            lv_async_call(ec_qrcode_test_show, NULL);
#endif
            EC_LOGT("phone app exited");
            break;
        }
        case EC_CONNECT_STATUS_INTERRUPTED_BY_APP: {
#if EC_QR_UI_TEST
            lv_async_call(ec_qrcode_test_show, NULL);
#endif
            EC_LOGT("interrupted by app");
            break;
        }
    }
}

static void onMirrorStatus(ECMirrorStatus status)
{
    EC_LOGT("onMirrorStatus: %s", ec_mirror_status_str(status));
}

static void onECStatusMessage(ECStatusMessage status)
{
    EC_LOGT("onStatusMessage(%d): %s", status, ec_status_msg_str(status));
}

static void onCallAction(ECCallType type, const char *name, const char *number)
{
    printf("onCallAction type:%d, name:%s, number:%s\n", type, name, number);
}

static void onMirrorInfoChanged(const ECVideoInfo *info)
{
    /* 当前版本该回调不会被触发, 实际分辨率以 IECVideoPlayer::start 为准 */
    printf("onMirrorInfoChanged\n");
}

static void onOTAUpdateCheckResult(const ECOTAInfo *info, int count)
{
    printf("onOTAUpdateCheckResult count:%d\n", count);
}

static void onOTAUpdateProgress(const char *sid, uint8_t *data, uint32_t dataLength, float progress)
{
    printf("onOTAUpdateProgress progress:%f\n", progress);
}

static void onOTAUpdateCompleted(const char *sid)
{
    printf("onOTAUpdateCompleted sid:%s\n", sid ? sid : "");
}

static void onOTAUpdateError(int32_t errCode, const char *sid)
{
    printf("onOTAUpdateError errCode:%d\n", errCode);
}

static void onPhoneAppHUD(const ECNavigationHudInfo *data)
{
    printf("[demo]onPhoneAppHUD begin \n");
    printf("[demo]onPhoneAppHUD end \n");
}

static void onQueryTime(const char* dateTime, unsigned int dateTimeLen) {
    printf("onQueryTime dateTime=[%s],dateTimeLen=%d \n", dateTime, dateTimeLen);
}

static void onWeatherReceived(const char *data, int32_t length)
{
    printf("onWeatherReceived len:%d\n", length);
}

static void onPhoneNotification(const ECPhoneNotification *notification)
{
    printf("onPhoneNotification\n");
}

static void onBulkDataReceived(const void *data, unsigned int length)
{
    printf("onBulkDataReceived len:%d\n", length);
}

/* ---------------- IECVideoPlayer ---------------- */

static void videoStart(int width, int height)
{
    EC_LOGT("videoStart: request %dx%d", width, height);
    rt_mutex_take(video_mutex, RT_WAITING_FOREVER);
    if(mPlay){
        EC_LOGT("videoStart: already playing, ignore");
        rt_mutex_release(video_mutex);
        return;
    }

    int len = EC_FRAME_SIZE*1.1;
    int type = MPP_CODEC_VIDEO_DECODER_MJPEG;
    int rot_flip_flag = 0;
    int ver_scale = 0;
    int hor_scale = 0;
    struct mpp_fb *fb = NULL;
    int out_format = MPP_FMT_ABGR_8888;
    int ret;

    fb = mpp_fb_open();
    if (!fb) {
        EC_LOGT("videoStart: mpp_fb_open FAILED");
    } else {
        mMppfb = fb;
    }

    // 1. create mpp_decoder
    mDec = mpp_decoder_create(type);
    if (!mDec) {
        EC_LOGT("videoStart: mpp_decoder_create(MJPEG) FAILED");
        rt_mutex_release(video_mutex);
        return;
    }

    struct decode_config config;
    config.bitstream_buffer_size = (len + 1023) & (~1023);
    config.extra_frame_num = 0;
    config.packet_count = 1;
    config.pix_fmt = out_format;

    if(rot_flip_flag) {
        EC_LOGT("rot_flip_flag: %d", rot_flip_flag);
        mpp_decoder_control(mDec, MPP_DEC_INIT_CMD_SET_ROT_FLIP_FLAG, &rot_flip_flag);
    }

    if(ver_scale || hor_scale) {
        struct mpp_scale_ratio scale;
        scale.hor_scale = hor_scale;
        scale.ver_scale = ver_scale;
        mpp_decoder_control(mDec, MPP_DEC_INIT_CMD_SET_SCALE, &scale);
    }

    // 2. init mpp_decoder
    ret = mpp_decoder_init(mDec, &config);
    if (ret < 0) {
        EC_LOGT("videoStart: mpp_decoder_init FAILED ret=%d (bitstream buf=%d)", ret, config.bitstream_buffer_size);
        mpp_decoder_destory(mDec);
        mDec = NULL;
        rt_mutex_release(video_mutex);
        return;
    }
    EC_LOGT("videoStart: decoder ready (bitstream buf=%d)", config.bitstream_buffer_size);
    mPlay = true;
    rt_mutex_release(video_mutex);
}

static void videoPlay(const void *data, unsigned int len)
{
    rt_mutex_take(video_mutex, RT_WAITING_FOREVER);
    if(!mPlay){
        rt_mutex_release(video_mutex);
        return;
    }
    static uint64_t mLastFrameTime = 0;
    static uint64_t mAccumulatedTime = 0;
    static int err_get_packet = 0, err_decode = 0, err_get_frame = 0;

    // 统一使用毫秒时间函数
    uint64_t mCurrentTime = get_now_ms_modern();

    // 首帧保护
    if (mLastFrameTime == 0) {
        mLastFrameTime = get_now_ms_modern();
    }

    // FPS统计
    mFps++;
    packSize = packSize + len;
    mAccumulatedTime += (mCurrentTime - mLastFrameTime);
    if (mAccumulatedTime >= 1000) {
        EC_LOGT("FPS = %d, bitrate = %d KB/s | err: packet=%d decode=%d frame=%d",
                mFps, packSize / 1024, err_get_packet, err_decode, err_get_frame);
        mFps = 0;
        packSize = 0;
        mAccumulatedTime = 0;
    }

    mLastFrameTime = get_now_ms_modern();
    int ret = 0;

    // 3. get an empty packet from mpp_decoder
    struct mpp_packet packet;
    memset(&packet, 0, sizeof(struct mpp_packet));
    ret = mpp_decoder_get_packet(mDec, &packet, len);
    if (ret < 0) {
        err_get_packet++;
        if (err_get_packet % 30 == 1)
            EC_LOGT("get_packet FAIL ret=%d (decoder too busy / buf full), len=%u", ret, len);
        rt_mutex_release(video_mutex);
        return;
    }

    // 4. copy data to packet
    memcpy(packet.data, data, len);
    packet.size = len;
    packet.flag = PACKET_FLAG_EOS;

    // 5. put the packet to mpp_decoder
    mpp_decoder_put_packet(mDec, &packet);

    // 6. decode
    ret = mpp_decoder_decode(mDec);
    if(ret < 0) {
        err_decode++;
        if (err_decode % 30 == 1)
            EC_LOGT("decode FAIL ret=%d (bad JPEG stream from phone?)", ret);
        rt_mutex_release(video_mutex);
        return;
    }

    // 7. get a decoded frame
    struct mpp_frame frame;
    memset(&frame, 0, sizeof(struct mpp_frame));
    ret = mpp_decoder_get_frame(mDec, &frame);
    if (ret < 0) {
        err_get_frame++;
        if (err_get_frame % 30 == 1)
            EC_LOGT("get_frame FAIL ret=%d", ret);
        rt_mutex_release(video_mutex);
        return;
    }

    // 首帧打点: 从手机 CONNECT_SUCCEED 到第一帧上屏的延迟
    if (!g_first_frame_done) {
        g_first_frame_done = 1;
        EC_LOGT(">>> FIRST FRAME %dx%d rendered, %lldms since CONNECT_SUCCEED",
                frame.buf.size.width, frame.buf.size.height,
                g_conn_ok_us ? (get_now_us() - g_conn_ok_us) / 1000 : -1);
    }

    // 8. Render the data to Framebuffer
    render_frame(mMppfb, &frame, g_video_x, g_video_y, 0, 0, AICFB_LAYER_TYPE_UI);

    vehicle_set_data(VEH_CARLINK_CONNECTED, 1);

    // 9. return this frame
    mpp_decoder_put_frame(mDec, &frame);
    rt_mutex_release(video_mutex);
}

static void videoStop()
{
    rt_thread_t self = rt_thread_self();
    EC_LOGT("videoStop called by %s", self ? self->name : "?");
    rt_mutex_take(video_mutex, RT_WAITING_FOREVER);
    if(!mPlay){
        EC_LOGT("videoStop: not playing, ignore");
        rt_mutex_release(video_mutex);
        return;
    }
    if(mDec)
        mpp_decoder_destory(mDec);
    if(mMppfb)
        mpp_fb_close(mMppfb);
    mPlay = false;
    vehicle_set_data(VEH_CARLINK_CONNECTED, 0);
    rt_mutex_release(video_mutex);
}

static void ec_init(void)
{
    printf("------------------begin------------------\n");

    // 互联回调函数设置(14 个回调全部赋值, 未使用的给空实现)
    memset(&mListener, 0, sizeof(mListener));
    mListener.onECConnectStatus      = onECConnectStatus;
    mListener.onMirrorStatus         = onMirrorStatus;
    mListener.onECStatusMessage      = onECStatusMessage;
    mListener.onCallAction           = onCallAction;
    mListener.onMirrorInfoChanged    = onMirrorInfoChanged;
    mListener.onOTAUpdateCheckResult = onOTAUpdateCheckResult;
    mListener.onOTAUpdateProgress    = onOTAUpdateProgress;
    mListener.onOTAUpdateCompleted   = onOTAUpdateCompleted;
    mListener.onOTAUpdateError       = onOTAUpdateError;
    mListener.onPhoneAppHUD          = onPhoneAppHUD;
    mListener.onQueryTime            = onQueryTime;
    mListener.onWeatherReceived      = onWeatherReceived;
    mListener.onPhoneNotification    = onPhoneNotification;
    mListener.onBulkDataReceived     = onBulkDataReceived;

    memset(&mVideoPlayer, 0, sizeof(mVideoPlayer));
    mVideoPlayer.start = videoStart;
    mVideoPlayer.play  = videoPlay;
    mVideoPlayer.stop  = videoStop;

    memset(&mConfig, 0, sizeof(mConfig));
    //UUID:GYMS04XXXXXX000001
    //snprintf(mConfig.uuid, sizeof(mConfig.uuid), "%s", "HNCX04XXXXXX000001");
    snprintf(mConfig.uuid, sizeof(mConfig.uuid), "%s", "GYMS04XXXXXX000001");
    sprintf(mConfig.versionName, "%s", ECSDK_VERSION);
    sprintf(mConfig.mediaModel, "%s", "mediaModel");
    sprintf(mConfig.carBrand, "%s", "carbit");
    sprintf(mConfig.carModel, "%s", "fcm362k");
    sprintf(mConfig.carConfig, "%s", "Plus");
    mConfig.supportBTCall = 0;
    mConfig.supportConnect = EC_SUPPORT_CONNECT_ANDROID_WIFI | EC_SUPPORT_CONNECT_IPHONE_WIFI;
    mConfig.supportFunction = EC_SUPPORT_FUNCTION_WIFI_QR_CONNECT;
    mConfig.socketTimeoutPeriod = 10;
    mConfig.enableDpi = 1;
    mConfig.dpi = 170;
    /* 扩展配置句柄: 初始化完成后即可销毁 */
    mConfig.handle = EC_createECConfig();

    memset(&mMirrorConfig, 0, sizeof(mMirrorConfig));
    mMirrorConfig.screenDirection = EC_SCREEN_DIRECTION_HORIZONTAL;
    mMirrorConfig.width = g_video_width;
    mMirrorConfig.height = g_video_height;
    mMirrorConfig.type = EC_VIDEO_TYPE_JPEG;
    mMirrorConfig.quality = EC_FRAME_SIZE;
    mMirrorConfig.screenPhysicsWidth = 15.5;
    mMirrorConfig.screenPhysicsHeight = 8.7;
#if EC_VIDEO_AREA
    // 异形屏参数设置
    ECVideoView view = {
        1,
        {1, 0,0,1024,600},
        {1,0,0,1024,600}
    };
    mMirrorConfig.viewConfig = view;
#endif

    /* 日志: 必须在 EC_initialize 之前设置, 否则丢失初始化阶段日志 */
    EC_setLogInfo(EC_SDK_LOG_LEVEL);
    EC_LOGT("EC_initialize begin: uuid=%s, connect=ANDROID_WIFI|IPHONE_WIFI", mConfig.uuid);

    // ECTiny 初始化
    EC_initialize(&mConfig, &mMirrorConfig, &mVideoPlayer, &mListener);
    EC_LOGT("EC_initialize done, waiting phone scan QR to connect");

    /* 初始化完成后即可销毁扩展配置句柄 */
    EC_destroyECConfig(mConfig.handle);

    if (video_mutex == NULL) {
        video_mutex = rt_mutex_create("video_lock", RT_IPC_FLAG_PRIO);
        if (video_mutex == NULL) {
            loge("Failed to create video mutex!");
            return;
        }
    }
    rt_thread_mdelay(1000);

    // 生成二维码 url
    ECQRInfo info = {0};
    strcpy(info.ssid, EC_AP_TEST_SSID);
    strcpy(info.pwd, EC_AP_TEST_PASSWORD);
    strcpy(info.auth, "WPA2");
    strcpy(info.ip, "192.168.169.1");
    info.action = EC_QR_ACTION_WIFI_AP_MODE_CUSTOMIZED | EC_QR_ACTION_WIFI_AP_MODE_ANDROID;

    const char* url = EC_generateQRCodeUrl(&info);
    if (url == NULL) {
        EC_LOGT("generate QR URL FAILED");
        loge("Failed to generate QR code URL!");
        return;
    }

    /* 注意: 二维码里的 ip 必须与 AP 的实际网关 IP 一致, 手机连上热点后才能连到设备 */
    EC_LOGT("QR url: %s", url);
    EC_LOGT("QR info: ssid=%s pwd=%s auth=%s ip=%s", info.ssid, info.pwd, info.auth, info.ip);
    memset(carlink_url, 0, sizeof(carlink_url));
    strncpy(carlink_url, url, sizeof(carlink_url) - 1);
    vehicle_set_data(VEH_CARLINK_URL_STATUS, 1);

#if EC_QR_UI_TEST
    /* 测试模式: 异步调用(LVGL 线程外不可直接操作 UI)把二维码画到当前屏幕 */
    lv_async_call(ec_qrcode_test_show, NULL);
#endif

    while(mEcinit){
        rt_thread_mdelay(2000);
    }
    return;
}

/* 注册客户端连接/断开事件 */
static void ap_event_handler(int event, struct rt_wlan_buff *buff, void *parameter) {
    struct rt_wlan_info *info = (buff && buff->data) ? (struct rt_wlan_info *)buff->data : RT_NULL;
    switch (event) {
        case RT_WLAN_EVT_AP_START:
            EC_LOGT("AP started, ssid=%s", EC_AP_TEST_SSID);
            break;
        case RT_WLAN_EVT_AP_ASSOCIATED:
            if (info)
                EC_LOGT("phone joined AP: mac=%02x:%02x:%02x:%02x:%02x:%02x",
                        info->bssid[0], info->bssid[1], info->bssid[2],
                        info->bssid[3], info->bssid[4], info->bssid[5]);
            else
                EC_LOGT("phone joined AP");
            break;
        case RT_WLAN_EVT_AP_DISASSOCIATED:
            EC_LOGT("phone left AP");
            break;
        default:
            EC_LOGT("wlan event %d", event);
            break;
    }
}

void set_carlink_display_info(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    g_video_x       = x;
    g_video_y       = y;
    g_video_width   = w;
    g_video_height  = h;
}

void start_wifi_ap(void)
{
    EC_LOGT("start_wifi_ap begin");
    int ret;

    //保持调用和wifi 命令一样的接口验证
    rt_wlan_set_mode(EC_RT_WLAN_DEVICE_AP_NAME, RT_WLAN_AP);

    ret = rt_wlan_start_ap(EC_AP_TEST_SSID, EC_AP_TEST_PASSWORD);
    if (ret < 0) {
        EC_LOGT("!!! WiFi start ap FAILED ret=%d (check wlan1/AP mode support)", ret);
    } else {
        EC_LOGT("WiFi start ap ok, ssid=%s pwd=%s", EC_AP_TEST_SSID, EC_AP_TEST_PASSWORD);
    }

    rt_thread_mdelay(200);
    /* 在AP启动后注册 */
    rt_wlan_register_event_handler(RT_WLAN_EVT_AP_START, ap_event_handler, RT_NULL);
    rt_wlan_register_event_handler(RT_WLAN_EVT_AP_ASSOCIATED, ap_event_handler, RT_NULL);
    rt_wlan_register_event_handler(RT_WLAN_EVT_AP_DISASSOCIATED, ap_event_handler, RT_NULL);
    rt_thread_mdelay(3000);
    if(!mEcinit){
        mEcinit = true;
        ec_init();
    }
}

static void canlink_start_thread(void *param) {
    EC_LOGT("carlink thread: waiting boot animation...");
    while (get_boot_animation_status() < ANIMATION_STATE_END) {
        rt_thread_mdelay(100);
    }
    rt_thread_mdelay(200);
    start_wifi_ap();
}

void start_carlink(void) {
    rt_thread_t thread;
    g_ec_t0 = get_now_us();
    set_carlink_display_info(0, 0, 1024, 600);
    EC_LOGT("start_carlink, display area %dx%d@(%d,%d)", 1024, 600, 0, 0);

    thread = rt_thread_create("canlink_start_thread", canlink_start_thread, RT_NULL,
                                  8192, 12, 10);
    if (thread != RT_NULL) {
        rt_thread_startup(thread);
    } else {
        EC_LOGT("!!! create carlink thread FAILED");
        rt_kprintf("create carlink thread failed!\n");
        return;
    }
}

#endif /* MW_CARLINK_EC_ENABLE */
