/* PC sim shim: board display port header; meter_demo only needs fbdev_draw_fps() */
#ifndef SIM_LV_PORT_DISP_H
#define SIM_LV_PORT_DISP_H
static inline int fbdev_draw_fps(void) { return 0; }
#endif
