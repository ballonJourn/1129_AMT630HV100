#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ECTiny.h"

#define SAVE_VIDEO_DATA_TO_FILE 0
#define EC_VIDEO_AREA 0

static IECCallBack *mListener = NULL;
static IECVideoPlayer *mVideoPlayer = NULL;
static ECConfig*   mConfig = NULL;
static ECMirrorConfig* mMirrorConfig = NULL;


static void onECConnectStatus(ECConnectedStatus status, ECTransportType type) {
    printf("onECConnectStatus status:%d, type:%d\n", status, type);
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
            break;
        }
        case EC_CONNECT_STATUS_CONNECT_SUCCEED: {
            // 开始投屏
            EC_startMirror();

            // 查询时间
            EC_queryTime();

            // 允许手机下发手机系统消息通知
            // EC_requestPhoneNotification(1);

            break;
        }
        case EC_CONNECT_STATUS_DISCONNECTED: {
            break;
        }
        case EC_CONNECT_STATUS_APP_EXIT: {
            break;
        }
        case EC_CONNECT_STATUS_INTERRUPTED_BY_APP: {
            break;
        }
    }
}

static void onMirrorStatus(ECMirrorStatus status)
{
    printf("onMirrorStatus status:%d\n", status);
}

static void onECStatusMessage(ECStatusMessage status)
{
    printf("onECStatusMessage status:%d\n", status);
}

static void onCallAction(ECCallType type, const char *name, const char *number)
{
    printf("onCallAction type:%d, name:%s, number:%s\n", type, name, number);
}

static void onMirrorInfoChanged(const ECVideoInfo *info)
{
    printf("onMirrorInfoChanged\n");
}

static void onOTAUpdateCheckResult(const ECOTAInfo *info, int count)
{
    printf("onOTAUpdateCheckResult count=%d\n", count);
}

static void onOTAUpdateProgress(const char *sid, uint8_t *data, uint32_t dataLength, float progress)
{
    printf("onOTAUpdateProgress sid=%s, dataLength=%u, progress=%.2f\n", sid, dataLength, progress);
}

static void onOTAUpdateCompleted(const char *sid)
{
    printf("onOTAUpdateCompleted sid=%s\n", sid);
}

static void onOTAUpdateError(int32_t errCode, const char *sid)
{
    printf("onOTAUpdateError errCode=%d, sid=%s\n", errCode, sid ? sid : "(null)");
}

static void onPhoneAppHUD(const ECNavigationHudInfo *data)
{
    printf("[demo]onPhoneAppHUD begin \n");
    printf("[demo]onPhoneAppHUD end \n");
}

static void onQueryTime(const char* dateTime, unsigned int dateTimeLen) {
    printf("onQueryTime dateTime=[%s],dateTimeLen=%d \n", dateTime, dateTimeLen);
}

static void onBulkDataReceived(const void *data, unsigned int length) {
    printf("onBulkDataReceived len=%u \n", length);
}

static void onWeatherReceived(const char *data, int32_t length){
    printf("onWeatherReceived Weather=[%s],Len=%d \n", data, length);
}

static void onPhoneNotification(const ECPhoneNotification *notification)
{
    printf("[demo]onPhoneNotification begin \n");
    printf("appName=[%s]\n", notification->appName);
    printf("title=[%s]\n", notification->title);
    printf("context=[%s]\n", notification->context);
    printf("dateTime=[%s]\n", notification->dateTime);
    printf("appIconFormat=%d, appIconLength=%d\n", notification->appIconFormat, notification->appIconLength);
    printf("[demo]onPhoneNotification end \n");
}

static void videoStart(int width, int height)
{
    printf("videoStart\n");
}

static void videoPlay(const void *data, unsigned int len)
{
#if SAVE_VIDEO_DATA_TO_FILE
    // 速度太快，限制帧率
    usleep(30*1000);

    static unsigned int order = 0;
    char fileName[24] = "";
    snprintf(fileName, sizeof(fileName), "video_%04u.jpeg", order++);
    FILE *file = fopen(fileName, "wb");
    if (file) {
        fwrite(data, len, 1, file);
        fclose(file);
    }

#endif
}

static void videoStop()
{
    printf("videoStop\n");
}


