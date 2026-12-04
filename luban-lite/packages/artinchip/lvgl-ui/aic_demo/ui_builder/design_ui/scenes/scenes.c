/* 由 tools/design_gen/gen.py 生成，不要手改 */
#include <string.h>
#include "design_scene.h"
#include "design_theme.h"

extern const sc_page_t scene_day_dvr;
extern const sc_page_t scene_day_home_call;
extern const sc_page_t scene_day_home_comfort;
extern const sc_page_t scene_day_home_eco;
extern const sc_page_t scene_day_home_nolink;
extern const sc_page_t scene_day_home_sport;
extern const sc_page_t scene_day_link_nav;
extern const sc_page_t scene_day_link_wait;
extern const sc_page_t scene_day_music;
extern const sc_page_t scene_day_music_call;
extern const sc_page_t scene_day_music_hangup;
extern const sc_page_t scene_day_ota_hmi;
extern const sc_page_t scene_day_reverse;
extern const sc_page_t scene_day_set_bright;
extern const sc_page_t scene_day_set_bt;
extern const sc_page_t scene_day_set_display;
extern const sc_page_t scene_day_set_fault;
extern const sc_page_t scene_day_set_lang;
extern const sc_page_t scene_day_set_ota;
extern const sc_page_t scene_day_set_system;
extern const sc_page_t scene_day_set_time;
extern const sc_page_t scene_day_set_unit;
extern const sc_page_t scene_day_set_volume;
extern const sc_page_t scene_day_status;
extern const sc_page_t scene_dvr;
extern const sc_page_t scene_home_call;
extern const sc_page_t scene_home_comfort;
extern const sc_page_t scene_home_eco;
extern const sc_page_t scene_home_nolink;
extern const sc_page_t scene_home_sport;
extern const sc_page_t scene_link_nav;
extern const sc_page_t scene_link_wait;
extern const sc_page_t scene_music;
extern const sc_page_t scene_music_call;
extern const sc_page_t scene_music_hangup;
extern const sc_page_t scene_ota_hmi;
extern const sc_page_t scene_reverse;
extern const sc_page_t scene_set_bright;
extern const sc_page_t scene_set_bt;
extern const sc_page_t scene_set_display;
extern const sc_page_t scene_set_fault;
extern const sc_page_t scene_set_lang;
extern const sc_page_t scene_set_ota;
extern const sc_page_t scene_set_system;
extern const sc_page_t scene_set_time;
extern const sc_page_t scene_set_unit;
extern const sc_page_t scene_set_volume;
extern const sc_page_t scene_status;

static const sc_page_t *const all_night[] = {
    &scene_dvr,
    &scene_home_call,
    &scene_home_comfort,
    &scene_home_eco,
    &scene_home_nolink,
    &scene_home_sport,
    &scene_link_nav,
    &scene_link_wait,
    &scene_music,
    &scene_music_call,
    &scene_music_hangup,
    &scene_ota_hmi,
    &scene_reverse,
    &scene_set_bright,
    &scene_set_bt,
    &scene_set_display,
    &scene_set_fault,
    &scene_set_lang,
    &scene_set_ota,
    &scene_set_system,
    &scene_set_time,
    &scene_set_unit,
    &scene_set_volume,
    &scene_status,
};

static const sc_page_t *const all_day[] = {
    &scene_day_dvr,
    &scene_day_home_call,
    &scene_day_home_comfort,
    &scene_day_home_eco,
    &scene_day_home_nolink,
    &scene_day_home_sport,
    &scene_day_link_nav,
    &scene_day_link_wait,
    &scene_day_music,
    &scene_day_music_call,
    &scene_day_music_hangup,
    &scene_day_ota_hmi,
    &scene_day_reverse,
    &scene_day_set_bright,
    &scene_day_set_bt,
    &scene_day_set_display,
    &scene_day_set_fault,
    &scene_day_set_lang,
    &scene_day_set_ota,
    &scene_day_set_system,
    &scene_day_set_time,
    &scene_day_set_unit,
    &scene_day_set_volume,
    &scene_day_status,
};

static const sc_page_t *lookup(const sc_page_t *const *tab, unsigned n, const char *name)
{
    for (unsigned i = 0; i < n; i++)
        if (tab[i] && !strcmp(tab[i]->name, name))
            return tab[i];
    return NULL;
}

/* 白天主题缺这一页（素材没装全）时退回黑夜版，不会黑屏 */
const sc_page_t *design_scene_find_theme(const char *name, int theme)
{
    const sc_page_t *p = NULL;
    if (theme == DESIGN_THEME_DAY)
        p = lookup(all_day, sizeof all_day / sizeof all_day[0], name);
    return p ? p : lookup(all_night, sizeof all_night / sizeof all_night[0], name);
}

const sc_page_t *design_scene_find(const char *name)
{
    return design_scene_find_theme(name, design_theme_get());
}
