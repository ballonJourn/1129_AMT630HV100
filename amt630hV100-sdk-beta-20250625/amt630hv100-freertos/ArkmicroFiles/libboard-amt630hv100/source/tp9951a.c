#include "FreeRTOS.h"
#include "board.h"
#include "chip.h"

#ifdef VIDEO_DECODER_TP9951A

#define tp9951a_RST_GPIO		77
#define tp9951a_SLAVE_ADDR	(0x8a >> 1)


/*-----------------------------------------------------------*/

static int tp9951a_i2c_read(struct i2c_adapter *adap,
			   u8 reg, u8 *buf, int len)
{
	struct i2c_msg msgs[2];
	u8 wbuf[1];
	int ret;

	//wbuf[0] = reg >> 8;
	//wbuf[1] = reg & 0xFF;
	wbuf[0] = reg;

	msgs[0].flags = 0;
	msgs[0].addr  = tp9951a_SLAVE_ADDR;
	msgs[0].len   = 1;
	msgs[0].buf   = (u8 *)&wbuf;

	msgs[1].flags = I2C_M_RD;
	msgs[1].addr  = tp9951a_SLAVE_ADDR;
	msgs[1].len   = len;
	msgs[1].buf   = buf;

	ret = i2c_transfer(adap, msgs, 2);
	return ret < 0 ? ret : (ret != ARRAY_SIZE(msgs) ? -EIO : 0);
}


static int tp9951a_i2c_write (struct i2c_adapter *adap, unsigned int addr, unsigned int data)
{
	struct i2c_msg msg;
	int ret = -1;
	u8 retries = 0;
	u8 buf[2];

	buf[0] = (addr & 0xFF);
	buf[1] = (data & 0xFF);

	msg.flags = !I2C_M_RD;
	msg.addr  = tp9951a_SLAVE_ADDR;
	msg.len   = sizeof(buf);
	msg.buf   = buf;
	
	while(retries < 5)
	{
		ret = i2c_transfer(adap, &msg, 1);
		if (ret == 1)
			break;
		retries++;
	}
		
	if (retries >= 5)
	{
		printf("%s timeout\n", __FUNCTION__);
		return -1;
	}

	return 0;
}

/* static unsigned int tp9951a_i2c_read(struct i2c_adapter *adap, unsigned int addr)
{
	struct i2c_msg msgs[2];
	int retries = 0;
	int ret = -1;
	u8 buf;

	buf = addr & 0xFF;
	
	msgs[0].flags = !I2C_M_RD;
	msgs[0].addr  = tp9951a_SLAVE_ADDR;
	msgs[0].len   = 1;
	msgs[0].buf   = &buf;
	msgs[1].flags = I2C_M_RD;
	msgs[1].addr  = tp9951a_SLAVE_ADDR;
	msgs[1].len   = 1;
	msgs[1].buf   = &buf;
	
	while(retries < 5)
	{
		ret = i2c_transfer(adap, msgs, 2);
		if(ret == 2)
			break;
		retries++;
	}
	
	if (retries >= 5)
	{
		printf( "%s timeout\n", __FUNCTION__);
		return 0;
	}

	return buf;
} */

static void tp9951a_reset(void)
{
	gpio_direction_output(tp9951a_RST_GPIO, 1);
	vTaskDelay(10);
	gpio_direction_output(tp9951a_RST_GPIO, 0);
	vTaskDelay(10);
	gpio_direction_output(tp9951a_RST_GPIO, 1);
	vTaskDelay(100);

}

typedef struct _RXCCHIPstaticPara
{
    unsigned int addr;
    unsigned int dat;
} RXCHIPstaticPara;

