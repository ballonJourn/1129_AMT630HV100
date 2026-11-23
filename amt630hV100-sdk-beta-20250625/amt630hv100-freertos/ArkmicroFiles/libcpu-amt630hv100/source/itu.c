#include "FreeRTOS.h"
#include "board.h"
#include "chip.h"
#include "task.h"
#include "cp15/cp15.h"
#include <string.h>

/* [CARBACK] 倒车辅助线: doc/reversal_line.png (764x300) 叠加在观看者坐标(130,250) */
#include "reversal_line_img.h"
#include "reversal_no_sig_text.h"
extern void ark_lcd_set_video_pending(unsigned int addr);

#ifdef REVERSE_TRACK
#include "vg_driver.h"
#endif

#define ITU656IN_MODULE_EN							0x00
#define ITU656IN_IMR								0x04
#define ITU656IN_ICR								0x08
#define ITU656IN_ISR								0x0C
#define ITU656IN_LINE_NUM_PER_FIELD					0x10
#define ITU656IN_PIX_NUM_PER_LINE					0x14
#define ITU656IN_PIX_LINE_NUM_DELTA					0x18
#define ITU656IN_INPUT_SEL							0x1c
#define ITU656IN_SEP_MODE_SEL						0x20
#define ITU656IN_H_STRAT							0x24
#define ITU656IN_H_END								0x28
#define ITU656IN_H_WIDTH							0x2c
#define ITU656IN_V_START_0							0x30
#define ITU656IN_V_END_0							0x34
#define ITU656IN_V_START_1							0x38
#define ITU656IN_V_END_1							0x3C
#define ITU656IN_V_FIELD_0							0x40
#define ITU656IN_V_FIELD_1							0x44
#define ITU656IN_P_N_DETECT							0x48
#define ITU656IN_ENABLE_REG							0x4c
#define ITU656IN_HFZ								0x50
#define ITU656IN_SIZE								0x54
#define ITU656IN_TOTAL_PIX							0x58
#define ITU656IN_DRAM_DEST1							0x5c
#define ITU656IN_DRAM_DEST2							0x60
#define ITU656IN_TOTAL_PIX_OUT						0x64
#define ITU656IN_OUTLINE_NUM_PER_FIELD				0x68
#define ITU656IN_H_cut_num							0x6c
#define ITU656IN_V_cut_num							0x70
#define ITU656IN_DATA_ERROR_MODE					0x74
#define ITU656IN_MIRR_SET							0x78
#define ITU656IN_RESET								0x7c
#define ITU656IN_OUTPUT_TYPE						0x80
#define ITU656IN_PN_DETCET							0x84
#define ITU656IN_YUV_TYPESEL						0x88


#define ITU656IN_POP_ERR_INT						(1 << 10)
#define ITU656IN_SLICE_INT							(1 << 9)

#ifndef VIN_SMALL_MEM
#define ITU656IN_BUF_NUM		3
#else
#define ITU656IN_BUF_NUM		3
#endif

#define ITUFRAME_MAX_WIDTH		VIN_WIDTH
#define ITUFRAME_MAX_HEIGHT		VIN_HEIGHT

typedef struct {
	uint32_t yaddr;
	uint32_t uvaddr;
	int status;
} ItuBufInfo;

static uint32_t itubase = REGS_ITU_BASE;
static ItuBufInfo itubuf_info[ITU656IN_BUF_NUM] = {0};
static ItuConfigPara itu_para;
static TaskHandle_t itu_task;
static SemaphoreHandle_t itu_mutex = NULL;
static void *itu_buf = NULL;
static volatile int itu_enable = 0;   /* 任务间标志: carback 任务写, 显示线程读, 必须 volatile */
static volatile int itu_take_video = 0;   /* 任务间标志: 同上 */
static volatile int video_cfg_done = 0;   /* 首帧 OSD 配置完成(视频层已开): UI 开倒车页门控 */
static volatile int s_sig_ok = 0;         /* carback: 信号确认(500ms)——视频层显示门控之一 */
static volatile int s_no_sig_hint = 0;    /* 无信号提示: 1=视频层烤入"无视频信号"文字(carback/显示线程双写, itu_stop 复位) */
static int s_black_frames = 0;            /* 连续黑帧计数(显示线程: 烤字触发) */
static int s_real_frames = 0;             /* 连续非黑帧计数(显示线程: 撤字双门之一) */
static int s_had_video = 0;               /* 已有真实画面在出(区分入场/播放中阈值) */
static int s_frozen_frames = 0;           /* 连续内容全同帧计数(冻结兜底触发) */
static int s_stall_ticks = 0;             /* 连续停滞周期计数(120ms/拍) */
static unsigned s_last_frame_sum = 1;     /* 上一帧抽样和(冻结判定基准, 初值必非合法和) */
static volatile int s_nosig_prepared = 0; /* 静态无信号画面已准备(清黑+烤字完成) */
static volatile uint32_t s_nosig_buf = 0; /* 静态无信号画面缓冲(池内一块, 提示期常显) */
static volatile int s_nosig_lang = NOSIG_LANG_ZH; /* 无信号提示文字语言(0=zh 1=en 2=ja, itu_nosig_set_lang 更新) */

