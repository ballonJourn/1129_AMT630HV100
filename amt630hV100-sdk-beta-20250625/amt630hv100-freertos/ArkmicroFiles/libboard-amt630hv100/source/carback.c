#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "chip.h"
#include "board.h"

#ifdef CARBACK_DETECT

static TaskHandle_t carback_task = NULL;
//static SemaphoreHandle_t carback_mutex;
static int carback_status = 0;                  /* 1 = ITU 采集中(历史语义, 对外不变) */

/* ---- 视频信号状态(2026-11-20 全程视频层方案) ----
 * 单写者(carback 任务) volatile int, 32bit 读原子, UI 轮询 carback_video_state():
 *   NONE   = 未在倒车
 *   NO_SIG = 倒车中, 无信号(视频层显示自由运行黑帧+烤入"无视频信号"文字)
 *   SIG    = 倒车中, 有信号(视频画面正常)
 * 信号判别 = tp9951a_video_signal()(TP9951A 官方 0x01 bit7/bit6/bit5 + 0x26bit0 动态)
 *
 * 全程视频层设计: 挂 R 立即 itu_start(不再等信号确认)——
 *   有信号: itu 确认(s_sig_ok, 500ms)后真实帧上屏;
 *   无信号: 自由运行黑帧 + itu_no_sig_hint 烤入文字, ~300-450ms 上屏;
 *   断流:   采集不停! 显示线程黑帧/停滞快判定(~120-150ms)烤字, 恢复即时撤字;
 *   退出 R: 唯一的 itu_stop 时机(延迟 400ms 等关页)。
 * 显示线程快判定与 carback 寄存器判定经 itu_no_sig_hint 双写汇合(幂等)。 */
#define CARBACK_VIDEO_NONE    0
#define CARBACK_VIDEO_NO_SIG  1
#define CARBACK_VIDEO_SIG     2
#define CARBACK_SIG_OK_MS       (500u)  /* sig==1 连续确认 → itu_sig_ok(1); 信号消失即解除, 恢复重验 */
#define CARBACK_SIG_LOST_HINT_MS (300u) /* sig==0 连续确认 → 烤字(寄存器兜底, 快路径在显示线程) */
#define CARBACK_POLL_MS         (100u)  /* 信号轮询周期 */
static volatile int s_carback_video_state = CARBACK_VIDEO_NONE;

int carback_video_state(void)
{
	return s_carback_video_state;
}

void notify_enter_carback(void)
{
	if (carback_task)
		xTaskNotify(carback_task, 1, eSetValueWithOverwrite);
}

void notify_exit_carback(void)
{
	if (carback_task)
		xTaskNotify(carback_task, 0, eSetValueWithOverwrite);
}

int get_carback_status(void)
{
	int status;

	portENTER_CRITICAL();
	status = carback_status;
	portEXIT_CRITICAL();

	return status;
}

