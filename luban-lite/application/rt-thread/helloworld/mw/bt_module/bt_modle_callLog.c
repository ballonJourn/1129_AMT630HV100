/*
 * PBAP 通话记录存储
 *
 * AT#PK 拉取手机合并通话记录(telecom/cch), 协议栈通过 "PD" 指示逐条推送:
 *
 *     PD<类型数字><姓名>0xFF<号码>0xFF<时间戳>
 *
 * 类型数字来自 vCard 的 X-IRMC-CALL-DATETIME: 3=已拨 4=未接 5=已接。
 * 最后用 "PE" 表示同步完成。
 *
 * 存储方式与 bt_module_phonebook.c 一致: 首次写入时从 PSRAM 申请
 * (BT_MODULE_CALLLOG_MAX_NUM * 条目大小), 断连/重新同步时整块释放,
 * 超出容量直接丢弃并打日志。
 *
 * 只由 bt_module 解析线程读写, 上层通过 bt_module_calllog_get() 取副本。
 */

#include <rtthread.h>
#include <aic_osal.h>
#include "dev_config.h"
#include "bt_module.h"
#include "bt_module_internal.h"
#include "mw_log.h"

#if MW_BT_MODULE_ENABLE

static bt_call_log_item_t *s_items = RT_NULL;
static int s_count = 0;

static char *copy_str(char *dst, int size, const char *src)
{
    int len = (int)rt_strlen(src);

    if (len > size - 1)
        len = size - 1;

    rt_memcpy(dst, src, len);
    dst[len] = '\0';

    return dst;
}

void bt_module_calllog_reset(void)
{
    if (s_items != RT_NULL) {
        aicos_free(BT_MQ_POOL_MEM, s_items);
        s_items = RT_NULL;
    }
    s_count = 0;
}

void bt_module_calllog_add(uint8_t type, const char *name, const char *number,
                           const char *datetime)
{
    if ((number == RT_NULL) || (number[0] == '\0'))
        return;

    if (s_items == RT_NULL) {
        s_items = aicos_malloc(BT_MQ_POOL_MEM, sizeof(bt_call_log_item_t) *
                               BT_MODULE_CALLLOG_MAX_NUM);
        if (s_items == RT_NULL) {
            mw_loge("calllog alloc %d bytes failed\n",
                    (int)(sizeof(bt_call_log_item_t) * BT_MODULE_CALLLOG_MAX_NUM));
            return;
        }
        s_count = 0;
    }

    if (s_count >= BT_MODULE_CALLLOG_MAX_NUM) {
        mw_logw("calllog full (%d), drop %s\n", s_count, number);
        return;
    }

    s_items[s_count].type = type;
    copy_str(s_items[s_count].name, BT_MODULE_PHONEBOOK_NAME_LEN, name);
    copy_str(s_items[s_count].number, BT_MODULE_NUMBER_LEN, number);
    copy_str(s_items[s_count].datetime, BT_MODULE_DATETIME_LEN, datetime);
    s_count++;
}

int bt_module_calllog_count(void)
{
    int count;

    rt_enter_critical();
    count = s_count;
    rt_exit_critical();

    return count;
}

bool bt_module_calllog_get(int index, bt_call_log_item_t *out)
{
    bool ret = false;

    if (out == RT_NULL)
        return false;

    /* 与解析线程的 reset/add 互斥: 拷贝期间不允许调度切换 */
    rt_enter_critical();
    if ((index >= 0) && (index < s_count)) {
        rt_memcpy(out, &s_items[index], sizeof(*out));
        ret = true;
    }
    rt_exit_critical();

    return ret;
}

#endif /* MW_BT_MODULE_ENABLE */
