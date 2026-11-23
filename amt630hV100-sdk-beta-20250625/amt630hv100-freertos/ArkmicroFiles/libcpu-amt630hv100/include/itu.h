#ifndef _ITU_H
#define _ITU_H

typedef enum {
	ITU_Y_UV = 0,
	ITU_YUYV,
} ITU_YUV_TYPE;

typedef enum {
	ITU_YUV420 = 0,
	ITU_YUV422,
} ITU_OUT_FMT;

typedef struct {
	int in_width;
	int in_height;
	int out_x;
	int out_y;
	int out_width;
	int out_height;
	int out_format;
	int yuv_type;
	int itu601;
} ItuConfigPara;

int itu_init(void);
int itu_config(ItuConfigPara *para);
void itu_start(void);
void itu_stream_status(unsigned int *line_num, unsigned int *pix_num, unsigned int *isr);
void itu_sig_ok(int on);       /* carback: 信号确认(sig==1 连续500ms)——视频层显示门控之一 */
void itu_no_sig_hint(int on);  /* 无信号提示: 1=视频层烤入"无视频信号"文字(carback/显示线程双写) */
int itu_no_sig_hint_active(void);  /* 提示当前态查询(carback 恢复撤字判定用) */
void itu_nosig_set_lang(int lang); /* 无信号提示文字语言(0=zh 1=en 2=ja, 对应 usr param language) */
void itu_stop(void);

#endif
