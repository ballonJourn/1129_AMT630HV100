#ifndef POP_TIP_PAGE_H
#define POP_TIP_PAGE_H
#include <stdbool.h>
/* pop_tip 呈现层接口（实现：design_ui/design_pop_tip_page.c）。业务逻辑见 pop_tip_manager.c */
void pop_tip_page_show(const char *bg_src, const char *icon_src, const char *text);
void pop_tip_page_set_text(const char *text);
void pop_tip_page_hide(void);
bool pop_tip_page_is_visible(void);
#endif
