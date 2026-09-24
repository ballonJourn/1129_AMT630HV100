// src/MVVM/dashboard_vm.h
#ifndef DASHBOARD_VM_H
#define DASHBOARD_VM_H

#include "MVVM/core/emitter.h"
#include "MVVM/model/dashboard_model.h"

BEGIN_C_DECLS

typedef struct {
    dashboard_field_e field;
    const void*       value;
} dashboard_vm_change_t;

ret_t             dashboard_vm_init(void);
mvvm_emitter_t*   dashboard_vm_emitter(void);

END_C_DECLS
#endif