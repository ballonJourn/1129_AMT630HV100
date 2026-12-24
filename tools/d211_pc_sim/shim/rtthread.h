/* Minimal RT-Thread shim for the PC simulator */
#ifndef RTTHREAD_SHIM_H
#define RTTHREAD_SHIM_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef uint32_t rt_tick_t; typedef int32_t rt_int32_t; typedef uint32_t rt_uint32_t;
typedef uint8_t rt_uint8_t; typedef uint16_t rt_uint16_t; typedef long rt_err_t; typedef unsigned long rt_size_t;
#define RT_NULL ((void*)0)
#define RT_EOK 0
#define RT_TICK_PER_SECOND 1000
struct rt_thread { pthread_t th; void (*entry)(void*); void *param; int started; };
typedef struct rt_thread *rt_thread_t;
typedef void *rt_device_t;
#define rt_kprintf printf
/* msh 命令导出：sim 里不注册，只让文件能编过（hmi_theme 等）*/
#define MSH_CMD_EXPORT_ALIAS(fn, name, desc)
static inline rt_tick_t rt_tick_get(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (rt_tick_t)(t.tv_sec*1000u + t.tv_nsec/1000000u); }
static inline rt_tick_t rt_tick_get_millisecond(void){ return rt_tick_get(); }
static inline rt_tick_t rt_tick_from_millisecond(int32_t ms){ return (rt_tick_t)ms; }
static inline rt_err_t rt_thread_mdelay(int32_t ms){ usleep((useconds_t)ms*1000u); return 0; }
static inline rt_err_t rt_thread_delay(rt_tick_t t){ usleep(t*1000u); return 0; }
static inline rt_err_t rt_thread_delay_until(rt_tick_t *tick, rt_tick_t inc){ *tick += inc; usleep(inc*1000u); return 0; }
static void *rt_shim_tramp(void *p){ struct rt_thread *t=(struct rt_thread*)p; t->entry(t->param); return NULL; }
static inline rt_thread_t rt_thread_create(const char *n, void (*e)(void*), void *p, rt_uint32_t s, rt_uint8_t prio, rt_uint32_t tick){
  (void)n;(void)s;(void)prio;(void)tick; struct rt_thread *t=(struct rt_thread*)calloc(1,sizeof *t); t->entry=e; t->param=p; return t; }
static inline rt_err_t rt_thread_startup(rt_thread_t t){ if(!t) return -1; t->started=1; pthread_create(&t->th,NULL,rt_shim_tramp,t); pthread_detach(t->th); return 0; }
typedef struct { pthread_mutex_t m; } *rt_mutex_t;
#define RT_IPC_FLAG_PRIO 0x01
#define RT_IPC_FLAG_FIFO 0x00
#define RT_WAITING_FOREVER (-1)
static inline rt_mutex_t rt_mutex_create(const char *n, rt_uint8_t f){ (void)n;(void)f; rt_mutex_t m=(rt_mutex_t)malloc(sizeof *m);
  pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a,PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&m->m,&a); return m; }
static inline rt_err_t rt_mutex_take(rt_mutex_t m, rt_int32_t t){ (void)t; return pthread_mutex_lock(&m->m); }
static inline rt_err_t rt_mutex_release(rt_mutex_t m){ return pthread_mutex_unlock(&m->m); }
static inline rt_err_t rt_mutex_delete(rt_mutex_t m){ pthread_mutex_destroy(&m->m); free(m); return 0; }
/* simple message queue */
struct rt_mq { pthread_mutex_t m; pthread_cond_t c; unsigned char *buf; size_t msz; size_t cap, head, cnt; };
typedef struct rt_mq *rt_mq_t;
static inline rt_mq_t rt_mq_create(const char *n, rt_size_t msg_size, rt_size_t max_msgs, rt_uint8_t f){ (void)n;(void)f;
  rt_mq_t q=(rt_mq_t)calloc(1,sizeof *q); pthread_mutex_init(&q->m,NULL); pthread_cond_init(&q->c,NULL);
  q->msz=msg_size; q->cap=max_msgs; q->buf=(unsigned char*)malloc(msg_size*max_msgs); return q; }
static inline rt_err_t rt_mq_send(rt_mq_t q, const void *d, rt_size_t sz){ pthread_mutex_lock(&q->m);
  if(q->cnt>=q->cap){ pthread_mutex_unlock(&q->m); return -1; }
  memcpy(q->buf+((q->head+q->cnt)%q->cap)*q->msz,d,sz<q->msz?sz:q->msz); q->cnt++; pthread_cond_signal(&q->c); pthread_mutex_unlock(&q->m); return 0; }
static inline rt_err_t rt_mq_recv(rt_mq_t q, void *d, rt_size_t sz, rt_int32_t to){ (void)sz; pthread_mutex_lock(&q->m);
  while(q->cnt==0){ if(to==0){ pthread_mutex_unlock(&q->m); return -1; }
    if(to<0){ pthread_cond_wait(&q->c,&q->m); } else { struct timespec t; clock_gettime(CLOCK_REALTIME,&t); t.tv_sec+=to/1000; t.tv_nsec+=(to%1000)*1000000L; if(t.tv_nsec>=1000000000L){t.tv_sec++;t.tv_nsec-=1000000000L;}
      if(pthread_cond_timedwait(&q->c,&q->m,&t)!=0){ pthread_mutex_unlock(&q->m); return -1; } } }
  memcpy(d,q->buf+q->head*q->msz,q->msz); q->head=(q->head+1)%q->cap; q->cnt--; pthread_mutex_unlock(&q->m); return 0; }
static inline rt_err_t rt_mq_delete(rt_mq_t q){ free(q->buf); free(q); return 0; }
static inline rt_err_t rt_thread_delete(rt_thread_t t){ (void)t; return 0; }
static inline void rt_hw_cpu_reset(void){ printf("[sim] rt_hw_cpu_reset() called -> exit\n"); exit(0); }
#ifdef __cplusplus
}
#endif
#endif