#if VIDEO_IN_FORMAT == VIN_AHD_720P_25
const RXCHIPstaticPara tp9951am_720p_25_staticPara[]=
{
	{0x40, 0x00}, //select decoder page
	{0x06, 0x12}, //default value		

	{0x25, 0xff},
	{0x26, 0x05},
	{0x27, 0x2d},   				
	{0x42, 0x00},//common setting for all format	
	{0x4c, 0x43},	//common setting for all format		
	{0x4e, 0x1d}, //common setting for dvp output
	{0x54, 0x04}, //common setting for dvp output
	{0xf6, 0x00},	//common setting for all format	
	{0xf7, 0x44}, //common setting for dvp output

	{0xfa, 0x00}, //common setting for dvp output

	{0x1b, 0x01}, //common setting for dvp output		
	{0x41, 0x00},	//video MUX select
		
	{0x40, 0x08},//common setting for all format	
	{0x13, 0xef}, //common setting for dvp output
	{0x14, 0x41}, //common setting for dvp output	
	{0x15, 0x02}, //common setting for dvp output			
	
	{0x40, 0x00}, //select decoder page

	//dvp out setting
	{0x40, 0x08}, //select mipi page
	{0x12, 0x54},			
	{0x13, 0xef},	
	{0x14, 0x41},
	{0x15, 0x12},		
	{0x40, 0x00},


};

const RXCHIPstaticPara tp9951am_720p_25_staticPara2[]=
{
	{0x40, 0x08},//back to mipi page	

	{0x10, 0xa0},//PLL reset
	{0x10, 0x20},

	{0x40, 0x00},//back to decoder page

	{0x02, 0xca},
	{0x07, 0xc0},
	{0x0b, 0xc0}, 		
	{0x0c, 0x13},
	{0x0d, 0x50}, 

	{0x15, 0x13},
	{0x16, 0x15},
	{0x17, 0x00},
	{0x18, 0x19},
	{0x19, 0xd0},
	{0x1a, 0x25},			
	{0x1c, 0x07}, //1280*720, 25fps
	{0x1d, 0xbc}, //1280*720, 25fps

	{0x20, 0x30}, 
	{0x21, 0x84},
	{0x22, 0x36},
	{0x23, 0x3c},

	//{0x2a, 0x1e},//ceshitu

	{0x2b, 0x60}, 
	{0x2c, 0x2a},
	{0x2d, 0x30},
	{0x2e, 0x70},

	{0x30, 0x48}, 
	{0x31, 0xbb},
	{0x32, 0x2e},
	{0x33, 0x90},

	{0x35, 0x25},
	{0x38, 0x00},	
	{0x39, 0x18},


	{0x02, 0xce},
	{0x0d, 0x71},	
	{0x18, 0x1b},
	{0x20, 0x40},
	{0x21, 0x46},	
	{0x25, 0xfe},
	{0x26, 0x01},
	{0x2c, 0x3a},	
	{0x2d, 0x5a},
	{0x2e, 0x40},
	{0x30, 0x9e},
	{0x31, 0x20},	
	{0x32, 0x10},
	{0x33, 0x90},
};

#endif

#if VIDEO_IN_FORMAT == VIN_AHD_720P_30
const RXCHIPstaticPara tp9951am_720p_30_staticPara[]=
{

};
#endif

#if VIDEO_IN_FORMAT == VIN_CVBS_NTSC
const RXCHIPstaticPara tp9951am_cvbs_ntsc_staticPara[]=
{

};
#endif

#if VIDEO_IN_FORMAT == VIN_CVBS_PAL
const RXCHIPstaticPara tp9951am_cvbs_pal_staticPara[]=
{    

};
#endif

void tp9951_read_reg(struct i2c_adapter *adap)
{
	u8 temp;
	u8 readreg =0;

	tp9951a_i2c_write(adap, 0x40, 0x00);
	for(readreg = 0x00; readreg < 0xff;readreg++)
	{
		tp9951a_i2c_read(adap, readreg, &temp, 1);
		printf("0x40reg is 0x00 readreg is 0x%x,data is 0x%x\n",readreg,temp);
	}

	tp9951a_i2c_write(adap, 0x40, 0x08);
	for(readreg = 0x00; readreg < 0xff; readreg++)
	{
		tp9951a_i2c_read(adap, readreg, &temp, 1);
		printf("0x40reg is 0x08 readreg is 0x%x,data is 0x%x\n",readreg,temp);
	}
}