/* 无信号判定与切换(2026-11-23 重构: 每个证据独立触发, 互为冗余, 绝不互为
 * 前提——旧版停滞路径要求 hint 已置位/黑帧触发要求 had_video, 断流的
 * "停滞+伪锁定"形态三条路全哑, 画面冻结在最后帧+辅助线永不显示文字):
 *   证据(任一独立触发烤字): 黑帧 / 冻结帧 / 流停滞 / 寄存器丢失(carback)
 *   撤字: 寄存器确认(sig_ok) + 连续好帧, 单向完成
 * 切换=静态文字画面与实时帧在 vsync 单帧互换, 坏帧(黑/冻结)不上屏
 * (屏保持上一好帧), 任何方向都无中间画面 = 无闪烁 */
#define NOSIG_BLACK_TRIG_FRAMES    2   /* 播放中黑帧触发(~80ms) */
#define NOSIG_BLACK_ENTRY_FRAMES   5   /* 入场黑帧触发(~200ms, 保守防锁定瞬态误触) */
#define NOSIG_FROZEN_FRAMES       10   /* 冻结触发(~400ms): 伪锁定+冻结帧定罪证据 */
#define NOSIG_STALL_TRIG_TICKS     2   /* 播放中停滞触发(2×120ms: 短 glitch 只冻结不出字) */
#define NOSIG_STALL_ENTRY_TICKS    5   /* 入场停滞触发(5×120ms, 大于解码器锁定 ~300ms) */
#define NOSIG_REAL_STABLE_FRAMES  10   /* 连续好帧认定"真实画面在出"(had_video) */
#define NOSIG_REAL_CONFIRM_FRAMES 10   /* 撤字确认(连续好帧 ~400ms, 垃圾帧撑不满) */

/* 视频层就绪查询(1=首帧已出/视频层已使能): reverse_view 等其就绪才开倒车页,
 * 主界面直接切到视频, 不经过"无视频倒车UI"闪屏(2026-11-20 进入闪屏修复) */
int itu_video_ready(void)
{
	return video_cfg_done;
}

/* carback 调: 信号确认/恢复(sig==1 连续 500ms)。视频层显示门控之一——
 * 未确认前解码器锁定期的垃圾帧不上屏 */
void itu_sig_ok(int on)
{
	if (s_sig_ok != on) {
		printf("[ITU] sig_ok %d\n", on);
		s_sig_ok = on;
	}
}

/* 无信号提示烤入开关(视频层直接显示"无视频信号", 2026-11-20 全程视频层方案):
 * carback 寄存器判定(300ms)与显示线程快判定(停滞 120ms/黑帧 3 帧)双写,
 * 恢复时显示线程见非黑帧即撤(比寄存器确认快), itu_stop 复位 */
void itu_no_sig_hint(int on)
{
	if (s_no_sig_hint != on) {
		printf("[ITU] no-sig hint %d\n", on);
		s_no_sig_hint = on;
		if (on) {
			s_black_frames = 0;
		} else {
			/* 撤字时复位静态画面标志(2026-11-23 修复: 同一会话内第二次断流
			 * hint 1 时 prepared 仍为 1 → 永不重新准备/提交文字画面 → 屏幕
			 * 保持最后视频帧+烤线, "只显示倒车线无文字"。撤字即失效, 下次
			 * 触发必走 nosig static prepare 路径) */
			s_nosig_prepared = 0;
		}
	}
}

/* 提示当前态查询(carback 恢复撤字判定用, 免本地影子失步) */
int itu_no_sig_hint_active(void)
{
	return s_no_sig_hint;
}

/* 无信号提示文字语言切换(app 层 global_refresh_language 开机/切语言时挂钩):
 * 0=zh 1=en 2=ja(对应 usr param language)。提示显示中切语言清 prepared,
 * 显示线程下一拍按新语言重烤(锁外双写竞态自愈: 最坏一帧旧语言, 重烤覆盖) */
void itu_nosig_set_lang(int lang)
{
	if (lang < 0 || lang >= NOSIG_LANG_NUM || lang == s_nosig_lang)
		return;
	s_nosig_lang = lang;
	if (s_no_sig_hint)
		s_nosig_prepared = 0;   /* 提示中: 静态画面失效, 下拍重烤新语言 */
}

/* 黑帧检测: 解码器自由运行输出 ITU656 纯消隐(Y=0x10 全帧平坦), 与真实画面
 * (传感器噪声/AGC 增益)可区分。抽样 16 行 x 32 字节; 与真实信号失锁瞬间
 * 寄存器无信号标志(滞后可达数百 ms)相比, 首个黑帧即 ~40ms 可判(2026-11-20)。
 * 注: 只读抽样, 该缓冲已回 ring 可能被硬件并发改写——撕裂读最坏延迟一帧, 无害 */
