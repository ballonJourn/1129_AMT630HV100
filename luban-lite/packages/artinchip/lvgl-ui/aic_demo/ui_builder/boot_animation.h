#ifndef _BOOT_ANIMATION_H
#define _BOOT_ANIMATION_H

#ifdef __cplusplus
extern "C" {
#endif

void boot_animation_init(void);

void boot_animation_preload_cb(void);

void boot_animation_finish_cb(void);

#ifdef __cplusplus
}
#endif

#endif