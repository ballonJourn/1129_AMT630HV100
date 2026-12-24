/*
 * PBAP 电话簿存储
 *
 * 协议栈通过 "PB" 指示逐条推送联系人, 最后用 "PC" 表示同步完成。
 * 这里维护一份固定容量的数组:
 *   - 首次写入时从 PSRAM 申请 (BT_MODULE_PHONEBOOK_MAX_NUM * 条目大小),
 *     不占用只有 1MB 的 SRAM 默认堆;
 *   - 断连/重新同步时整块释放;
 *   - 超出容量直接丢弃并打日志。
 *
 * 只由 bt_module 解析线程读写, 上层通过 bt_module_phonebook_get() 取副本。
 */

#include <rtthread.h>
#include <aic_osal.h>
#include "dev_config.h"
#include "bt_module.h"
#include "bt_module_internal.h"
#include "mw_log.h"

#if MW_BT_MODULE_ENABLE

static bt_phonebook_item_t *s_items = RT_NULL;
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

void bt_module_phonebook_reset(void)
{
    if (s_items != RT_NULL) {
        aicos_free(BT_MQ_POOL_MEM, s_items);
        s_items = RT_NULL;
    }
    s_count = 0;
}

void bt_module_phonebook_add(const char *name, const char *number)
{
    if ((name == RT_NULL) || (number == RT_NULL) || (number[0] == '\0'))
        return;

    if (s_items == RT_NULL) {
        s_items = aicos_malloc(BT_MQ_POOL_MEM, sizeof(bt_phonebook_item_t) *
                               BT_MODULE_PHONEBOOK_MAX_NUM);
        if (s_items == RT_NULL) {
            mw_loge("phonebook alloc %d bytes failed\n",
                    (int)(sizeof(bt_phonebook_item_t) * BT_MODULE_PHONEBOOK_MAX_NUM));
            return;
        }
        s_count = 0;
    }

    if (s_count >= BT_MODULE_PHONEBOOK_MAX_NUM) {
        mw_logw("phonebook full (%d), drop %s\n", s_count, number);
        return;
    }

    copy_str(s_items[s_count].name, BT_MODULE_PHONEBOOK_NAME_LEN, name);
    copy_str(s_items[s_count].number, BT_MODULE_NUMBER_LEN, number);
    s_count++;
}

int bt_module_phonebook_count(void)
{
    int count;

    rt_enter_critical();
    count = s_count;
    rt_exit_critical();

    return count;
}

bool bt_module_phonebook_get(int index, bt_phonebook_item_t *out)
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

bool bt_module_phonebook_find_name(const char *number, char *name, int name_len)
{
    int i;

    if ((number == RT_NULL) || (name == RT_NULL) || (name_len <= 0))
        return false;

    for (i = 0; i < s_count; i++) {
        if (rt_strcmp(s_items[i].number, number) == 0) {
            copy_str(name, name_len, s_items[i].name);
            return true;
        }
    }

    return false;
}

#endif /* MW_BT_MODULE_ENABLE */