static int itu_frame_probe(uint32_t yaddr, unsigned *out_sum)
{
	int i, row, col0;
	int lo = 0x7FFFFFFF, hi = 0;
	unsigned sum = 0;
	const int w = itu_para.in_width;
	const int h = itu_para.in_height;
	const int rows = 16, bytes_per_row = 32;
	const int row_step = (h - 1) / rows;

	if (out_sum)
		*out_sum = 0;
	if (w <= 0 || h <= 0 || row_step <= 0)
		return 0;

	for (row = 0; row < rows; row++) {
		uint32_t start = yaddr + (uint32_t)(row * row_step) * w;
		/* 丢弃 CPU 旧 cache 行, 强制从 DDR 取 ITU DMA 新写入的数据 */
		CP15_invalidate_dcache_for_dma(start, start + bytes_per_row);
		for (col0 = 0; col0 < bytes_per_row; col0++) {
			int y = *(volatile unsigned char *)(start + col0);
			if (y < lo) lo = y;
			if (y > hi) hi = y;
			sum += (unsigned)y;
		}
	}
	if (out_sum)
	if (out_sum)
		*out_sum = sum;
	/* 纯消隐: 全部样本落在 [0x0C,0x14](标称 0x10)。真实画面即使最暗夜景,
	 * AGC 增益下噪声也在此窗之外 */
	return (lo >= 0x0C && hi <= 0x14);
}

/* 推一个"非刚完成"的空闲缓冲(2026-11-20 滚动画面修复):
 * 刚完成的缓冲此刻正被显示线程 PXP 读取, 若立即复用, 硬件边写显示边读
 * =采集撕裂; 稳定画面两帧几乎相同看不出, 重锁定垂直相位漂移期撕裂线
 * 每帧移动 = 画面上下滚动。3 缓冲环轮流排除刚完成缓冲, 显示缓冲永不
 * 被并发改写 */
static void itu_push_addr_exclude(uint32_t done_yaddr)
{
	int i;
	int idx = -1;

	for (i = 0; i < ITU656IN_BUF_NUM; i++) {
		if (!itubuf_info[i].status && itubuf_info[i].yaddr != done_yaddr) {
			idx = i;
			break;
		}
	}
	if (idx < 0) {   /* 退化: 环里只有刚完成缓冲空闲(不应发生), 只能复用 */
		for (i = 0; i < ITU656IN_BUF_NUM; i++) {
			if (!itubuf_info[i].status) {
				idx = i;
				break;
			}
		}
	}
	if (idx >= 0) {
		writel(itubuf_info[idx].yaddr, itubase + ITU656IN_DRAM_DEST1);
		writel(itubuf_info[idx].uvaddr, itubase + ITU656IN_DRAM_DEST1);
		itubuf_info[idx].status = 1;
	}
}

static void itu_free_addr(uint32_t yaddr)
{
	int i;
	
	for (i = 0; i < ITU656IN_BUF_NUM; i++) {
		if (itubuf_info[i].yaddr == yaddr) {
			itubuf_info[i].status = 0;
			break;
		}
	}
}

static void itu_interupt_handler(void *param)
{
	unsigned int status = readl(itubase + ITU656IN_ISR);
	unsigned int yaddr;

	//printf("itu int status = 0x%x.\n", status);
	
	writel(status, itubase + ITU656IN_ICR);

	if (status & ITU656IN_POP_ERR_INT) {
		printf("itu pop err.\n");
		itu_push_addr_exclude(0);   /* 无排除项, 推第一个空闲缓冲 */
	}

	if (status & ITU656IN_SLICE_INT) {
		yaddr = readl(itubase + ITU656IN_DRAM_DEST1);
		//printf("yaddr 0x%x.\n", yaddr);
		itu_free_addr(yaddr);
		itu_push_addr_exclude(yaddr);
		xTaskNotifyFromISR(itu_task, yaddr, eSetValueWithOverwrite, 0);
	}
}

