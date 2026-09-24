// src/view/home_view/home_page_key.h — home 页按键入口（view_manager 按顶窗名分派）
#ifndef HOME_PAGE_KEY_H
#define HOME_PAGE_KEY_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t home_page_deal_key_up(void);
ret_t home_page_deal_key_down(void);
ret_t home_page_deal_key_set(void);
ret_t home_page_deal_key_back(void);

END_C_DECLS
#endif