static void carback_thread(void *param)
{
	uint32_t ulNotifiedValue = 0;
	int cfg_done = 0;                           /* 进入倒车后已配置+启动 ITU */
	int sig_ok = 0;                             /* 信号已确认(itu_sig_ok 已置, 信号消失即解除) */
	unsigned sig_ok_ms = 0;
	unsigned sig_lost_ms = 0;

#if	defined(VIDEO_DECODER_RN6752)
	rn6752_init();
#elif defined(VIDEO_DECODER_ARK7116)
	ark7116_init();
#elif defined(VIDEO_DECODER_TP9951A)
	tp9951a_init();
#endif

	for (;;) {
		TickType_t wait = (cfg_done != 0) ? pdMS_TO_TICKS(CARBACK_POLL_MS) : portMAX_DELAY;

		if (xTaskNotifyWait(0x00, 0xffffffff, &ulNotifiedValue, wait) == pdTRUE) {
			if (ulNotifiedValue && !cfg_done) {
				/* 进入倒车: 配置+立即启动采集(不等信号确认)。
				 * 解码器锁定期的垃圾帧由 itu 显示门控拦截不上屏; 无信号时
				 * 自由运行黑帧+烤字上屏(全程视频层, 零界面切换) */
				ItuConfigPara para = {0};

				///< 0:itu656 1:itu601,目前使用tp9951a,使用的itu656,所以设置为0
				para.itu601 = 0;
				para.out_format = ITU_YUV420;
				para.yuv_type = ITU_Y_UV;
				para.in_width = VIN_WIDTH;
				para.in_height = VIN_HEIGHT - 2;

#ifdef REVERSE_TRACK
				para.out_width = 704;
				para.out_height = 440;
#else
				para.out_x = HCN_CARBACK_OUT_X;
				para.out_y = HCN_CARBACK_OUT_Y;
				para.out_width = HCN_CARBACK_OUT_W;
				para.out_height = HCN_CARBACK_OUT_H;
#endif
				itu_config(&para);
				itu_start();
				carback_status = 1;
				cfg_done = 1;
				s_carback_video_state = CARBACK_VIDEO_NO_SIG;   /* 未决期先按无信号, 确认后转 SIG */
				sig_ok = 0;
				sig_ok_ms = 0;
				sig_lost_ms = 0;
			} else if (!ulNotifiedValue && cfg_done) {
				/* 退出倒车: 立即停采集。UI 倒车页已退役(全程视频层方案),
				 * 主界面在视频期间持续渲染进 OSD1 framebuffer(仅不可见),
				 * itu_stop 开 OSD1 即直接显示主界面, 无需任何等待。
				 * 期间再挂 R: 通知值被覆写为 1, 停止后立即重新进入。 */
				itu_stop();
				carback_status = 0;   /* ★复位采集标志: 遗漏致二次挂R无法 itu_start(2026-11-20 三次bug) */
				cfg_done = 0;
				s_carback_video_state = CARBACK_VIDEO_NONE;
				continue;
			}
		}

		if (!cfg_done) {
			continue;                           /* 未在倒车: 纯等通知 */
		}

		/* ---- 倒车激活期: 信号检测 → 确认/提示切换(采集全程不停) ---- */
		{
#if defined(VIDEO_DECODER_TP9951A)
			int sig = tp9951a_video_signal();
#else
			int sig = 1;            /* 其它解码器暂无信号检测, 按有信号处理 */
#endif
			if (sig == 1) {
				sig_lost_ms = 0;
				if (!sig_ok) {
					/* 信号确认: 连续 500ms → itu 撤字双门之一满足, 且真实帧
					 * 允许上屏(首次入场)。恢复后须重新走满 500ms */
					sig_ok_ms += CARBACK_POLL_MS;
					if (sig_ok_ms >= CARBACK_SIG_OK_MS) {
						sig_ok = 1;
						itu_sig_ok(1);
						s_carback_video_state = CARBACK_VIDEO_SIG;
					}
				}
			} else {
				if (sig_ok) {
					/* 信号消失立即解除确认(2026-11-20 闪烁修复): 恢复时必须
					 * 重新验证 500ms, 显示层撤字双门等"视频真正出来"才切 */
					sig_ok = 0;
					itu_sig_ok(0);
				}
				sig_ok_ms = 0;
				sig_lost_ms += CARBACK_POLL_MS;
				if (sig_lost_ms >= CARBACK_SIG_LOST_HINT_MS) {
					/* 无信号确认 → 烤字(幂等; 显示线程黑帧快判定可能已置)。
					 * 撤字只由显示层双门执行(sig_ok 重确认+5 非黑帧) */
					itu_no_sig_hint(1);
					s_carback_video_state = CARBACK_VIDEO_NO_SIG;
				}
			}
		}
	}
}
#ifdef CARBACK_DEMO_ENABLE
static void carback_test_thread(void *param)
{
	for (;;) {
		vTaskDelay(pdMS_TO_TICKS(10000));
		notify_enter_carback();
		vTaskDelay(pdMS_TO_TICKS(30000));
		notify_exit_carback();
	}
}
#endif

int carback_init(void)
{
	/* Create a task to play animation */
	if (xTaskCreate(carback_thread, "carback", configMINIMAL_STACK_SIZE, NULL,
		configMAX_PRIORITIES - 3, &carback_task) != pdPASS) {
		printf("create carback task fail.\n");
		carback_task = NULL;
		return -1;
	}
#ifdef CARBACK_DEMO_ENABLE
	xTaskCreate(carback_test_thread, "ctest", configMINIMAL_STACK_SIZE, NULL,
		configMAX_PRIORITIES / 2, NULL);
#endif
	return 0;
}

#endif