int itu_config(ItuConfigPara *para)
{
	uint32_t val;
	int ret = 0;
	int i;

	configASSERT(para->in_width <= ITUFRAME_MAX_WIDTH &&
		para->in_height <= ITUFRAME_MAX_HEIGHT);
	/* [CARBACK] out size must not exceed video display buffer (PXP would overwrite heap) */
	if (para->out_width > VIDEO_DISPLAY_WIDTH || para->out_height > VIDEO_DISPLAY_HEIGHT) {
		printf("[CARBACK] out %dx%d > video buf %dx%d, clamped\r\n",
			para->out_width, para->out_height, VIDEO_DISPLAY_WIDTH, VIDEO_DISPLAY_HEIGHT);
		if (para->out_width > VIDEO_DISPLAY_WIDTH)
			para->out_width = VIDEO_DISPLAY_WIDTH;
		if (para->out_height > VIDEO_DISPLAY_HEIGHT)
			para->out_height = VIDEO_DISPLAY_HEIGHT;
	}

	xSemaphoreTake(itu_mutex, portMAX_DELAY);
	
	writel(0xffffffff, itubase + ITU656IN_ICR);
	writel(1 << 2, itubase + ITU656IN_MODULE_EN);

	writel(0, itubase + ITU656IN_IMR);
	val = readl(itubase + ITU656IN_SEP_MODE_SEL);
	if (para->itu601) {
		val |= (1 << 3); //601: bit3=1,历史验证颜色正常
		val &= ~(1 << 2);
		writel(val, itubase + ITU656IN_SEP_MODE_SEL);
		writel(0, itubase + ITU656IN_INPUT_SEL);
		val = readl(itubase + ITU656IN_MODULE_EN);
		writel(val | 1, itubase + ITU656IN_MODULE_EN);
	} else {
		val &= ~(1 << 3); //656: bit3=0,修正 Cb/Cr 解析顺序对调(红蓝互换)
		writel(val, itubase + ITU656IN_SEP_MODE_SEL);
		writel(1, itubase + ITU656IN_INPUT_SEL);
	}
	writel((5 << 1), itubase + ITU656IN_ENABLE_REG);
	writel(0, itubase + ITU656IN_MIRR_SET); //镜像
	writel(para->yuv_type & 1, itubase + ITU656IN_YUV_TYPESEL); //0:y_uv 1:yuyv
#ifndef VIN_SMALL_MEM
	writel(para->out_format & 1, itubase + ITU656IN_OUTPUT_TYPE);  //0:420 1:422
#else
	writel(ITU_YUV420, itubase + ITU656IN_OUTPUT_TYPE);  //0:420 1:422
#endif

	writel(para->in_width << 16, itubase + ITU656IN_SIZE);
	//奇偶场中断(P:720*288,N:720*240)
	writel(para->in_width * para->in_height, itubase + ITU656IN_TOTAL_PIX_OUT);
	//slice 中断(P:720*288,N:720*240)
	writel(para->in_width * para->in_height, itubase + ITU656IN_TOTAL_PIX);
	writel(para->in_height, itubase + ITU656IN_OUTLINE_NUM_PER_FIELD);
	
	//reset fifo
	val = readl(itubase + ITU656IN_RESET);
	val |= 1 << 1;
	writel(val, itubase + ITU656IN_RESET);
	udelay(10);
	val &= ~(1 << 1);
	writel(val, itubase + ITU656IN_RESET);

	//push addr
	for(i = 0; i < ITU656IN_BUF_NUM; i++) {
#ifndef VIN_SMALL_MEM
		if (para->out_format == ITU_YUV422)
			itubuf_info[i].yaddr = (uint32_t)itu_buf + para->in_width * para->in_height * 2 * i;
		else
#endif
			itubuf_info[i].yaddr = (uint32_t)itu_buf + para->in_width * para->in_height * 3 / 2 * i;
		if (itubuf_info[i].yaddr == 0) {
			printf("no enough memory for itu frames.\n");
			ret = -ENOMEM;
			goto end;
		}
		itubuf_info[i].uvaddr = itubuf_info[i].yaddr + para->in_width * para->in_height;
			
		writel(itubuf_info[i].yaddr, itubase + ITU656IN_DRAM_DEST1);
		writel(itubuf_info[i].uvaddr, itubase + ITU656IN_DRAM_DEST1);
		itubuf_info[i].status = 1;
	}

	/* enable slice int */
	writel(ITU656IN_POP_ERR_INT | ITU656IN_SLICE_INT, itubase + ITU656IN_IMR);

	memcpy(&itu_para, para, sizeof(itu_para));
end:
	xSemaphoreGive(itu_mutex);

	return ret;
}

/* 输入流硬件测量值(视频信号判别诊断用): 行数/像素数为 SoC 实测输入时序,
 * ISR 为原始中断状态(含 POP_ERR) */
void itu_stream_status(unsigned int *line_num, unsigned int *pix_num, unsigned int *isr)
{
	if (line_num) *line_num = readl(itubase + ITU656IN_LINE_NUM_PER_FIELD);
	if (pix_num)  *pix_num  = readl(itubase + ITU656IN_PIX_NUM_PER_LINE);
	if (isr)      *isr      = readl(itubase + ITU656IN_ISR);
}

void itu_start(void)
{
	uint32_t val;

	//enable write data
	xSemaphoreTake(itu_mutex, portMAX_DELAY);
	val = readl(itubase + ITU656IN_MODULE_EN);
	val &= ~(1 << 2);
	writel(val, itubase + ITU656IN_MODULE_EN);
	val = readl(itubase + ITU656IN_ENABLE_REG);
	writel(val | 1, itubase + ITU656IN_ENABLE_REG);
	itu_enable = 1;   /* 显示线程帧处理门控(volatile): 2026-11-20 曾被调试打印误替换丢失, 此为恢复 */
	s_sig_ok = 0;         /* 新会话复位门控/提示(防御: 正常路径 itu_stop 已复位) */
	s_no_sig_hint = 0;
	s_black_frames = 0;
	s_real_frames = 0;
	s_had_video = 0;
	s_frozen_frames = 0;
	s_stall_ticks = 0;
	s_last_frame_sum = 1;
	s_nosig_prepared = 0;
	s_nosig_buf = 0;
	printf("[ITU] start (enable=%d)\n", itu_enable);
	xSemaphoreGive(itu_mutex);
}