static void tp9951a_config(struct i2c_adapter *adap)
{
	int i;
	u8 temp;
	u8 readreg =0;
	//int val;
#if VIDEO_IN_FORMAT == VIN_CVBS_PAL
	for (i = 0; i < sizeof(tp9951am_cvbs_pal_staticPara) / sizeof(RXCHIPstaticPara); i++) 
	{
		tp9951a_i2c_write(adap, tp9951am_cvbs_pal_staticPara[i].addr, 
			tp9951am_cvbs_pal_staticPara[i].dat);
		
	}
#elif VIDEO_IN_FORMAT == VIN_CVBS_NTSC
		for (i = 0; i < sizeof(tp9951am_cvbs_ntsc_staticPara) / sizeof(RXCHIPstaticPara); i++) 
	{
		tp9951a_i2c_write(adap, tp9951am_cvbs_ntsc_staticPara[i].addr, 
			tp9951am_cvbs_ntsc_staticPara[i].dat);
		
	}
#elif  VIDEO_IN_FORMAT == VIN_AHD_720P_25
	for (i = 0; i < sizeof(tp9951am_720p_25_staticPara) / sizeof(RXCHIPstaticPara); i++) 
	{
		tp9951a_i2c_write(adap, tp9951am_720p_25_staticPara[i].addr, 
			tp9951am_720p_25_staticPara[i].dat);
		
	}

	tp9951a_i2c_read(adap, 0x06, &temp, 1);
	tp9951a_i2c_write(adap, 0x06, 0x80|temp);//PLL reset
	for (i = 0; i < sizeof(tp9951am_720p_25_staticPara2) / sizeof(RXCHIPstaticPara); i++) 
	{
		tp9951a_i2c_write(adap, tp9951am_720p_25_staticPara2[i].addr, 
			tp9951am_720p_25_staticPara2[i].dat);
		
	}

#elif VIDEO_IN_FORMAT == VIN_AHD_720P_30
	for (i = 0; i < sizeof(tp9951am_720p_30_staticPara) / sizeof(RXCHIPstaticPara); i++) 
	{
		tp9951a_i2c_write(adap, tp9951am_720p_30_staticPara[i].addr, 
			tp9951am_720p_30_staticPara[i].dat);
		
	}
#endif
}

struct i2c_adapter *tp9951adap;
static unsigned char s_26bit0 = 0xFFu;      /* 0x26bit0 当前状态(0xFF=未知) */

/* 视频信号检测(TP9951A FAE 官方方法, 2026-11-19):
 *  0x01 bit7 = 0 有信号 / 1 无信号;
 *  0x01 bit6+bit5 = H/V 锁定状态, 都=1 才算锁定;
 *  0x26 bit0: 未锁定期清 0(避免噪声误判), H/V 锁定后恢复 1(FAE 方式1);
 *  固定格式相机也可常置 1 直读 bit6/bit5(FAE 方式2) —— 本实现用方式1 动态维护。
 * 返回: 1=有稳定信号 0=无信号 -1=未初始化 */
int tp9951a_video_signal(void)
{
	struct i2c_adapter *adap = tp9951adap;
	u8 r01 = 0, r26 = 0;
	int locked, result;

	if (adap == NULL) {
		return -1;                              /* 未初始化 */
	}
	tp9951a_i2c_write(adap, 0x40, 0x00);        /* decoder page */
	tp9951a_i2c_read(adap, 0x01, &r01, 1);

	locked = ((r01 & 0x60) == 0x60u);           /* bit6+bit5 都=1: H/V 锁定 */
	result = (locked && ((r01 & 0x80) == 0u)) ? 1 : 0;

	/* 0x26bit0 动态维护: 未锁定=0(防噪声误判), 锁定=1(FAE 方式1) */
	{
		unsigned char want = locked ? 1u : 0u;

		if (s_26bit0 != want) {
			tp9951a_i2c_read(adap, 0x26, &r26, 1);
			r26 = (want != 0u) ? (r26 | 0x01u) : (r26 & ~0x01u);
			tp9951a_i2c_write(adap, 0x26, r26);
			s_26bit0 = want;
		}
	}

	return result;
}

int tp9951a_init(void)
{
	struct i2c_adapter *adap = NULL;
	
	tp9951a_reset();

	if (!(adap = i2c_open("i2c1"))) {
		printf("open i2c1 fail.\n");
		return -1;
	}
	tp9951adap = adap;
	tp9951a_config(adap);

	return 0;
}

#endif
