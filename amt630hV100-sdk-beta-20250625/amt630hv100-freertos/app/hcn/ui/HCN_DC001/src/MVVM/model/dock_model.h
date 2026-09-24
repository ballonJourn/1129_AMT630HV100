// src/model/dock_model.h
#ifndef DOCK_MODEL_H
#define DOCK_MODEL_H

#include "MVVM/core/emitter.h"
#include "MVVM/viewModel/dock_vm.h"

BEGIN_C_DECLS

typedef struct {
    dock_tab_e current_tab;
} dock_model_t;

ret_t               dock_model_init(void);
mvvm_emitter_t*     dock_model_get_emitter(void);
ret_t               dock_model_set_current_tab(dock_tab_e tab);
const dock_model_t* dock_model_get_data(void);

END_C_DECLS
#endif