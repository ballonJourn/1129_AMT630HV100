#include <stdio.h>
#include "carlink_ey_audio.h"
#include "config/hcn_config.h"

static int ey_bt_play_state_callback(BT_PLAY_STATE_E state, unsigned short samplerate, unsigned char channel)
{
    printf("\r\ney_bt_play_state_callback state %d samplerate %d channel %d\r\n", state, samplerate, channel);
    return 0;
}

static int ey_bt_a2dp_pcm_data_callback(unsigned char* buffer, unsigned short length)
{
    return 0;
}

static int ey_bt_hfp_spk_pcm_data_callback(unsigned char* buffer, unsigned short length)
{
    
    return 0;
}

#if 0
static int ey_bt_hfp_mic_pcm_data_callback(unsigned char* buffer, unsigned short length)
{
    return 0;
}
#endif

int carlink_ey_audio_init()
{
#ifndef HCN_AUDIO_MANAGE_ENABLE
    /* audio_manage 模块接管 BT PCM 回调注册;此处占位注册仅在未启用时生效 */
    bt_sw_cfg_t bt_sw_cfg = {0};

    bt_sw_cfg.play_state_cb       = ey_bt_play_state_callback;
    bt_sw_cfg.a2dp_cb               = ey_bt_a2dp_pcm_data_callback;
    bt_sw_cfg.hfp_spk_cb           = ey_bt_hfp_spk_pcm_data_callback;
    //bt_sw_cfg.hfp_mic_cb           = ey_bt_hfp_mic_pcm_data_callback;

    fsc_bt_register_pcm_interface((void*)&bt_sw_cfg);
#endif
    return 0;
}