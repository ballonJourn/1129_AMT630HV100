#ifndef LAMP_FLASH_H
#define LAMP_FLASH_H
// 使用方：top_bar（EPB 闪/ParkLamp=2/安全带>5km/h/tb_pack_low≤10%）、alarm_view 紧急文字。
// 契约：登记控件销毁前必须 unregister（或由页面销毁链 lamp_flash_deinit 兜底）；
//  否则定时器将在控件销毁后≤500ms 解引用悬垂指针。
#include "awtk.h"

BEGIN_C_DECLS

ret_t lamp_flash_init(void);               
ret_t lamp_flash_register(widget_t* w);    
ret_t lamp_flash_unregister(widget_t* w);  
ret_t lamp_flash_deinit(void);             

END_C_DECLS
#endif