int main(int argc, char** argv)
{
    printf("------------------begin------------------\n");

    // 互联回调函数设置
    mListener = malloc(sizeof(IECCallBack));
    memset(mListener, 0, sizeof(IECCallBack));
    mListener->onECConnectStatus = onECConnectStatus;
    mListener->onMirrorStatus = onMirrorStatus;
    mListener->onECStatusMessage = onECStatusMessage;
    mListener->onCallAction = onCallAction;
    mListener->onMirrorInfoChanged = onMirrorInfoChanged;
    mListener->onOTAUpdateCheckResult = onOTAUpdateCheckResult;
    mListener->onOTAUpdateProgress = onOTAUpdateProgress;
    mListener->onOTAUpdateCompleted = onOTAUpdateCompleted;
    mListener->onOTAUpdateError = onOTAUpdateError;
    mListener->onPhoneAppHUD = onPhoneAppHUD;
    mListener->onQueryTime = onQueryTime;
    mListener->onWeatherReceived = onWeatherReceived;
    mListener->onPhoneNotification = onPhoneNotification;
    mListener->onBulkDataReceived = onBulkDataReceived;

    mVideoPlayer = (IECVideoPlayer*)malloc(sizeof(IECVideoPlayer));
    memset(mVideoPlayer, 0, sizeof(IECVideoPlayer));
    mVideoPlayer->start = videoStart;
    mVideoPlayer->play = videoPlay;
    mVideoPlayer->stop = videoStop;

    mConfig = (ECConfig*)malloc(sizeof(ECConfig));
    memset(mConfig, 0, sizeof(ECConfig));
    snprintf(mConfig->uuid, sizeof(mConfig->uuid), "%s", "UUID123456789"); // 必填项：车机唯一标识符，用于激活授权；由32位以内字母和数字组成，每台设备唯一
    sprintf(mConfig->versionName, "%s", ECSDK_VERSION); // SDK版本号，填写ECSDK_VERSION宏即可
    // 以下四项为可选项，默认不配置；需要向手机APP展示车机信息时再填写
    // sprintf(mConfig->mediaModel, "%s", "mediaModel"); // 车机多媒体型号，互联成功之后会显示在手机APP左上角，例：哈弗、WEY
    // sprintf(mConfig->carBrand, "%s", "carbit"); // 车机品牌，例：哈弗、WEY
    // sprintf(mConfig->carModel, "%s", "fcm362k"); // 车机型号，例：H6、VV7S
    // sprintf(mConfig->carConfig, "%s", "Plus"); // 车机配置信息，例：尊享版、风尚版
    mConfig->supportBTCall = 0;
    mConfig->dpi = 0;                      // 车机屏幕DPI，根据屏幕实际DPI填写；不启用DPI算法时填0
    mConfig->enableDpi = 0;                // 是否启用基于DPI的新布局算法，默认填0；填1时需同时保证dpi>0才会生效
    mConfig->supportConnect = EC_SUPPORT_CONNECT_ANDROID_WIFI | EC_SUPPORT_CONNECT_IPHONE_WIFI; // 支持的连接方式，可通过或运算组合
    mConfig->supportFunction = EC_SUPPORT_FUNCTION_WIFI_QR_CONNECT;                            // 支持的功能特性，可通过或运算组合
    mConfig->disableShowCallInfo = 0;      // 是否屏蔽通话信息显示，1=屏蔽，0=不屏蔽
    mConfig->disablePageInRVMap = 0;       // 是否屏蔽部分页面显示，0=不屏蔽，取值参考ECDisablePageInRVMap
    mConfig->socketTimeoutPeriod = 10;

    mMirrorConfig = (ECMirrorConfig*)malloc(sizeof(ECMirrorConfig));
    memset(mMirrorConfig, 0, sizeof(ECMirrorConfig));
    mMirrorConfig->screenDirection = EC_SCREEN_DIRECTION_HORIZONTAL;
    mMirrorConfig->width = 800;             // 视频宽度（像素）
    mMirrorConfig->height = 480;            // 视频高度（像素）
    mMirrorConfig->type = EC_VIDEO_TYPE_JPEG; // 视频格式
    mMirrorConfig->quality = 25 * 1024;     // 视频质量：JPEG为每帧最大字节数，H264固定4*1024*1024
#if EC_VIDEO_AREA
    // 异形屏参数设置
    ECVideoView view = {
        1,                      // exsit：是否存在异形屏配置，1=存在，0=不存在
        {1, 0,50,700,380},      // viewArea：视图区域 {present, X偏移, Y偏移, 宽, 高}，相对屏幕区域
        {1,0,0,600,380}         // safeArea：安全区域 {present, X偏移, Y偏移, 宽, 高}，相对视图区域
    };
    mMirrorConfig->viewConfig = view;
#endif

    // 设置日志
    EC_setLogInfo(EC_LOG_LEVEL_ALL);
    // ECTiny 初始化
    EC_initialize(mConfig, mMirrorConfig, mVideoPlayer, mListener);

    // 生成二维码 url
    // ECTinyPlus 提供两种二维码组合方案，二者均支持 iPhone（苹果AP热点）扫码，
    // 区别在于 Android 手机的连接方式。车机具备 P2P 能力时，优先采用方案一：
    ECQRInfo info = {0};
    strcpy(info.ssid,"DIRECT-abc");   // P2P GO设备SSID，建议以 DIRECT- 开头，否则部分手机可能搜不到
    strcpy(info.pwd,"12345678");
    strcpy(info.auth,"WPA");          // AP 加密方式，取值：WEP/WPA/WPA2/WPA3，建议填写（为空则不带 auth 参数）
    strcpy(info.ip,"192.168.43.26");  // 车机 5G 无线热点 IP

    // —— 方案一（推荐）：P2P GO + 苹果AP ——
    //    车机作为 P2P GO，而 P2P GO 本身就是一个软 AP，开启后同时具备 P2P 和 AP 两种接入能力：
    //    Android 手机以 P2P 客户端（GC）身份接入，iPhone 作为普通 Wi-Fi 客户端接入同一个 P2P GO
    strcpy(info.name,"DIRECT-abc");   // P2P GO设备名称，建议以 DIRECT- 开头（仅 P2P 方案需要）
    info.action = EC_QR_ACTION_WIFI_P2P_MODE | EC_QR_ACTION_WIFI_AP_MODE_CUSTOMIZED;

    // —— 方案二（备选）：安卓AP + 苹果AP ——
    //    Android 和 iPhone 均连接车机 5G AP 热点，仅在车机不具备 P2P 能力时使用
    // info.action = EC_QR_ACTION_WIFI_AP_MODE_ANDROID | EC_QR_ACTION_WIFI_AP_MODE_CUSTOMIZED;

    const char* url = EC_generateQRCodeUrl(&info);
    printf("url:%s\n",url);

    while (1) {
        usleep(1000*1000);
    }

    printf("------------------end------------------\n");
    return 0;
}