void itu_stop(void)
{
	uint32_t val;
	uint8_t timeout = 100;

	if (!itu_enable)
		return;

	//disable write data
	xSemaphoreTake(itu_mutex, portMAX_DELAY);
	printf("[ITU] stop\n");
	itu_enable = 0;
	portDISABLE_INTERRUPTS();
	writel(0XFFFFFFFF, itubase + ITU656IN_ICR);
	do {
		val = readl(itubase + ITU656IN_ISR);
		if (val & ITU656IN_SLICE_INT) {
			break;
		}
		mdelay(1);
	} while (timeout--);

	val = readl(itubase + ITU656IN_MODULE_EN);
	val |= (1 << 2);
	writel(val, itubase + ITU656IN_MODULE_EN);
	val = readl(itubase + ITU656IN_ENABLE_REG);
	writel(val & ~1, itubase + ITU656IN_ENABLE_REG);
	portENABLE_INTERRUPTS();
#ifndef REVERSE_UI
	/* 先开 UI 层再关视频层(2026-11-20 退出闪屏修复): carback 退出分支已延迟
	 * 400ms 等 UI 关倒车页, 此时 OSD1 framebuffer 已是主界面; 先开 OSD1
	 * (遮住视频)再关视频层, 全程无黑帧、无"无视频倒车UI"闪帧 */
	ark_lcd_osd_enable(LCD_OSD1, 1);
	ark_lcd_set_osd_sync(LCD_OSD1);
	ark_lcd_osd_enable(LCD_VIDEO_LAYER, 0);
	ark_lcd_set_osd_sync(LCD_VIDEO_LAYER);
#endif
	s_sig_ok = 0;         /* 会话结束, 门控/提示标志全部复位(下次 itu_start 也会防御复位) */
	s_no_sig_hint = 0;
	s_black_frames = 0;
	s_real_frames = 0;
	s_had_video = 0;
	s_frozen_frames = 0;
	s_stall_ticks = 0;
	s_last_frame_sum = 1;
	s_nosig_prepared = 0;
	s_nosig_buf = 0;
		printf("[ITU] config done (enable=%d)\n", itu_enable);
xTaskNotify(itu_task, 0, eSetValueWithOverwrite);
	xSemaphoreGive(itu_mutex);
}

/* ================= [CARBACK] 倒车辅助线(图片叠加进视频帧) =================
 * 素材: doc/reversal_line.png (764x300), 已由 PC 端离线映射为 180 度面板
 *       方向的稀疏像素表(reversal_line_img.h), 放置于观看者坐标(130,250)。
 * 坐标: 视频缓冲 buf(x,y) = (LCD_W-1-vx, LCD_H-1-vy), 视频满屏 1024x600。
 * ========================================================================= */
static void carback_overlay_reversal_line(unsigned int dstaddr, int w, int h)
{
    unsigned short *buf = (unsigned short *)dstaddr;
    int r;

    for (r = 0; r < REV_LINE_IMG_H; r++) {
        int i0 = rev_line_rows[r];
        int i1 = rev_line_rows[r + 1];
        int y = REV_LINE_BUF_Y0 + r;
        int i;

        if (i0 == i1 || y >= h)
            continue;

        i = i0;
        while (i < i1) {
            int run_start = i;
            int x0 = rev_line_px[i].x;
            unsigned int start, end;
            int k;

            /* 连续像素合并为一个 run: 只维护该 run 的 cache 行(约 15KB/帧) */
            while (i + 1 < i1 && rev_line_px[i + 1].x == rev_line_px[i].x + 1)
                i++;

            start = dstaddr + (unsigned int)(y * w + x0) * 2;
            end   = dstaddr + (unsigned int)(y * w + rev_line_px[i].x + 1) * 2;

            CP15_invalidate_dcache_for_dma(start, end);

            for (k = run_start; k <= i; k++) {
                int x = rev_line_px[k].x;
                unsigned short c = rev_line_px[k].c;
                unsigned int a = rev_line_px[k].a;
                unsigned short old;

                if (x < 0 || x >= w)
                    continue;
                old = buf[y * w + x];
                if (a == 255) {
                    buf[y * w + x] = c;
                } else if (a) {
                    unsigned int da = 255 - a;
                    unsigned int r5 = (((c >> 11) & 0x1F) * a + ((old >> 11) & 0x1F) * da + 127) / 255;
                    unsigned int g6 = (((c >> 5) & 0x3F) * a + ((old >> 5) & 0x3F) * da + 127) / 255;
                    unsigned int b5 = ((c & 0x1F) * a + (old & 0x1F) * da + 127) / 255;
                    buf[y * w + x] = (unsigned short)((r5 << 11) | (g6 << 5) | b5);
                }
            }

            CP15_clean_dcache_for_dma(start, end);
            i++;
        }
    }
}

/* ================= [CARBACK] "无视频信号"文字烤入(2026-11-20 全程视频层方案) =================
 * 素材: simhei 52px, 已离线渲染+180 度预旋转为稀疏像素表(reversal_no_sig_text.h,
 *       三语言 0=zh"无视频信号"/1=en"No Video Signal"/2=ja"ビデオ信号なし",
 *       itu_nosig_set_lang 选表)。断流/无信号时烤入视频帧中央, 替代辅助线——用户视角:
 *       全程停留在视频层, 无信号=黑帧+红字, 零界面切换。
 * ========================================================================= */
