/* 由 tools/design_gen/gen.py 生成，不要手改 */
#include <string.h>
#include "design_scene.h"

extern const sc_page_t scene_link_wait;
extern const sc_page_t scene_dvr;
extern const sc_page_t scene_music;
extern const sc_page_t scene_music_call;
extern const sc_page_t scene_music_hangup;
extern const sc_page_t scene_link_nav;
extern const sc_page_t scene_set_lang;
extern const sc_page_t scene_set_volume;
extern const sc_page_t scene_set_bt;
extern const sc_page_t scene_set_display;
extern const sc_page_t scene_set_time;
extern const sc_page_t scene_set_unit;
extern const sc_page_t scene_set_bright;
extern const sc_page_t scene_set_system;
extern const sc_page_t scene_set_ota;
extern const sc_page_t scene_ota_hmi;
extern const sc_page_t scene_set_fault;
extern const sc_page_t scene_reverse;
extern const sc_page_t scene_status;
extern const sc_page_t scene_home_comfort;
extern const sc_page_t scene_home_nolink;
extern const sc_page_t scene_home_call;
extern const sc_page_t scene_home_sport;
extern const sc_page_t scene_home_eco;

static const sc_page_t *const all[] = {
    &scene_link_wait,
    &scene_dvr,
    &scene_music,
    &scene_music_call,
    &scene_music_hangup,
    &scene_link_nav,
    &scene_set_lang,
    &scene_set_volume,
    &scene_set_bt,
    &scene_set_display,
    &scene_set_time,
    &scene_set_unit,
    &scene_set_bright,
    &scene_set_system,
    &scene_set_ota,
    &scene_ota_hmi,
    &scene_set_fault,
    &scene_reverse,
    &scene_status,
    &scene_home_comfort,
    &scene_home_nolink,
    &scene_home_call,
    &scene_home_sport,
    &scene_home_eco,
};

const sc_page_t *design_scene_find(const char *name)
{
    for (unsigned i = 0; i < sizeof all / sizeof all[0]; i++)
        if (!strcmp(all[i]->name, name))
            return all[i];
    return NULL;
}
