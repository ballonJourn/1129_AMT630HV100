// src/MVVM/core/emitter.c
#include "MVVM/core/emitter.h"
#include "tkc/mem.h"

void mvvm_emitter_init(mvvm_emitter_t* e, const char* name) {
    e->name = name;
    e->items = NULL;
    e->count = 0;
    e->iterating = FALSE;
    e->remove_curr_iter = FALSE;
    e->curr_iter = NULL;
}

static ret_t mvvm_emitter_remove_node(mvvm_emitter_t* e,
                                        mvvm_emitter_item_t* target) {
    mvvm_emitter_item_t** pp = &e->items;
    while (*pp != NULL) {
        if (*pp == target) {
            mvvm_emitter_item_t* dead = *pp;
            *pp = dead->next;
            TKMEM_FREE(dead);
            e->count--;
            return RET_OK;
        }
        pp = &(*pp)->next;
    }
    return RET_NOT_FOUND;
}

ret_t mvvm_emitter_on(mvvm_emitter_t* e,
                       void (*fn)(void*, const void*),
                       void* ctx) {
    return_value_if_fail(e != NULL && fn != NULL, RET_BAD_PARAMS);

    // 去重
    for (mvvm_emitter_item_t* it = e->items; it != NULL; it = it->next) {
        if (it->fn == fn && it->ctx == ctx) {
            return RET_OK;
        }
    }

    mvvm_emitter_item_t* item = (mvvm_emitter_item_t*)TKMEM_ALLOC(sizeof(mvvm_emitter_item_t));
    return_value_if_fail(item != NULL, RET_OOM);

    item->fn = fn;
    item->ctx = ctx;
    item->next = e->items;
    e->items = item;
    e->count++;
    return RET_OK;
}

ret_t mvvm_emitter_off(mvvm_emitter_t* e, void* ctx) {
    return_value_if_fail(e != NULL, RET_BAD_PARAMS);

    mvvm_emitter_item_t* it = e->items;
    while (it != NULL) {
        if (it->ctx == ctx) {
            if (e->iterating && it == e->curr_iter) {
                e->remove_curr_iter = TRUE;
                return RET_OK;
            }
            return mvvm_emitter_remove_node(e, it);
        }
        it = it->next;
    }
    return RET_NOT_FOUND;
}

void mvvm_emitter_emit(mvvm_emitter_t* e, const void* value) {
    return_if_fail(e != NULL);
    e->iterating = TRUE;
    mvvm_emitter_item_t* it = e->items;
    while (it != NULL) {
        mvvm_emitter_item_t* next = it->next;
        e->curr_iter = it;
        if (it->fn != NULL) {
            it->fn(it->ctx, value);
        }
        e->curr_iter = NULL;
        if (e->remove_curr_iter) {
            e->remove_curr_iter = FALSE;
            mvvm_emitter_remove_node(e, it);
        }
        it = next;
    }
    e->iterating = FALSE;
}

void mvvm_emitter_deinit(mvvm_emitter_t* e) {
    return_if_fail(e != NULL);
    while (e->items != NULL) {
        mvvm_emitter_item_t* dead = e->items;
        e->items = dead->next;
        TKMEM_FREE(dead);
    }
    e->count = 0;
    e->items = NULL ;
}

uint32_t mvvm_emitter_size(mvvm_emitter_t* e) {
    return e != NULL ? e->count : 0;
}