static void carback_overlay_no_sig_text(unsigned int dstaddr, int w, int h)
{
    const nosig_txt_lang_t *t = &nosig_txt_langs[s_nosig_lang];
    unsigned short *buf = (unsigned short *)dstaddr;
    int x0 = (w - t->w) / 2;
    int y0 = (h - t->h) / 2;
    int r;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;

    for (r = 0; r < t->h; r++) {
        int i0 = t->rows[r];
        int i1 = t->rows[r + 1];
        int y = y0 + r;
        int i;

        if (i0 == i1 || y < 0 || y >= h)
            continue;

        i = i0;
        while (i < i1) {
            int run_start = i;
            int px0 = x0 + t->px[i].x;
            unsigned int start, end;
            int k;

            while (i + 1 < i1 && t->px[i + 1].x == t->px[i].x + 1)
                i++;

            start = dstaddr + (unsigned int)(y * w + px0) * 2;
            end   = dstaddr + (unsigned int)(y * w + x0 + t->px[i].x + 1) * 2;

            CP15_invalidate_dcache_for_dma(start, end);

            for (k = run_start; k <= i; k++) {
                int x = x0 + t->px[k].x;
                unsigned short c = t->px[k].c;
                unsigned int a = t->px[k].a;
                unsigned short old;

                if (x < 0 || x >= w)
                    continue;
                old = buf[y * w + x];
                if (a == 255) {
                    buf[y * w + x] = c;
                } else if (a) {
                    unsigned int da = 255 - a;
                    unsigned int r5 = (((c >> 11) & 0x1F) * a + ((old >> 11) & 0x1F) * da + 127) / 255;
                    unsigned int g6 = (((c >> 5) & 0x3F) * a + ((old >> 5) & 0x3F) * da + 127) / 255;
                    unsigned int b5 = ((c & 0x1F) * a + (old & 0x1F) * da + 127) / 255;
                    buf[y * w + x] = (unsigned short)((r5 << 11) | (g6 << 5) | b5);
                }
            }

            CP15_clean_dcache_for_dma(start, end);
            i++;
        }
    }
}

/* ============ 无信号静态画面(2026-11-20 过渡优化) ============
 * 提示激活时一次性清黑+烤字, 之后每帧只重复提交这块静态缓冲:
 * 文字期间画面绝对静止(垃圾帧不上屏, 消费不到显示缓冲), 恢复时
 * 下一实时帧直接单帧切换——两个方向都是干净的硬切, 无过渡毛刺 */
static void itu_nosig_fill_black(uint32_t addr, int w, int h)
{
	memset((void *)addr, 0, (size_t)w * h * 2);
	CP15_clean_dcache_for_dma(addr, addr + (uint32_t)w * h * 2);
}

/* 静态画面准备(itu_mutex 内调用): 取一块显示缓冲清黑烤字, 池状态用
 * Render 归位(本块=RENDERED 显示中, 另一块 FREE), 层未使能则使能,
 * 已使能则 vsync 处整体切换(无撕裂) */
static void itu_nosig_static_prepare(void)
{
	uint32_t buf = ulVideoDisplayBufGet();
	int w = itu_para.out_width, h = itu_para.out_height;

	itu_nosig_fill_black(buf, w, h);
	carback_overlay_no_sig_text(buf, w, h);
	vVideoDisplayBufRender(buf);
	s_nosig_buf = buf;
	s_nosig_prepared = 1;

	if (!video_cfg_done) {
		LcdOsdInfo info = {0};
#if LCD_ROTATE_ANGLE == LCD_ROTATE_ANGLE_180
		info.x = LCD_WIDTH  - itu_para.out_x - itu_para.out_width;
		info.y = LCD_HEIGHT - itu_para.out_y - itu_para.out_height;
		if ((int)info.x < 0) info.x = 0;
		if ((int)info.y < 0) info.y = 0;
#else
		info.x = itu_para.out_x;
		info.y = itu_para.out_y;
#endif
		info.width = itu_para.out_width;
		info.height = itu_para.out_height;
		info.format = LCD_OSD_FORAMT_RGB565;
		info.yaddr = buf;
		video_cfg_done = 1;
		ark_lcd_set_osd_info_atomic(LCD_VIDEO_LAYER, &info);
		ark_lcd_osd_enable(LCD_VIDEO_LAYER, 1);
		ark_lcd_set_osd_sync(LCD_VIDEO_LAYER);
#ifndef REVERSE_UI
		ark_lcd_osd_enable(LCD_OSD1, 0);
		ark_lcd_set_osd_sync(LCD_OSD1);
#endif
		printf("[ITU] nosig static show\n");
	} else {
		ark_lcd_set_video_pending(buf);
		printf("[ITU] nosig static switch\n");
	}
}

