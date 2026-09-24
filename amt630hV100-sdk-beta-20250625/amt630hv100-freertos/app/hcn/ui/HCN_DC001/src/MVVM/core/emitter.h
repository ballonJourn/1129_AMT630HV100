// src/MVVM/MVVM/core/emitter.h
#ifndef MVVM_EMITTER_H
#define MVVM_EMITTER_H

#include "awtk.h"

BEGIN_C_DECLS

struct _mvvm_emitter_item_t;
typedef struct _mvvm_emitter_item_t mvvm_emitter_item_t;

typedef struct _mvvm_emitter_item_t {
    void (*fn)(void* ctx, const void* value);
    void* ctx;
    struct _mvvm_emitter_item_t* next;
} mvvm_emitter_item_t;

typedef struct {
    const char* name;
    mvvm_emitter_item_t* items;
    uint32_t count;
    bool_t iterating;
    bool_t remove_curr_iter;
    mvvm_emitter_item_t* curr_iter;
} mvvm_emitter_t;

void    mvvm_emitter_init(mvvm_emitter_t* e, const char* name);
ret_t   mvvm_emitter_on(mvvm_emitter_t* e,
                        void (*fn)(void*, const void*),
                        void* ctx);
ret_t   mvvm_emitter_off(mvvm_emitter_t* e, void* ctx);
void    mvvm_emitter_emit(mvvm_emitter_t* e, const void* value);
void    mvvm_emitter_deinit(mvvm_emitter_t* e);
uint32_t mvvm_emitter_size(mvvm_emitter_t* e);

END_C_DECLS

#endif