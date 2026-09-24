// src/MVVM/dock_vm.h
#ifndef DOCK_VM_H
#define DOCK_VM_H

#include "MVVM/core/emitter.h"

BEGIN_C_DECLS

typedef enum {
    DOCK_TAB_INFO = 0,
    DOCK_TAB_NAVI,
    DOCK_TAB_MUSIC,
    DOCK_TAB_PHONE,
    DOCK_TAB_SETTING,
    DOCK_TAB_MAX,
} dock_tab_e;

ret_t dock_vm_init(void);
mvvm_emitter_t* dock_vm_get_emitter(void);
ret_t dock_vm_set_current_tab(dock_tab_e tab);
dock_tab_e dock_vm_get_current_tab(void);

END_C_DECLS
#endif