/* 最小配置下 finsh 的导出宏展开不了(现成的 hmi_key 命令一样),检查时把它置空,只验证其余部分。 */
#include <rtthread.h>
#undef MSH_CMD_EXPORT_ALIAS
#define MSH_CMD_EXPORT_ALIAS(c, a, d)