void itu_display_thread(void *param)
{
	uint32_t ulNotifiedValue;
	uint32_t yaddr, uvaddr, dstaddr = 0;   /* 0=从未取过显示缓冲(Free(0) 池内无匹配=空操作) */
	int format;
	int frame_black = 0;
	int frame_frozen = 0;

	for (;;) {
		/* 120ms 无 slice 中断 = 输入流停滞(独立触发证据, 2026-11-23 重构:
		 * 旧版此路径要求 hint 已置位, 而停滞时黑帧/冻结检测无帧可判、
		 * 寄存器伪锁定时 carback 也失明 → 三条路全哑, 画面冻结在最后帧
		 * +辅助线永不显示文字)。播放中 2 拍(≈240ms)触发——短 glitch 只
		 * 冻结画面不出字; 入场 5 拍(≈600ms, 大于解码器锁定时间)触发 */
		if (xTaskNotifyWait( 0x00, /* Don't clear any notification bits on entry. */
			0xffffffff, /* Reset the notification value to 0 on exit. */
			&ulNotifiedValue, /* Notified value pass out in ulNotifiedValue. */
			pdMS_TO_TICKS(120)) != pdTRUE) {
			if (itu_enable) {
				int need = s_had_video ? NOSIG_STALL_TRIG_TICKS
				                       : NOSIG_STALL_ENTRY_TICKS;
				if (!s_no_sig_hint && ++s_stall_ticks >= need) {
					itu_no_sig_hint(1);
				}
				if (s_no_sig_hint && !s_nosig_prepared) {
					xSemaphoreTake(itu_mutex, portMAX_DELAY);
					if (itu_enable && s_no_sig_hint && !s_nosig_prepared) {
						itu_nosig_static_prepare();
					}
					xSemaphoreGive(itu_mutex);
				}
			}
			continue;
		}
		//printf("received address 0x%x.\n", ulNotifiedValue);

		xSemaphoreTake(itu_mutex, portMAX_DELAY);
		if (!itu_enable) {
			if (video_cfg_done) {   /* 有视频层被丢弃才打一行, 防逐帧刷屏 */
				printf("[ITU] thread wake: enable=0, video_cfg_done %d->0\n", video_cfg_done);
			}
			xSemaphoreGive(itu_mutex);
			vVideoDisplayBufFree(dstaddr);
			/* 倒车显示优先级高，等倒车结束之后才释放视频显示资源 */
			if (itu_take_video) {
				vVideoDisplayBufGive();
				itu_take_video = 0;
			}
			video_cfg_done = 0;
			continue;
		}

		/* 获取视频显示资源 */
		if (!itu_take_video) {
			xVideoDisplayBufTake(portMAX_DELAY);
			itu_take_video = 1;
		}

		/* ---- 帧内容判定(每个证据独立触发, 2026-11-23 重构) ----
		 * 黑帧=自由运行断流(入场伪锁定也覆盖: 触发不要求 had_video);
		 * 冻结=解码器保持最后画面(伪锁定+冻结帧的唯一定罪证据);
		 * 恢复=连续好帧+寄存器确认(sig_ok)。s_had_video 只区分阈值档 */
		{
			unsigned fsum = 0;
			frame_black = itu_frame_probe(ulNotifiedValue, &fsum);
			frame_frozen = (fsum == s_last_frame_sum);
			s_last_frame_sum = fsum;
			s_stall_ticks = 0;   /* 有帧到达, 停滞计数复位 */

			if (frame_black) {
				s_real_frames = 0;
				s_frozen_frames = 0;
				if (!s_no_sig_hint) {
					int need = s_had_video ? NOSIG_BLACK_TRIG_FRAMES
					                       : NOSIG_BLACK_ENTRY_FRAMES;
					if (++s_black_frames >= need) {
						itu_no_sig_hint(1);
					}
				}
			} else {
				s_black_frames = 0;
			}
			if (frame_frozen) {
				s_real_frames = 0;
				if (!s_no_sig_hint &&
					++s_frozen_frames >= NOSIG_FROZEN_FRAMES) {
					itu_no_sig_hint(1);
				}
			} else {
				s_frozen_frames = 0;
			}
			if (!frame_black && !frame_frozen) {
				if (++s_real_frames >= NOSIG_REAL_STABLE_FRAMES) {
					s_had_video = 1;   /* 连续好帧 = 真实画面在出 */
				}
				if (s_no_sig_hint && s_sig_ok &&
					s_real_frames >= NOSIG_REAL_CONFIRM_FRAMES) {
					itu_no_sig_hint(0);   /* 撤字: 单向完成, 视频真正出来才切 */
				}
			}
		}

		if (s_no_sig_hint) {
			/* 无信号静态画面: 准备一次后持续显示, 不消费新帧/PXP/显示缓冲——
			 * 文字期间画面绝对静止, 重锁定垃圾帧不上屏, 过渡为单帧硬切 */
			if (!s_nosig_prepared) {
				itu_nosig_static_prepare();
			}
			xSemaphoreGive(itu_mutex);
			vTaskDelay(pdMS_TO_TICKS(1));
			continue;
		}

		/* ---- 显示门控(2026-11-23 重构): 只显示真实画面帧 ----
		 * (video_cfg_done || s_sig_ok): 信号未确认的垃圾帧不上屏(屏保持
		 *   home 或上一好帧), 视频层只在"视频真正出来"时开;
		 * !black && !frozen: 坏帧不上屏——屏保持上一好帧直到文字/下个好帧
		 *   vsync 单帧切换, 消灭"黑帧/冻结帧+辅助线"中间画面(无闪烁核心) */
		if (!(video_cfg_done || s_sig_ok) || frame_black || frame_frozen) {
			xSemaphoreGive(itu_mutex);
			vTaskDelay(pdMS_TO_TICKS(1));
			continue;
		}

		if (!ark_lcd_get_osd_info_atomic_isactive(LCD_VIDEO_LAYER)) {
			ark_lcd_wait_for_vsync();
		}

		/* 通过该接口获取视频显示共用的缓存可以避免切换过程中的黑屏、
		   花屏等问题 */
		dstaddr = ulVideoDisplayBufGet();

		yaddr = ulNotifiedValue;
		uvaddr = yaddr + itu_para.in_width * itu_para.in_height;
#ifndef VIN_SMALL_MEM
		if (itu_para.out_format == ITU_YUV422)
			format = PXP_SRC_FMT_YUV2P422;
		else
#endif
			format = PXP_SRC_FMT_YUV2P420;
		pxp_scaler_rotate(yaddr, uvaddr, 0, format, itu_para.in_width, itu_para.in_height,
			dstaddr, 0, PXP_OUT_FMT_RGB565, itu_para.out_width, itu_para.out_height, LCD_ROTATE_ANGLE);
		/* [CARBACK] 叠加倒车辅助线图片(764x300 @ viewer 130,250) */
		carback_overlay_reversal_line(dstaddr, (int)itu_para.out_width, (int)itu_para.out_height);
#ifdef REVERSE_TRACK
		extern int get_reverse_track_index(void);
		static int index = 58;
		index = get_reverse_track_index();
		xm_vg_set_gpu_fb_addr(dstaddr);
		xm_vg_draw_prepare(&index);
		xm_vg_draw_start();
#endif
		LcdOsdInfo info = {0};
#if LCD_ROTATE_ANGLE == LCD_ROTATE_ANGLE_180
		/* [CARBACK] OSD position is panel-native, PXP only rotates pixels:
		 * map to the opposite side for a 180-degree mounted panel */
		info.x = LCD_WIDTH  - itu_para.out_x - itu_para.out_width;
		info.y = LCD_HEIGHT - itu_para.out_y - itu_para.out_height;
		if ((int)info.x < 0) info.x = 0;
		if ((int)info.y < 0) info.y = 0;
#else
		info.x = itu_para.out_x;
		info.y = itu_para.out_y;
#endif
		info.width = itu_para.out_width;
		info.height = itu_para.out_height;
		info.format = LCD_OSD_FORAMT_RGB565;
		info.yaddr = dstaddr;
		if (!video_cfg_done) {
			/* 首帧开层: 显示门控已保证 sig_ok(真实画面已确认) */
			printf("[ITU] first frame: enable VIDEO layer\n");
			video_cfg_done = 1;
			ark_lcd_set_osd_info_atomic(LCD_VIDEO_LAYER, &info);
			ark_lcd_osd_enable(LCD_VIDEO_LAYER, 1);
			ark_lcd_set_osd_sync(LCD_VIDEO_LAYER);
#ifndef REVERSE_UI
			/* [CARBACK] 倒车界面只显示视频层, 关闭 UI 层 */
			ark_lcd_osd_enable(LCD_OSD1, 0);
			ark_lcd_set_osd_sync(LCD_OSD1);
#endif
		} else {
			/* [CARBACK] 请求在 LCD vsync 中断里切换视频帧, 避免上下文切换撕裂 */
			ark_lcd_set_video_pending(dstaddr);
		}
		vVideoDisplayBufRender(dstaddr);
		xSemaphoreGive(itu_mutex);
		vTaskDelay(pdMS_TO_TICKS(1));
	}
}

int itu_init(void)
{
	sys_soft_reset(softreset_itu);

	itu_mutex = xSemaphoreCreateMutex();

#ifndef VIN_SMALL_MEM
	itu_buf = pvPortMalloc(ITUFRAME_MAX_WIDTH * ITUFRAME_MAX_HEIGHT * 2 * ITU656IN_BUF_NUM);
#else
	itu_buf = pvPortMalloc(ITUFRAME_MAX_WIDTH * ITUFRAME_MAX_HEIGHT * 3 / 2 * ITU656IN_BUF_NUM);
#endif
	if (!itu_buf) {
		printf("Itu malloc memory fail.\n");
		return -ENOMEM;
	}

	if (xTaskCreate(itu_display_thread, "itudis", configMINIMAL_STACK_SIZE, NULL,
		configMAX_PRIORITIES - 2, &itu_task) != pdPASS) {
		printf("create itu display task fail.\n");
		return -1;
	}

	request_irq(ITU_IRQn, 0, itu_interupt_handler, NULL);

	return 0;
}
