#include "button_manager.h"
#include "window_manager.h"
#include "aic_ui.h"
#include "design_nav.h"
#include "selfcheck.h"
#include "key_common.h"
#include "dev_config.h"
#include "audio_manage.h"

typedef enum {
  BUTTON_STATE_CALL,
  BUTTONG_STATE_NON_CALL,
} button_state_e;

typedef enum {
  BUTTON_ID_SHORT_UP   = 17,
  BUTTON_ID_SHORT_DOWN = 18,
  BUTTON_ID_SHORT_SET  = 10,
  BUTTON_ID_SHORT_BACK = 8
} button_id_e;

static click_e current_click        = CLICK_END;
static button_state_e current_state = BUTTONG_STATE_NON_CALL;

/* 按键音: 实体按键和屏幕虚拟按键都走这里。CLICK_END 是清除标记, 不响 */
static void key_feedback(click_e click)
{
#if MW_AUDIO_KEYTONE_ENABLE
    if (click != CLICK_END)
        audio_manage_key_chime();
#else
    (void)click;
#endif
}

void button_manager_set_click(click_e click) 
{
    if (checkself_get_state() != CHECK_STATE_FINISHED /*|| get_demonstration_state()*/ ) 
        return  ;

    key_feedback(click);
    current_click = click;
}

click_e button_manager_get_click() {
    return current_click;
}

static void handle_non_call_state() {
    design_nav_click(current_click);   /* 旧的按窗口分发（home/menu/phone_manager_click）已由设计稿页面接管 */
}

static void handle_call_state() 
{

}

void button_manager_handle() 
{
    if (current_state == BUTTON_STATE_CALL)
        handle_call_state();
    else
        handle_non_call_state();
}

void button_manager_refresh() 
{
    if (button_manager_get_click() == CLICK_END)
        return;

    current_state = BUTTONG_STATE_NON_CALL;
    button_manager_handle();
    button_manager_set_click(CLICK_END);
}

void button_manager_event(uint8_t id) 
{
    if (checkself_get_state() != CHECK_STATE_FINISHED /*|| get_demonstration_state()*/ ) 
        return  ;

    if (current_click != CLICK_END)
        return;

#if MW_ADC_KEY_ENABLE || MW_IO_KEY_ENABLE || MW_CAN_IO_KEY_ENABLE || MW_UART_IO_KEY_ENABLE
    switch (id) 
    {
      case UP_KEY_SHORT_PR:
        current_click = CLICK_SHORT_UP;
        break;
      case MODE_KEY_SHORT_PR:
        current_click = CLICK_SHORT_DOWN;
        break;
      case SET_KEY_SHORT_PR:
        current_click = CLICK_SHORT_SET;
        break;
      case BACK_KEY_SHORT_PR:
        current_click = CLICK_SHORT_BACK;
        break;
      case BACK_KEY_LONG_PR:
        current_click = CLICK_LONG_BACK;
        break;
      case SET_KEY_LONG_PR :
        current_click = CLICK_LONG_SET;
        break;
      case HOME_KEY_SHORT_PR:
        current_click = CLICK_SHORT_HOME;
        break;
      default:
        break;
    }
#endif

    if (current_click != CLICK_END)
        key_feedback(current_click);

    // LV_LOG_WARN("Event ID = %u processed.", id);
}
