/* 占位注册表：还没有导出的素材时为空，页面回退到参考整屏图。
 * 导出素材后运行 tools/design_gen/gen.py 会覆盖本文件和同目录的 scene_*.c */
#include <stddef.h>
#include "design_scene.h"

const sc_page_t *design_scene_find(const char *name)
{
    (void)name;
    return NULL;
}
