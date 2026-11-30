#include "vehicle_bt.h"
#include <string.h>

static const vehicle_bt_backend_t *s_be;

void vehicle_bt_register_backend(const vehicle_bt_backend_t *ops)
{
    s_be = ops;
}

/* 后端填的字符串不一定以 '\0' 结尾，统一在出口处截断。 */
#define TERMINATE(arr)   ((arr)[sizeof(arr) - 1] = '\0')

/* ---------------- 连接与设备列表 ---------------- */
bool vehicle_bt_get_state(vehicle_bt_state_t *out)
{
    vehicle_bt_state_t tmp;
    bool ok = false;

    memset(&tmp, 0, sizeof tmp);
    if (s_be && s_be->get_state)
        ok = s_be->get_state(&tmp);
    TERMINATE(tmp.name);
    if (!ok)
        memset(&tmp, 0, sizeof tmp);
    if (out)
        *out = tmp;
    return ok;
}

bool vehicle_bt_is_connected(void)
{
    vehicle_bt_state_t st;
    return vehicle_bt_get_state(&st) && st.connected;
}

uint8_t vehicle_bt_paired_count(void)
{
    uint8_t n;

    if (!s_be || !s_be->get_paired_count)
        return 0;
    n = s_be->get_paired_count();
    return n > VEHICLE_BT_DEV_MAX ? VEHICLE_BT_DEV_MAX : n;
}

bool vehicle_bt_get_paired(uint8_t idx, vehicle_bt_device_t *out)
{
    vehicle_bt_device_t tmp;
    bool ok = false;

    memset(&tmp, 0, sizeof tmp);
    if (s_be && s_be->get_paired && idx < vehicle_bt_paired_count())
        ok = s_be->get_paired(idx, &tmp);
    TERMINATE(tmp.name);
    if (!ok)
        memset(&tmp, 0, sizeof tmp);
    if (out)
        *out = tmp;
    return ok;
}

int vehicle_bt_connect(uint8_t idx)
{
    if (!s_be || !s_be->connect || idx >= vehicle_bt_paired_count())
        return -1;
    return s_be->connect(idx) == 0 ? 0 : -1;
}

int vehicle_bt_disconnect(void)
{
    if (!s_be || !s_be->disconnect)
        return -1;
    return s_be->disconnect() == 0 ? 0 : -1;
}

/* ---------------- 音乐 ---------------- */
bool vehicle_music_get(vehicle_music_t *out)
{
    vehicle_music_t tmp;
    bool ok = false;

    memset(&tmp, 0, sizeof tmp);
    if (s_be && s_be->get_music)
        ok = s_be->get_music(&tmp);
    if (ok) {
        TERMINATE(tmp.title);
        TERMINATE(tmp.artist);
        TERMINATE(tmp.album);
        TERMINATE(tmp.lyric);
        if ((int)tmp.state < VEHICLE_MUSIC_STOPPED || (int)tmp.state > VEHICLE_MUSIC_PAUSED)
            tmp.state = VEHICLE_MUSIC_STOPPED;
        if (tmp.duration_s > 0 && tmp.position_s > tmp.duration_s)     /* 进度不能超过总时长 */
            tmp.position_s = tmp.duration_s;
    } else {
        memset(&tmp, 0, sizeof tmp);
    }
    if (out)
        *out = tmp;
    return ok;
}

int vehicle_music_cmd(vehicle_music_cmd_e cmd)
{
    if (!s_be || !s_be->music_cmd)
        return -1;
    if ((int)cmd < VEHICLE_MUSIC_CMD_PLAYPAUSE || (int)cmd > VEHICLE_MUSIC_CMD_PREV)
        return -1;
    return s_be->music_cmd(cmd) == 0 ? 0 : -1;
}

/* ---------------- 通话 ---------------- */
bool vehicle_call_get(vehicle_call_t *out)
{
    vehicle_call_t tmp;
    bool ok = false;

    memset(&tmp, 0, sizeof tmp);
    if (s_be && s_be->get_call)
        ok = s_be->get_call(&tmp);
    TERMINATE(tmp.number);
    TERMINATE(tmp.name);
    TERMINATE(tmp.location);
    if ((int)tmp.state < VEHICLE_CALL_IDLE || (int)tmp.state > VEHICLE_CALL_ACTIVE)
        tmp.state = VEHICLE_CALL_IDLE;
    if (!ok || tmp.state == VEHICLE_CALL_IDLE) {
        /* 没有通话：只保留"最近一次通话时长"，供挂断提示使用 */
        uint32_t last = ok ? tmp.last_duration_s : 0;
        memset(&tmp, 0, sizeof tmp);
        tmp.last_duration_s = last;
        ok = false;
    }
    if (out)
        *out = tmp;
    return ok;
}

int vehicle_call_cmd(vehicle_call_cmd_e cmd)
{
    if (!s_be || !s_be->call_cmd)
        return -1;
    if ((int)cmd < VEHICLE_CALL_CMD_ANSWER || (int)cmd > VEHICLE_CALL_CMD_HANGUP)
        return -1;
    return s_be->call_cmd(cmd) == 0 ? 0 : -1;
}
