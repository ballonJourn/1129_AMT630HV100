/*
 * FreeRTOS V202104.00
 * Copyright (C) 2017 Amazon.com, Inc. or its affiliates.  All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
 * the Software, and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
 * FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 * COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
 * IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * http://www.FreeRTOS.org
 * http://aws.amazon.com/freertos
 *
 * 1 tab == 4 spaces!
 */


 /******************************************************************************
 *
 * http://www.FreeRTOS.org/cli
 *
 ******************************************************************************/


/* FreeRTOS includes. */
#include "FreeRTOS.h"
#include "task.h"

/* Standard includes. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* FreeRTOS+CLI includes. */
#include "FreeRTOS_CLI.h"
#include "board.h"
#ifndef  configINCLUDE_TRACE_RELATED_CLI_COMMANDS
	#define configINCLUDE_TRACE_RELATED_CLI_COMMANDS 0
#endif

#ifndef configINCLUDE_QUERY_HEAP_COMMAND
	#define configINCLUDE_QUERY_HEAP_COMMAND 0
#endif

/*
 * The function that registers the commands that are defined within this file.
 */
#if defined(VIDEO_DECODER_TP9951A)
/*
 * Implements the "carback" command: 倒车视频信号检测验证(官方寄存器判别)。
 */
static BaseType_t prvCarbackCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
BaseType_t xSubLen = 0;
const char *pcSub = FreeRTOS_CLIGetParameter( pcCommandString, 1, &xSubLen );
char cArg[ 16 ];

	( void ) xWriteBufferLen;
	pcWriteBuffer[ 0 ] = '\0';
	cArg[ 0 ] = '\0';
	if( ( pcSub != NULL ) && ( xSubLen > 0 ) && ( xSubLen < ( BaseType_t ) sizeof( cArg ) ) )
	{
		memcpy( cArg, pcSub, ( size_t ) xSubLen );
		cArg[ xSubLen ] = '\0';
	}

	if( strcmp( cArg, "signal" ) == 0 )
	{
		extern int tp9951a_video_signal(void);
		extern void itu_stream_status(unsigned int *line_num, unsigned int *pix_num, unsigned int *isr);
		int sig = tp9951a_video_signal();
		unsigned ln = 0, pn = 0, isr = 0;
		itu_stream_status( &ln, &pn, &isr );
		snprintf( pcWriteBuffer, xWriteBufferLen,
			"\r\n[carback] video signal: %s | itu line=%u pix=%u isr=0x%03X\r\n",
			( sig < 0 ) ? "not initialized" : ( ( sig == 1 ) ? "PRESENT" : "NO SIGNAL" ),
			ln, pn, isr );
	}
	else
	{
		snprintf( pcWriteBuffer, xWriteBufferLen,
			"\r\n[carback] usage: carback signal\r\n" );
	}
	return pdFALSE;
}

static const CLI_Command_Definition_t xCarback =
{
	"carback",
	"\r\ncarback:\r\n signal: video signal detect (TP9951A official regs)\r\n",
	prvCarbackCommand,
	-1
};
#endif /* VIDEO_DECODER_TP9951A */

void vRegisterSampleCLICommands( void );

/*
 * Implements the task-stats command.
 */
static BaseType_t prvTaskStatsCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );

/*
 * Implements the run-time-stats command.
 */
#if( configGENERATE_RUN_TIME_STATS == 1 )
	static BaseType_t prvRunTimeStatsCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
#endif /* configGENERATE_RUN_TIME_STATS */

/*
 * Implements the echo-three-parameters command.
 */
static BaseType_t prvThreeParameterEchoCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );

/*
 * Implements the echo-parameters command.
 */
static BaseType_t prvParameterEchoCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );

#ifdef WIFI_SUPPORT
static BaseType_t prvParameterStartWifiCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
static BaseType_t prvParameterPingCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
static BaseType_t prvParameterStartBtcoLogCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
static BaseType_t prvParameterStartIwprivCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
#endif
static BaseType_t prvParameterIperfCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );

#if ENABLE_BD_USB_DVR_FUNC
static BaseType_t prvDVRCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
static BaseType_t prvDVRStatusCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
static BaseType_t prvDVRViewCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
static BaseType_t prvDVRDisplayCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
static BaseType_t prvDVRPreviewCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
static BaseType_t prvDVRFpsCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
static BaseType_t prvDVRFileListCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
#endif

static BaseType_t prvParameterSysLogCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
#ifdef HCN_AD82128_DEBUG_ENABLE
static BaseType_t prvAd82128Command( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
#endif

/*
 * Implements the "query heap" command.
 */
#if( configINCLUDE_QUERY_HEAP_COMMAND == 1 )
	static BaseType_t prvQueryHeapCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
#endif

/*
 * Implements the "trace start" and "trace stop" commands;
 */
#if( configINCLUDE_TRACE_RELATED_CLI_COMMANDS == 1 )
	static BaseType_t prvStartStopTraceCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString );
#endif

/* Structure that defines the "task-stats" command line command.  This generates
a table that gives information on each task in the system. */
static const CLI_Command_Definition_t xTaskStats =
{
	"task-stats", /* The command string to type. */
	"\r\ntask-stats:\r\n Displays a table showing the state of each FreeRTOS task\r\n",
	prvTaskStatsCommand, /* The function to run. */
	0 /* No parameters are expected. */
};

/* Structure that defines the "echo_3_parameters" command line command.  This
takes exactly three parameters that the command simply echos back one at a
time. */
static const CLI_Command_Definition_t xThreeParameterEcho =
{
	"echo-3-parameters",
	"\r\necho-3-parameters <param1> <param2> <param3>:\r\n Expects three parameters, echos each in turn\r\n",
	prvThreeParameterEchoCommand, /* The function to run. */
	3 /* Three parameters are expected, which can take any value. */
};

/* Structure that defines the "echo_parameters" command line command.  This
takes a variable number of parameters that the command simply echos back one at
a time. */
static const CLI_Command_Definition_t xParameterEcho =
{
	"echo-parameters",
	"\r\necho-parameters <...>:\r\n Take variable number of parameters, echos each in turn\r\n",
	prvParameterEchoCommand, /* The function to run. */
	-1 /* The user can enter any number of commands. */
};

#if( configGENERATE_RUN_TIME_STATS == 1 )
	/* Structure that defines the "run-time-stats" command line command.   This
	generates a table that shows how much run time each task has */
	static const CLI_Command_Definition_t xRunTimeStats =
	{
		"run-time-stats", /* The command string to type. */
		"\r\nrun-time-stats:\r\n Displays a table showing how much processing time each FreeRTOS task has used\r\n",
		prvRunTimeStatsCommand, /* The function to run. */
		0 /* No parameters are expected. */
	};
#endif /* configGENERATE_RUN_TIME_STATS */

#if( configINCLUDE_QUERY_HEAP_COMMAND == 1 )
	/* Structure that defines the "query_heap" command line command. */
	static const CLI_Command_Definition_t xQueryHeap =
	{
		"query-heap",
		"\r\nquery-heap:\r\n Displays the free heap space, and minimum ever free heap space.\r\n",
		prvQueryHeapCommand, /* The function to run. */
		0 /* The user can enter any number of commands. */
	};
#endif /* configQUERY_HEAP_COMMAND */

#if configINCLUDE_TRACE_RELATED_CLI_COMMANDS == 1
	/* Structure that defines the "trace" command line command.  This takes a single
	parameter, which can be either "start" or "stop". */
	static const CLI_Command_Definition_t xStartStopTrace =
	{
		"trace",
		"\r\ntrace [start | stop]:\r\n Starts or stops a trace recording for viewing in FreeRTOS+Trace\r\n",
		prvStartStopTraceCommand, /* The function to run. */
		1 /* One parameter is expected.  Valid values are "start" and "stop". */
	};
#endif /* configINCLUDE_TRACE_RELATED_CLI_COMMANDS */

#ifdef WIFI_SUPPORT
	static const CLI_Command_Definition_t xStartWifi =
	{
		"startwifi",
		"\r\nstartwifi [ap | sta]:\r\n Starts AP or STA in FreeRTOS+Trace\r\n",
		prvParameterStartWifiCommand, /* The function to run. */
		0 /* One parameter is expected.  Valid values are "start" and "stop". */
	};
    static const CLI_Command_Definition_t xPingCmd =
	{
		"ping",
		"\r\nping [192.168.13.20]:\r\n ping remote device in FreeRTOS+Trace\r\n",
		prvParameterPingCommand, /* The function to run. */
		1 /* One parameter is expected.  Valid values are "start" and "stop". */
	};
	static const CLI_Command_Definition_t xStartBtCoLog =
	{
		"startbtcolog",
		"\r\nstartbtcolog:\r\n Starts btco log in FreeRTOS+Trace\r\n",
		prvParameterStartBtcoLogCommand, /* The function to run. */
		0 /* One parameter is expected.  Valid values are "start" and "stop". */
	};

	static const CLI_Command_Definition_t xStartIwprivCmd =
	{
		"iwpriv",
		"\r\niwpriv dbg [flow | rx] :\r\n Starts btco log in FreeRTOS+Trace\r\n",
		prvParameterStartIwprivCommand, /* The function to run. */
		0
	};
#endif
	static const CLI_Command_Definition_t xIperfCmd =
	{//��iperfֻ����������ͨwifi��Ƶ����
		"iperf",
		"\r\n iperf [ip] [port]:\r\n Starts iperf client\r\n",
		prvParameterIperfCommand, /* The function to run. */
		0 /* One parameter is expected.  Valid values are "start" and "stop". */
	};

	static const CLI_Command_Definition_t xSysLogCmd =
	{
		"sysLog",
		"\r\n syslog [0|1], open or close syslog\r\n",
		prvParameterSysLogCommand, /* The function to run. */
		1 /* One parameter is expected.*/
	};

#if ENABLE_BD_USB_DVR_FUNC
/* Structure that defines the "dvr" command line command. */
static const CLI_Command_Definition_t xDVRCommand =
{
	"dvr",
	"\r\ndvr [getid|recstart|recstop|snap|sos|getlist|delfile|pbstart|pbpause|pbstop|pbff|pbfb|getsts|gettf] [mode] [index]:\r\n DVR control\r\n",
	prvDVRCommand, /* The function to run. */
	-1 /* The user can enter any number of commands. */
};

/* Structure that defines the "dvrstatus" command line command. */
static const CLI_Command_Definition_t xDVRStatusCommand =
{
	"dvrstatus",
	"\r\ndvrstatus:\r\n Display DVR status (SD, recording, MIC, etc)\r\n",
	prvDVRStatusCommand, /* The function to run. */
	0 /* No parameters are expected. */
};

/* Structure that defines the "dvrview" command line command. */
static const CLI_Command_Definition_t xDVRViewCommand =
{
	"dvrview",
	"\r\ndvrview [0|1|2|3|4]:\r\n Switch DVR view mode: 0=front, 1=rear, 2=f+r, 3=r+f, 4=hzh\r\n",
	prvDVRViewCommand, /* The function to run. */
	1 /* One parameter is expected. */
};

/* Structure that defines the "dvrdsp" command line command. */
static const CLI_Command_Definition_t xDVRDisplayCommand =
{
	"dvrdsp",
	"\r\ndvrdsp [x] [y] [w] [h]:\r\n Set DVR display window position and size\r\n",
	prvDVRDisplayCommand, /* The function to run. */
	4 /* Four parameters are expected: x y width height */
};

/* Structure that defines the "dvrpreview" command line command. */
static const CLI_Command_Definition_t xDVRPreviewCommand =
{
	"dvrpreview",
	"\r\ndvrpreview [0|1]:\r\n Enable/disable DVR preview mode (0=disable jpeg decode, 1=enable)\r\n",
	prvDVRPreviewCommand, /* The function to run. */
	1 /* One parameter is expected. */
};

/* Structure that defines the "dvrfps" command line command. */
static const CLI_Command_Definition_t xDVRFpsCommand =
{
	"dvrfps",
	"\r\ndvrfps [0|1]:\r\n Enable/disable per-second DVR FPS log line (default ON)\r\n",
	prvDVRFpsCommand, /* The function to run. */
	1 /* One parameter is expected. */
};

/* Structure that defines the "dvrfilelist" command line command. */
static const CLI_Command_Definition_t xDVRFileListCommand =
{
	"dvrfilelist",
	"\r\ndvrfilelist:\r\n Dump cached DVR file names (front/rear, video/photo)\r\n",
	prvDVRFileListCommand, /* The function to run. */
	0 /* No parameters are expected. */
};
#endif
#ifdef HCN_AD82128_DEBUG_ENABLE
#if defined(HCN_AUDIO_MANAGE_ENABLE)
extern void audio_manage_volume_dump( char *buf, int buflen ); /* audio_manage/hcn_audio_manage.h */
extern int  ad82128b_dump_all_regs( void );                    /* libboard ad82128b.c */
#endif
/*
 * Implements the "ad82128" command: ad82128 dump
 * 回读 AD82128B 功放关键状态寄存器(非破坏性 I2C 读):
 *   0x01/0x02(mute,0x40)/0x03(vol)/0x1a/0x5b/0x4d/0x4e/0x51
 */
static BaseType_t prvAd82128Command( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
BaseType_t xParamLen = 0;
const char *pcParam = FreeRTOS_CLIGetParameter( pcCommandString, 1, &xParamLen );
char cLine[ 160 ];

	pcWriteBuffer[ 0 ] = '\0';

	if( ( pcParam != NULL ) && ( xParamLen == ( BaseType_t ) strlen( "dump" ) ) && ( strncmp( pcParam, "dump", xParamLen ) == 0 ) )
	{
		if( ad82128b_dump_regs( cLine, ( int ) sizeof( cLine ) ) < 0 )
		{
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[ad82128] dump fail (driver not ready?)\r\n" );
		}
		else
		{
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[ad82128] %s\r\n", cLine );
			#if defined(HCN_AUDIO_MANAGE_ENABLE)
			/* 附加软件侧音量状态行(与 0x03 PA 寄存器值对照) */
			{
				size_t xUsedLen = strlen( pcWriteBuffer );

				audio_manage_volume_dump( cLine, ( int ) sizeof( cLine ) );
				snprintf( pcWriteBuffer + xUsedLen, xWriteBufferLen - xUsedLen,
					"[ad82128] %s\r\n", cLine );
			}
			#endif
		}
		return pdFALSE;
	}

	if( ( pcParam != NULL ) && ( xParamLen == ( BaseType_t ) strlen( "dumpall" ) ) && ( strncmp( pcParam, "dumpall", xParamLen ) == 0 ) )
	{
		/* 全量回读调参表寄存器: 行数多, 直接 printf 分行, 不走单输出缓冲 */
		( void ) ad82128b_dump_all_regs();
		pcWriteBuffer[ 0 ] = '\0';
		return pdFALSE;
	}

	snprintf( pcWriteBuffer, xWriteBufferLen,
		"\r\nUsage: ad82128 dump|dumpall\r\n"
		"  dump    Read key status regs (0x01/0x02/0x03/0x04/0x05/0x1a/0x5b/0x4d/0x4e/0x51)\r\n"
		"  dumpall Read ALL table regs (103 entries, from m_reg_tab)\r\n" );
	return pdFALSE;
}

/* Structure that defines the "ad82128" command line command. */
static const CLI_Command_Definition_t xAd82128Command =
{
	"ad82128",
	"\r\nad82128 dump|dumpall:\r\n Read AD82128B amp key / all regs\r\n",
	prvAd82128Command, /* The function to run. */
	-1 /* The user can enter any number of commands. */
};
#endif /* HCN_AD82128_DEBUG_ENABLE */
/*-----------------------------------------------------------*/
#if defined(AUDIO_CODEC_ADC_IC) && (AUDIO_CODEC_ADC_IC == AUDIO_CODEC_ADC_ES7243E)
/*
 * Implements the "es7243e" command: es7243e gain [0x01-0x1e]
 * 查询/设置当前实例 ES7243E PGA 模拟增益(reg 0x20/0x21)。
 * 收音降噪调参:FM 播放中调用,当前实例即收音(0x12);
 * 注意不能用 i2c 命令直写(16bit 寄存器地址语义,对 8bit 器件是破坏性写)。
 */
static BaseType_t prvEs7243eCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
BaseType_t xParamLen = 0;
const char *pcParam = FreeRTOS_CLIGetParameter( pcCommandString, 1, &xParamLen );

	pcWriteBuffer[ 0 ] = '\0';

	if( ( pcParam != NULL ) && ( xParamLen == 4 ) && ( strncmp( pcParam, "gain", 4 ) == 0 ) )
	{
		BaseType_t xValLen = 0;
		const char *pcVal = FreeRTOS_CLIGetParameter( pcCommandString, 2, &xValLen );

		if( ( pcVal == NULL ) || ( xValLen == 0 ) )
		{
			if( es7243e_pgain( -1 ) < 0 )
			{
				snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[es7243e] gain query fail\r\n" );
			}
			return pdFALSE;
		}

		if( xValLen < 12 )
		{
			char cVal[ 12 ];
			int v;

			memcpy( cVal, pcVal, ( size_t ) xValLen );
			cVal[ xValLen ] = '\0';
			v = ( int ) strtol( cVal, NULL, 0 );	/* 接受 0x.. / 十进制 */
			if( es7243e_pgain( v ) < 0 )
			{
				snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[es7243e] gain set fail (range 0x01-0x1e)\r\n" );
			}
		}
		else
		{
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[es7243e] gain arg too long\r\n" );
		}
		return pdFALSE;
	}

	snprintf( pcWriteBuffer, xWriteBufferLen,
		"\r\nUsage: es7243e gain [0x01-0x1e]\r\n"
		"  Set/query PGA analog gain (reg 0x20/0x21) on current instance\r\n"
		"  FM tuning: keep radio playing (current instance = radio 0x12)\r\n" );
	return pdFALSE;
}

/* Structure that defines the "es7243e" command line command. */
static const CLI_Command_Definition_t xEs7243eCommand =
{
	"es7243e",
	"\r\nes7243e gain [0x01-0x1e]:\r\n Set/query ES7243E PGA analog gain (current instance)\r\n",
	prvEs7243eCommand,
	-1
};
#endif /* AUDIO_CODEC_ADC_ES7243E */
/*-----------------------------------------------------------*/

#if defined(HCN_AUDIO_MANAGE_ENABLE)
#include "../../app/hcn/mw/audio_manage/hcn_audio_manage.h"
#include "../../app/hcn/mw/audio_manage/hcn_audio_priority.h"
#include "../../app/hcn/mw/audio_manage/hcn_audio_mixer.h"
#include "../../app/hcn/mw/audio_manage/hcn_audio_dump.h"
/*
 * Implements the "audio" command: audio vol <0-40> / audio src mic|radio|off
 * 功放音量设置 + I2S 上行输入源(mic/收音)切换调试接口。
 * vol 走 audio_manage_set_volume(3s 停调后自动持久化到 usr_param);
 * src 走 audio_manage_uplink_start/stop(内部含 GPIO99 mux 切换 + 500ms 消抖
 * + ES7243E 实例切换;收音环回出声还需 AUDIO_SRC_RADIO 下行已启)。
 */
static BaseType_t prvAudioCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
BaseType_t xSubLen = 0, xArgLen = 0;
const char *pcSub = FreeRTOS_CLIGetParameter( pcCommandString, 1, &xSubLen );
const char *pcArg = FreeRTOS_CLIGetParameter( pcCommandString, 2, &xArgLen );
char cArg[ 16 ];
char cLine[ 128 ];

	pcWriteBuffer[ 0 ] = '\0';

	if( pcSub == NULL )
	{
		snprintf( pcWriteBuffer, xWriteBufferLen,
			"\r\nUsage: audio <subcmd>\r\n"
			"  vol <0-40>    Set output volume (persist after 3s idle)\r\n"
"  trim <s> <db> Per-source loudness trim, s:1music 2call 3fm 4alarm\r\n"
			"  radio start   FM loopback full chain start (hear radio/noise)\r\n"
			"  radio stop    FM loopback stop\r\n"
			"  src mic       Uplink input -> MIC (16k/1ch/16bit)\r\n"
			"  src radio     Uplink input -> Radio (44.1k/2ch/16bit)\r\n"
			"  src off       Stop uplink & restore MIC default\r\n"
"  micgain <x>   MIC uplink digital gain 0.1-4.0 (default 1.3)\r\n"
"  chime         Play key chime via mixer overlay\r\n"
"  dump <sec>    Dump cap+PA PCM to /usb wav, FM debug (dump stop=end)\r\n"
"  volcal ...    Volume calib: show / <vol> <reg> / clear [vol]\r\n"
"  btdump <sec>  BT call AEC capture: mic+hfp wav to /usb (btdump stop=end)\r\n"
);
		return pdFALSE;
	}

	cArg[ 0 ] = '\0';
	if( ( pcArg != NULL ) && ( xArgLen > 0 ) && ( xArgLen < ( BaseType_t ) sizeof( cArg ) ) )
	{
		memcpy( cArg, pcArg, ( size_t ) xArgLen );
		cArg[ xArgLen ] = '\0';
	}

		if( ( xSubLen == 4 ) && ( strncmp( pcSub, "trim", 4 ) == 0 ) )
		{
			/* audio trim              -> dump 全部分源 trim
			   audio trim <src> <db>   -> 设置(1=bt_music 2=bt_call 3=fm 4=alarm) */
			const char *pcDb = FreeRTOS_CLIGetParameter( pcCommandString, 3, &xArgLen );
			char cDb[ 12 ];

			cDb[ 0 ] = '\0';
			if( ( pcDb != NULL ) && ( xArgLen > 0 ) && ( xArgLen < ( BaseType_t ) sizeof( cDb ) ) )
			{
				memcpy( cDb, pcDb, ( size_t ) xArgLen );
				cDb[ xArgLen ] = '\0';
			}

			if( ( cArg[ 0 ] == '\0' ) || ( atoi( cArg ) == 0 ) )
			{
				int i;
				static const char * const pcTrimNames[] =
					{ "", "bt_music", "bt_call", "radio(fm)", "alarm" };

				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] src trim(dB, FM=0 base):\r\n" );
				for( i = 1; i <= 4; i++ )
				{
					size_t xUsed = strlen( pcWriteBuffer );

					snprintf( pcWriteBuffer + xUsed, xWriteBufferLen - xUsed,
						"[audio] %d %-10s = %d dB\r\n", i, pcTrimNames[ i ],
						audio_manage_get_src_trim( i ) );
				}
			}
			else if( ( cDb[ 0 ] == '\0' ) ||
					 ( audio_manage_set_src_trim( atoi( cArg ), atoi( cDb ) ) != 0 ) )
			{
				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] usage: audio trim <src 1-4> <-24..24 dB>\r\n" );
			}
			else
			{
				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] set trim src=%s db=%s ok\r\n", cArg, cDb );
			}
			return pdFALSE;
		}

		if( ( xSubLen == 6 ) && ( strncmp( pcSub, "volcal", 6 ) == 0 ) )
		{
			/* audio volcal              -> 41 格 vol/ROM/OVR/eff 表
			   audio volcal <vol> <reg> -> 覆盖该格 PA 码(0x.. 或十进制)并切到该格
			   audio volcal clear [vol] -> 清覆盖(缺省 0xFF 全清) */
			const char *pcVal2 = FreeRTOS_CLIGetParameter( pcCommandString, 3, &xArgLen );
			char cVal2[ 12 ];

			cVal2[ 0 ] = '\0';
			if( ( pcVal2 != NULL ) && ( xArgLen > 0 ) && ( xArgLen < ( BaseType_t ) sizeof( cVal2 ) ) )
			{
				memcpy( cVal2, pcVal2, ( size_t ) xArgLen );
				cVal2[ xArgLen ] = '\0';
			}

			if( ( cArg[ 0 ] == '\0' ) || ( strcmp( cArg, "show" ) == 0 ) )
			{
				/* 41 行分 9 段输出, 每段 5 行 <128B 适配 cLine 缓冲 */
				static const int s_seg[ 10 ] = { 0, 5, 10, 15, 20, 25, 30, 35, 38, 41 };
				int s;
				size_t used = 0;

				snprintf( pcWriteBuffer, xWriteBufferLen, "vol  ROM  OVR  eff(0x03)\r\n" );
				for( s = 0; s < 9; s++ )
				{
					audio_manage_volcal_dump( cLine, ( int ) sizeof( cLine ),
						s_seg[ s ], s_seg[ s + 1 ] - 1 );
					used = strlen( pcWriteBuffer );
					strncat( pcWriteBuffer, cLine, xWriteBufferLen - used - 1 );
				}
			}
			else if( ( strcmp( cArg, "clear" ) == 0 ) )
			{
				int r = audio_manage_volcal_clear( ( cVal2[ 0 ] != '\0' ) ? ( uint8_t ) atoi( cVal2 ) : 0xFFu );

				snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] volcal clear%s: %s\r\n",
					cVal2, ( r == 0 ) ? "ok" : "fail" );
			}
			else if( cVal2[ 0 ] != '\0' )
			{
				int vol = atoi( cArg );
				int reg = ( int ) strtoul( cVal2, NULL, 0 );
				int r = audio_manage_volcal_set( ( uint8_t ) vol, ( uint8_t ) reg );

				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] volcal vol=%d reg=0x%02X: %s\r\n",
					vol, ( unsigned ) reg,
					( r == 0 ) ? "ok (applied, measure now)" :
					( ( r == -2 ) ? "fail: mutex busy" : "fail: vol 0-40 / reg 1-255" ) );
			}
			else
			{
				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] usage: audio volcal [show | <vol 0-40> <reg> | clear [vol]]\r\n" );
			}
			return pdFALSE;
		}

		if( ( xSubLen == 6 ) && ( strncmp( pcSub, "btdump", 6 ) == 0 ) )
		{
			/* audio btdump <sec>  蓝牙通话上下行(mic+hfp)同起抓盘, AEC 分析
			   audio btdump stop   提前结束 */
			if( ( cArg[ 0 ] != '\0' ) && ( strcmp( cArg, "stop" ) == 0 ) )
			{
				hcn_audio_dump_stop();
				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] btdump stop requested\r\n" );
			}
			else
			{
				unsigned int sec = ( unsigned int ) atoi( cArg );

				hcn_audio_dump_start_bt( sec );
				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] btdump %us (0=default 10s), files: /usb/am_dump_{mic,hfp}.wav\r\n",
					sec );
			}
			return pdFALSE;
		}

		if( ( xSubLen == 3 ) && ( strncmp( pcSub, "vol", 3 ) == 0 ) )
	{
		int v = atoi( cArg );

		if( ( cArg[ 0 ] == '\0' ) || ( v < 0 ) || ( v > 40 ) )
		{
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] usage: audio vol <0-40>\r\n" );
		}
		else if( audio_manage_set_volume( ( unsigned char ) v ) != 0 )
		{
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] set volume %d fail\r\n", v );
		}
		else
		{
			size_t xUsedLen;

			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] set volume %d ok\r\n", v );
			xUsedLen = strlen( pcWriteBuffer );
			audio_manage_volume_dump( cLine, ( int ) sizeof( cLine ) );
			snprintf( pcWriteBuffer + xUsedLen, xWriteBufferLen - xUsedLen, "[audio] %s\r\n", cLine );
		}
		return pdFALSE;
	}

	/* 收音整链触发:一次调用串起 下行设备+功放 + mux切换 + ES7243E(0x12) + I2S0
	 * 采集 + 录音帧环回写播放,喇叭直接出收音声(FM 恒有模拟信号,沙沙声即可验证) */
	if( ( xSubLen == 5 ) && ( strncmp( pcSub, "radio", 5 ) == 0 ) )
	{
		audio_format_t fmt;

		fmt.samplerate = 44100; fmt.channels = 2; fmt.samplebits = 16;

		if( strcmp( cArg, "start" ) == 0 )
		{
			/* 走音源优先级"多媒体后入优先"切换:蓝牙音乐播放中自动切到 FM;
			 * 被电话/报警占用(-2)则忽略 */
			int iRet = audio_priority_multimedia_switch( AUDIO_SRC_RADIO, &fmt );
			if( iRet == 0 )
			{
				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] radio loopback start (mux->radio, capture+replay+PA)\r\n" );
			}
			else if( iRet == -2 )
			{
				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] radio start ignored by audio priority (call/alarm active)\r\n" );
			}
			else
			{
				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] radio start fail\r\n" );
			}
		}
		else if( strcmp( cArg, "stop" ) == 0 )
		{
			audio_manage_stop( AUDIO_SRC_RADIO );
			snprintf( pcWriteBuffer, xWriteBufferLen,
				"\r\n[audio] radio loopback stop, input -> mic(default)\r\n" );
		}
		else
		{
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] usage: audio radio start|stop\r\n" );
		}
		return pdFALSE;
	}

	if( ( xSubLen == 5 ) && ( strncmp( pcSub, "chime", 5 ) == 0 ) )
	{
		/* 按键提示音混音通道测试:主源(音乐/收音)播放中触发,验证
		 * 叠加 + Ducking + 限幅;无主源时无输出(叠加层不建源) */
		int iRet = audio_mixer_tone_play( "audio/car_button_chime.wav", 1, 200 );

		snprintf( pcWriteBuffer, xWriteBufferLen,
			"\r\n[audio] chime %s (mix overlay; play music/radio first)\r\n",
			( iRet == 0 ) ? "requested" : "fail" );
		return pdFALSE;
	}

	if( ( xSubLen == 4 ) && ( strncmp( pcSub, "dump", 4 ) == 0 ) )
	{
		/* FM 失真排查: 双路抓盘 → /usb/am_dump_cap.wav(ES7243E 采集原始) +
		 * am_dump_pa.wav(投放功放, 混音后); audio dump stop 提前结束 */
		if( strcmp( cArg, "stop" ) == 0 )
		{
			hcn_audio_dump_stop();
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] dump stop requested\r\n" );
		}
		else
		{
			unsigned int sec = ( unsigned int ) atoi( cArg );

			hcn_audio_dump_start( sec );
			snprintf( pcWriteBuffer, xWriteBufferLen,
				"\r\n[audio] dump %us (0=default 10s), files: /usb/am_dump_{cap,pa}.wav\r\n",
				sec ? sec : 10u );
		}
		return pdFALSE;
	}

	#if defined(AUDIO_RECORD)	/* board.h: 上行采集能力(MIC 数字增益) */
	if( ( xSubLen == 7 ) && ( strncmp( pcSub, "micgain", 7 ) == 0 ) )
	{
		BaseType_t xValLen = 0;
		const char *pcVal = FreeRTOS_CLIGetParameter( pcCommandString, 2, &xValLen );

		if( ( pcVal == NULL ) || ( xValLen == 0 ) )
		{
			int q = audio_manage_mic_gain( -1 );

			snprintf( pcWriteBuffer, xWriteBufferLen,
				"\r\n[audio] micgain = %d.%02d (q15=%d)\r\n",
				( int )( q >> 15 ), ( int )( ( ( q & 0x7FFF ) * 100 ) >> 15 ), q );
		}
		else if( xValLen < 16 )
		{
			char cVal[ 16 ];
			double f;
			int q;

			memcpy( cVal, pcVal, ( size_t ) xValLen );
			cVal[ xValLen ] = '\0';
			f = strtod( cVal, NULL );	/* 支持 1.3 / 0x.. 形式由 strtod 决定,此处按十进制小数 */
			q = audio_manage_mic_gain( ( int )( f * 32768.0 + 0.5 ) );
			if( q < 0 )
			{
				snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] micgain out of range (0.1-4.0)\r\n" );
			}
			else
			{
				snprintf( pcWriteBuffer, xWriteBufferLen,
					"\r\n[audio] micgain = %d.%02d (q15=%d)\r\n",
					( int )( q >> 15 ), ( int )( ( ( q & 0x7FFF ) * 100 ) >> 15 ), q );
			}
		}
		else
		{
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] micgain arg too long\r\n" );
		}
		return pdFALSE;
	}
	#endif

	#if defined(AUDIO_RECORD)	/* board.h: 上行采集能力(mic/收音切换) */
	if( ( xSubLen == 3 ) && ( strncmp( pcSub, "src", 3 ) == 0 ) )
	{
		audio_format_t fmt;
		int src;

		if( strcmp( cArg, "mic" ) == 0 )
		{
			src = UPLINK_SRC_MIC;
			fmt.samplerate = 16000; fmt.channels = 1; fmt.samplebits = 16;
		}
		else if( strcmp( cArg, "radio" ) == 0 )
		{
			src = UPLINK_SRC_RADIO;
			fmt.samplerate = 44100; fmt.channels = 2; fmt.samplebits = 16;
		}
		else if( strcmp( cArg, "off" ) == 0 )
		{
			audio_manage_uplink_stop();
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] uplink stop, input -> mic(default)\r\n" );
			return pdFALSE;
		}
		else
		{
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] usage: audio src mic|radio|off\r\n" );
			return pdFALSE;
		}

		if( audio_manage_uplink_start( ( audio_uplink_src_e ) src, &fmt ) == 0 )
		{
			size_t xUsedLen;

			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] uplink start src=%s sr=%lu ch=%u\r\n",
				( src == UPLINK_SRC_MIC ) ? "mic" : "radio",
				( unsigned long ) fmt.samplerate, fmt.channels );
			if( src == UPLINK_SRC_RADIO )
			{
				xUsedLen = strlen( pcWriteBuffer );
				snprintf( pcWriteBuffer + xUsedLen, xWriteBufferLen - xUsedLen,
					"[audio] note: loopback to speaker needs AUDIO_SRC_RADIO started\r\n" );
			}
		}
		else
		{
			snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] uplink start fail (mux switch/settle timeout?)\r\n" );
		}
		return pdFALSE;
	}
	#endif /* AUDIO_RECORD */

	snprintf( pcWriteBuffer, xWriteBufferLen, "\r\n[audio] unknown subcmd\r\n" );
	return pdFALSE;
}

static const CLI_Command_Definition_t xAudioCommand =
{
	"audio",
	"\r\naudio:\r\n Set PA volume / switch uplink input source (debug)\r\n",
	prvAudioCommand,
	-1
};
#endif /* HCN_AUDIO_MANAGE_ENABLE */
/*-----------------------------------------------------------*/

void vRegisterSampleCLICommands( void )
{
	/* Register all the command line commands defined immediately above. */
	FreeRTOS_CLIRegisterCommand( &xTaskStats );	
#if defined( VIDEO_DECODER_TP9951A )
	FreeRTOS_CLIRegisterCommand( &xCarback );
#endif
	FreeRTOS_CLIRegisterCommand( &xThreeParameterEcho );
	FreeRTOS_CLIRegisterCommand( &xParameterEcho );
	
	#if( configGENERATE_RUN_TIME_STATS == 1 )
	{
		FreeRTOS_CLIRegisterCommand( &xRunTimeStats );
	}
	#endif
	
	#if( configINCLUDE_QUERY_HEAP_COMMAND == 1 )
	{
		FreeRTOS_CLIRegisterCommand( &xQueryHeap );
	}
	#endif

	#if( configINCLUDE_TRACE_RELATED_CLI_COMMANDS == 1 )
	{
		FreeRTOS_CLIRegisterCommand( &xStartStopTrace );
	}
	#endif
#ifdef WIFI_SUPPORT
    FreeRTOS_CLIRegisterCommand( &xStartWifi );
	FreeRTOS_CLIRegisterCommand( &xPingCmd );
	FreeRTOS_CLIRegisterCommand( &xStartBtCoLog);
	FreeRTOS_CLIRegisterCommand( &xStartIwprivCmd);
#endif
	FreeRTOS_CLIRegisterCommand( &xIperfCmd);
#ifdef HCN_AD82128_DEBUG_ENABLE
	FreeRTOS_CLIRegisterCommand( &xAd82128Command );
#endif
#if defined(AUDIO_CODEC_ADC_IC) && (AUDIO_CODEC_ADC_IC == AUDIO_CODEC_ADC_ES7243E)
	FreeRTOS_CLIRegisterCommand( &xEs7243eCommand );
#endif
#if defined(HCN_AUDIO_MANAGE_ENABLE)
	FreeRTOS_CLIRegisterCommand( &xAudioCommand );
#endif
#if ENABLE_BD_USB_DVR_FUNC
	FreeRTOS_CLIRegisterCommand( &xDVRCommand );
	FreeRTOS_CLIRegisterCommand( &xDVRStatusCommand );
	FreeRTOS_CLIRegisterCommand( &xDVRViewCommand );
	FreeRTOS_CLIRegisterCommand( &xDVRDisplayCommand );
	FreeRTOS_CLIRegisterCommand( &xDVRPreviewCommand );
	FreeRTOS_CLIRegisterCommand( &xDVRFpsCommand );
	FreeRTOS_CLIRegisterCommand( &xDVRFileListCommand );
#endif
	FreeRTOS_CLIRegisterCommand( &xSysLogCmd );
}
/*-----------------------------------------------------------*/

static BaseType_t prvTaskStatsCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
const char *const pcHeader = "     State   Priority  Stack    #\r\n************************************************\r\n";
BaseType_t xSpacePadding;

	/* Remove compile time warnings about unused parameters, and check the
	write buffer is not NULL.  NOTE - for simplicity, this example assumes the
	write buffer length is adequate, so does not check for buffer overflows. */
	( void ) pcCommandString;
	( void ) xWriteBufferLen;
	configASSERT( pcWriteBuffer );

	/* Generate a table of task stats. */
	strcpy( pcWriteBuffer, "Task" );
	pcWriteBuffer += strlen( pcWriteBuffer );

	/* Minus three for the null terminator and half the number of characters in
	"Task" so the column lines up with the centre of the heading. */
	configASSERT( configMAX_TASK_NAME_LEN > 3 );
	for( xSpacePadding = strlen( "Task" ); xSpacePadding < ( configMAX_TASK_NAME_LEN - 3 ); xSpacePadding++ )
	{
		/* Add a space to align columns after the task's name. */
		*pcWriteBuffer = ' ';
		pcWriteBuffer++;

		/* Ensure always terminated. */
		*pcWriteBuffer = 0x00;
	}
	strcpy( pcWriteBuffer, pcHeader );
	vTaskList( pcWriteBuffer + strlen( pcHeader ) );

	/* There is no more data to return after this single string, so return
	pdFALSE. */
	return pdFALSE;
}
/*-----------------------------------------------------------*/

#if( configINCLUDE_QUERY_HEAP_COMMAND == 1 )

	static BaseType_t prvQueryHeapCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
	{
		/* Remove compile time warnings about unused parameters, and check the
		write buffer is not NULL.  NOTE - for simplicity, this example assumes the
		write buffer length is adequate, so does not check for buffer overflows. */
		( void ) pcCommandString;
		( void ) xWriteBufferLen;
		configASSERT( pcWriteBuffer );

		sprintf( pcWriteBuffer, "Current free heap %d bytes, minimum ever free heap %d bytes\r\n", ( int ) xPortGetFreeHeapSize(), ( int ) xPortGetMinimumEverFreeHeapSize() );

		/* There is no more data to return after this single string, so return
		pdFALSE. */
		return pdFALSE;
	}

#endif /* configINCLUDE_QUERY_HEAP */
/*-----------------------------------------------------------*/

#if( configGENERATE_RUN_TIME_STATS == 1 )
	
	static BaseType_t prvRunTimeStatsCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
	{
	const char * const pcHeader = "  Abs Time      % Time\r\n****************************************\r\n";
	BaseType_t xSpacePadding;

		/* Remove compile time warnings about unused parameters, and check the
		write buffer is not NULL.  NOTE - for simplicity, this example assumes the
		write buffer length is adequate, so does not check for buffer overflows. */
		( void ) pcCommandString;
		( void ) xWriteBufferLen;
		configASSERT( pcWriteBuffer );

		/* Generate a table of task stats. */
		strcpy( pcWriteBuffer, "Task" );
		pcWriteBuffer += strlen( pcWriteBuffer );

		/* Pad the string "task" with however many bytes necessary to make it the
		length of a task name.  Minus three for the null terminator and half the
		number of characters in	"Task" so the column lines up with the centre of
		the heading. */
		for( xSpacePadding = strlen( "Task" ); xSpacePadding < ( configMAX_TASK_NAME_LEN - 3 ); xSpacePadding++ )
		{
			/* Add a space to align columns after the task's name. */
			*pcWriteBuffer = ' ';
			pcWriteBuffer++;

			/* Ensure always terminated. */
			*pcWriteBuffer = 0x00;
		}

		strcpy( pcWriteBuffer, pcHeader );
		vTaskGetRunTimeStats( pcWriteBuffer + strlen( pcHeader ) );

		/* There is no more data to return after this single string, so return
		pdFALSE. */
		return pdFALSE;
	}
	
#endif /* configGENERATE_RUN_TIME_STATS */
/*-----------------------------------------------------------*/

static BaseType_t prvThreeParameterEchoCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
const char *pcParameter;
BaseType_t xParameterStringLength, xReturn;
static UBaseType_t uxParameterNumber = 0;

	/* Remove compile time warnings about unused parameters, and check the
	write buffer is not NULL.  NOTE - for simplicity, this example assumes the
	write buffer length is adequate, so does not check for buffer overflows. */
	( void ) pcCommandString;
	( void ) xWriteBufferLen;
	configASSERT( pcWriteBuffer );

	if( uxParameterNumber == 0 )
	{
		/* The first time the function is called after the command has been
		entered just a header string is returned. */
		sprintf( pcWriteBuffer, "The three parameters were:\r\n" );

		/* Next time the function is called the first parameter will be echoed
		back. */
		uxParameterNumber = 1U;

		/* There is more data to be returned as no parameters have been echoed
		back yet. */
		xReturn = pdPASS;
	}
	else
	{
		/* Obtain the parameter string. */
		pcParameter = FreeRTOS_CLIGetParameter
						(
							pcCommandString,		/* The command string itself. */
							uxParameterNumber,		/* Return the next parameter. */
							&xParameterStringLength	/* Store the parameter string length. */
						);

		/* Sanity check something was returned. */
		configASSERT( pcParameter );

		/* Return the parameter string. */
		memset( pcWriteBuffer, 0x00, xWriteBufferLen );
		sprintf( pcWriteBuffer, "%d: ", ( int ) uxParameterNumber );
		strncat( pcWriteBuffer, pcParameter, ( size_t ) xParameterStringLength );
		strncat( pcWriteBuffer, "\r\n", strlen( "\r\n" ) );

		/* If this is the last of the three parameters then there are no more
		strings to return after this one. */
		if( uxParameterNumber == 3U )
		{
			/* If this is the last of the three parameters then there are no more
			strings to return after this one. */
			xReturn = pdFALSE;
			uxParameterNumber = 0;
		}
		else
		{
			/* There are more parameters to return after this one. */
			xReturn = pdTRUE;
			uxParameterNumber++;
		}
	}

	return xReturn;
}
/*-----------------------------------------------------------*/

static BaseType_t prvParameterEchoCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
const char *pcParameter;
BaseType_t xParameterStringLength, xReturn;
static UBaseType_t uxParameterNumber = 0;

	/* Remove compile time warnings about unused parameters, and check the
	write buffer is not NULL.  NOTE - for simplicity, this example assumes the
	write buffer length is adequate, so does not check for buffer overflows. */
	( void ) pcCommandString;
	( void ) xWriteBufferLen;
	configASSERT( pcWriteBuffer );

	if( uxParameterNumber == 0 )
	{
		/* The first time the function is called after the command has been
		entered just a header string is returned. */
		sprintf( pcWriteBuffer, "The parameters were:\r\n" );

		/* Next time the function is called the first parameter will be echoed
		back. */
		uxParameterNumber = 1U;

		/* There is more data to be returned as no parameters have been echoed
		back yet. */
		xReturn = pdPASS;
	}
	else
	{
		/* Obtain the parameter string. */
		pcParameter = FreeRTOS_CLIGetParameter
						(
							pcCommandString,		/* The command string itself. */
							uxParameterNumber,		/* Return the next parameter. */
							&xParameterStringLength	/* Store the parameter string length. */
						);

		if( pcParameter != NULL )
		{
			/* Return the parameter string. */
			memset( pcWriteBuffer, 0x00, xWriteBufferLen );
			sprintf( pcWriteBuffer, "%d: ", ( int ) uxParameterNumber );
			strncat( pcWriteBuffer, ( char * ) pcParameter, ( size_t ) xParameterStringLength );
			strncat( pcWriteBuffer, "\r\n", strlen( "\r\n" ) );

			/* There might be more parameters to return after this one. */
			xReturn = pdTRUE;
			uxParameterNumber++;
		}
		else
		{
			/* No more parameters were found.  Make sure the write buffer does
			not contain a valid string. */
			pcWriteBuffer[ 0 ] = 0x00;

			/* No more data to return. */
			xReturn = pdFALSE;

			/* Start over the next time this command is executed. */
			uxParameterNumber = 0;
		}
	}

	return xReturn;
}
/*-----------------------------------------------------------*/

#if configINCLUDE_TRACE_RELATED_CLI_COMMANDS == 1

	static BaseType_t prvStartStopTraceCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
	{
	const char *pcParameter;
	BaseType_t lParameterStringLength;

		/* Remove compile time warnings about unused parameters, and check the
		write buffer is not NULL.  NOTE - for simplicity, this example assumes the
		write buffer length is adequate, so does not check for buffer overflows. */
		( void ) pcCommandString;
		( void ) xWriteBufferLen;
		configASSERT( pcWriteBuffer );

		/* Obtain the parameter string. */
		pcParameter = FreeRTOS_CLIGetParameter
						(
							pcCommandString,		/* The command string itself. */
							1,						/* Return the first parameter. */
							&lParameterStringLength	/* Store the parameter string length. */
						);

		/* Sanity check something was returned. */
		configASSERT( pcParameter );

		/* There are only two valid parameter values. */
		if( strncmp( pcParameter, "start", strlen( "start" ) ) == 0 )
		{
			/* Start or restart the trace. */
			vTraceStop();
			vTraceClear();
			vTraceStart();

			sprintf( pcWriteBuffer, "Trace recording (re)started.\r\n" );
		}
		else if( strncmp( pcParameter, "stop", strlen( "stop" ) ) == 0 )
		{
			/* End the trace, if one is running. */
			vTraceStop();
			sprintf( pcWriteBuffer, "Stopping trace recording.\r\n" );
		}
		else
		{
			sprintf( pcWriteBuffer, "Valid parameters are 'start' and 'stop'.\r\n" );
		}

		/* There is no more data to return after this single string, so return
		pdFALSE. */
		return pdFALSE;
	}

#endif /* configINCLUDE_TRACE_RELATED_CLI_COMMANDS */

#ifdef WIFI_SUPPORT
#include "iot_wifi.h"
static BaseType_t prvParameterStartWifiCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    const char *pcParameter;
    BaseType_t lParameterStringLength;

    /* Remove compile time warnings about unused parameters, and check the
    write buffer is not NULL.  NOTE - for simplicity, this example assumes the
    write buffer length is adequate, so does not check for buffer overflows. */
    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    /* Obtain the parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter
    				(
    				pcCommandString,		/* The command string itself. */
    				1,						/* Return the first parameter. */
    				&lParameterStringLength	/* Store the parameter string length. */
    				);

    /* Sanity check something was returned. */
    configASSERT( pcParameter );

	/* There are only two valid parameter values. */
    if( strncmp( pcParameter, "ap", strlen( "ap" ) ) == 0 )
    {
        printf("\r\nstart ap\r\n");
        start_ap(36, "ap63011", "88888888", 1);
    }
    else if( strncmp( pcParameter, "sta", strlen( "sta" ) ) == 0 )
    {
        int pssid_len = 0, ppwd_len = 0;
		char ssid[64] = {0}, passwd[64] = {0};
		const char *pssid = FreeRTOS_CLIGetParameter
    				(
    				pcCommandString,
    				2,
    				(BaseType_t *)&pssid_len
    				);
		memcpy(ssid, pssid, pssid_len);
		const char *ppwd = FreeRTOS_CLIGetParameter
    				(
    				pcCommandString,
    				3,
    				(BaseType_t *)&ppwd_len
    				);
		memcpy(passwd, ppwd, ppwd_len);
		//printf("\r\nssid:[%s] len:%d passwd:[%s] ppwd_len:%d\r\n", pssid, pssid_len, ppwd, ppwd_len);
        start_sta(ssid, passwd, 1);
    }
    else
    {
        printf("\r\ninvalid parameters\r\n");
    }

    /* There is no more data to return after this single string, so return
    pdFALSE. */
    return pdFALSE;
}

static BaseType_t prvParameterPingCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    const char *pcParameter;
    BaseType_t lParameterStringLength;

    /* Remove compile time warnings about unused parameters, and check the
    write buffer is not NULL.  NOTE - for simplicity, this example assumes the
    write buffer length is adequate, so does not check for buffer overflows. */
    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    /* Obtain the parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter
    				(
    				pcCommandString,		/* The command string itself. */
    				1,						/* Return the first parameter. */
    				&lParameterStringLength	/* Store the parameter string length. */
    				);

    /* Sanity check something was returned. */
    configASSERT( pcParameter );

    start_ping(pcParameter);

    /* There is no more data to return after this single string, so return
    pdFALSE. */
    return pdFALSE;
}

static BaseType_t prvParameterStartBtcoLogCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    //const char *pcParameter;
    //BaseType_t lParameterStringLength;

    /* Remove compile time warnings about unused parameters, and check the
    write buffer is not NULL.  NOTE - for simplicity, this example assumes the
    write buffer length is adequate, so does not check for buffer overflows. */
    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );
#if 0
    /* Obtain the parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter
    				(
    				pcCommandString,		/* The command string itself. */
    				1,						/* Return the first parameter. */
    				&lParameterStringLength	/* Store the parameter string length. */
    				);

    /* Sanity check something was returned. */
    configASSERT( pcParameter );
#endif
    enable_btco_log();

    /* There is no more data to return after this single string, so return
    pdFALSE. */
    return pdFALSE;
}

void cmd_test(const char* temp_uart_buf);//for wifi iwpriv2a��?
static BaseType_t prvParameterStartIwprivCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    //const char *pcParameter;
    //BaseType_t lParameterStringLength;

    /* Remove compile time warnings about unused parameters, and check the
    write buffer is not NULL.  NOTE - for simplicity, this example assumes the
    write buffer length is adequate, so does not check for buffer overflows. */
    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );
#if 0
    /* Obtain the parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter
    				(
    				pcCommandString,		/* The command string itself. */
    				2,						/* Return the first parameter. */
    				&lParameterStringLength	/* Store the parameter string length. */
    				);

    /* Sanity check something was returned. */
    configASSERT( pcParameter );
#endif
	cmd_test(pcCommandString);

	sprintf( pcWriteBuffer, "\r\n %s started.\r\n" , pcCommandString);
    /* There is no more data to return after this single string, so return
    pdFALSE. */
    return pdFALSE;
}
#endif

#if !USE_LWIP
void start_iperf_client(const char* ip, int port);
#else
#include "ethernet.h"
#include "tcpip.h"
#include "lwip/apps/lwiperf.h"

static void* iperf_client_handle = NULL;

#define lwip_addr_converter( ucOctet0, ucOctet1, ucOctet2, ucOctet3 ) \
    ( ( ( ( uint32_t ) ( ucOctet3 ) ) << 24UL ) |                                  \
      ( ( ( uint32_t ) ( ucOctet2 ) ) << 16UL ) |                                  \
      ( ( ( uint32_t ) ( ucOctet1 ) ) << 8UL ) |                                   \
      ( ( uint32_t ) ( ucOctet0 ) ) )
static void lwiperf_client_report_cb_impl(void *arg, enum lwiperf_report_type report_type,
  const ip_addr_t* local_addr, u16_t local_port, const ip_addr_t* remote_addr, u16_t remote_port,
  u32_t bytes_transferred, u32_t ms_duration, u32_t bandwidth_kbitpsec)
{
	printf("lwiperf_report_cb_impl bytes:%d %d ms \r\n", bytes_transferred, ms_duration);
}
static void start_iperf_client(const char* ip, short port)
{
	ip_addr_t  remote_addr;
	char addr_buf[4] = {0};

	sscanf(ip, "%d.%d.%d.%d", (int*)&addr_buf[0], (int*)&addr_buf[1], (int*)&addr_buf[2], (int*)&addr_buf[3]);

	remote_addr.addr = lwip_addr_converter(addr_buf[0], addr_buf[1], addr_buf[2], addr_buf[3]);
	iperf_client_handle = lwiperf_start_tcp_client(&remote_addr, (u16_t)port, LWIPERF_CLIENT, lwiperf_client_report_cb_impl, NULL);
}
#endif
static BaseType_t prvParameterIperfCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    const char *pcParameter;
    BaseType_t lParameterStringLength;

    /* Remove compile time warnings about unused parameters, and check the
    write buffer is not NULL.  NOTE - for simplicity, this example assumes the
    write buffer length is adequate, so does not check for buffer overflows. */
    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    /* Obtain the parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter
    				(
    				pcCommandString,		/* The command string itself. */
    				1,						/* Return the first parameter. */
    				&lParameterStringLength	/* Store the parameter string length. */
    				);

    /* Sanity check something was returned. */
    //configASSERT( pcParameter );

	if( strncmp( pcParameter, "client", strlen( "client" ) ) == 0 )
    {
        printf("\r\n iperf client test start \r\n");
		int addr_str_len = 0, port_str_len = 0;
		char addr_str[64] = {0}, port_str[64] = {0};
		int port = 0;
		const char *paddr_str = FreeRTOS_CLIGetParameter
    				(
    				pcCommandString,
    				2,
    				(BaseType_t *)&addr_str_len
    				);
		memcpy(addr_str, paddr_str, addr_str_len);
		const char *pport_str = FreeRTOS_CLIGetParameter
    				(
    				pcCommandString,
    				3,
    				(BaseType_t *)&port_str_len
    				);
		memcpy(port_str, pport_str, port_str_len);
		port = atoi(port_str);
		printf("\r\n addr:[%s] len:%d port str:[%s] port len:%d port:%d\r\n", addr_str, addr_str_len, port_str, port_str_len, port);

		start_iperf_client(addr_str, port);
        
        printf("\r\n iperf client test end\r\n");
    }
	else if( strncmp( pcParameter, "stop", strlen( "stop" ) ) == 0 )
    {
    	#if USE_LWIP
		if (iperf_client_handle)
			lwiperf_abort(iperf_client_handle);
		#endif
	}
    else
    {
        printf("\r\ninvalid parameters\r\n");
    }
    /* There is no more data to return after this single string, so return
    pdFALSE. */
    return pdFALSE;
}

static BaseType_t prvParameterSysLogCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    const char *pcParameter;
    BaseType_t lParameterStringLength;

    /* Remove compile time warnings about unused parameters, and check the
    write buffer is not NULL.  NOTE - for simplicity, this example assumes the
    write buffer length is adequate, so does not check for buffer overflows. */
    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    /* Obtain the parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter
    				(
    				pcCommandString,		/* The command string itself. */
    				1,						/* Return the first parameter. */
    				&lParameterStringLength	/* Store the parameter string length. */
    				);


    /* Sanity check something was returned. */
    configASSERT( pcParameter );
	pcWriteBuffer[ 0 ] = 0x00;  //clear out buffer
	/* There are only two valid parameter values. */

	extern void set_system_log(uint8_t status);

	if (strncmp(pcParameter, "0", strlen("0")) == 0)
	{
		printf("\r\ncmd system log close\r\n");
		set_system_log(0);
	}
	else if (strncmp(pcParameter, "1", strlen("1")) == 0)
	{
		set_system_log(1);
		printf("\r\ncmd system log open\r\n");
	}
    else 	 
    {
		printf("Invalid cmd:%s\n", pcCommandString);
    }

    /* There is no more data to return after this single string, so return
    pdFALSE. */
    return pdFALSE;
}

#if ENABLE_BD_USB_DVR_FUNC
/* External DVR API functions from main_awtk.c */
extern void dvr_api_get_id(void);
extern void dvr_api_rec_start(void);
extern void dvr_api_rec_stop(void);
extern void dvr_api_snap(void);
extern void dvr_api_sos(void);
extern void dvr_api_get_list(uint8_t mode);
extern void dvr_api_pb_start(uint8_t mode, uint16_t index);
extern void dvr_api_pb_pause(void);
extern void dvr_api_pb_stop(void);
extern void dvr_api_pb_ff(void);
extern void dvr_api_pb_fb(void);
extern void dvr_api_get_status(void);
extern void dvr_api_del_file(uint8_t mode, uint16_t index);
extern void dvr_api_view_switch(uint8_t mode);
extern uint8_t dvr_get_sd_status(void);
extern uint8_t dvr_get_rec_status(void);
extern uint8_t dvr_get_lock_status(void);
extern uint8_t dvr_get_mic_status(void);
extern uint8_t dvr_get_sd_error_status(void);
extern uint8_t dvr_get_sd_full_status(void);
extern uint16_t dvr_get_video_list_count(void);
extern uint16_t dvr_get_photo_list_count(void);
extern uint8_t dvr_get_view_mode(void);
extern int dvr_api_check_exists(void);
extern int dvr_api_is_running(void);
extern void dvr_api_set_display_window(int32_t x, int32_t y, int32_t width, int32_t height);
extern void dvr_api_get_display_window(int32_t *x, int32_t *y, int32_t *width, int32_t *height);
extern void dvr_api_set_preview_enable(uint8_t enable);
extern uint8_t dvr_api_get_preview_enable(void);
extern void dvr_api_set_fps_print(uint8_t enable);
extern uint8_t dvr_api_get_fps_print(void);
extern void    dvr_api_get_tf_capacity_query(void);
extern uint8_t dvr_api_get_tf_capacity(uint32_t *total_bytes, uint32_t *free_bytes);
extern uint8_t dvr_api_get_version(char *buf, uint32_t buf_len);
#define DVR_NAME_MAX  16
extern uint16_t dvr_api_get_video_list_f(char *out, uint16_t max_entries);
extern uint16_t dvr_api_get_video_list_r(char *out, uint16_t max_entries);
extern uint16_t dvr_api_get_photo_list_f(char *out, uint16_t max_entries);
extern uint16_t dvr_api_get_photo_list_r(char *out, uint16_t max_entries);
extern uint16_t dvr_api_get_video_list_f_count(void);
extern uint16_t dvr_api_get_video_list_r_count(void);
extern uint16_t dvr_api_get_photo_list_f_count(void);
extern uint16_t dvr_api_get_photo_list_r_count(void);

/*
 * Implements the "dvr" command line command.
 */
static BaseType_t prvDVRCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    const char *pcParameter;
    BaseType_t xParameterStringLength;

    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    /* Obtain the first parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter(
        pcCommandString,
        1,
        &xParameterStringLength );

    if( pcParameter != NULL )
    {
        if( strncmp( pcParameter, "getid", strlen( "getid" ) ) == 0 )
        {
            /* Issue the query. The reply is parsed asynchronously in dvr_usb_task.
             * Print the last cached version string if any. */
            char ver_buf[40];
            uint8_t ok = dvr_api_get_version(ver_buf, sizeof(ver_buf));
            dvr_api_get_id();
            sprintf( pcWriteBuffer,
                     "DVR: Get ID command sent (cached version: \"%s\", %s)\r\n",
                     ok ? ver_buf : "",
                     ok ? "valid" : "no-response-yet");
        }
        else if( strncmp( pcParameter, "recstart", strlen( "recstart" ) ) == 0 )
        {
            dvr_api_rec_start();
            sprintf( pcWriteBuffer, "DVR: Record start command sent\r\n" );
        }
        else if( strncmp( pcParameter, "recstop", strlen( "recstop" ) ) == 0 )
        {
            dvr_api_rec_stop();
            sprintf( pcWriteBuffer, "DVR: Record stop command sent\r\n" );
        }
        else if( strncmp( pcParameter, "snap", strlen( "snap" ) ) == 0 )
        {
            dvr_api_snap();
            sprintf( pcWriteBuffer, "DVR: Snap command sent\r\n" );
        }
        else if( strncmp( pcParameter, "sos", strlen( "sos" ) ) == 0 )
        {
            dvr_api_sos();
            sprintf( pcWriteBuffer, "DVR: SOS/Emergency lock command sent\r\n" );
        }
        else if( strncmp( pcParameter, "getlist", strlen( "getlist" ) ) == 0 )
        {
            /* Get second parameter: mode (0=video, 1=photo) */
            const char *pcModeParam = FreeRTOS_CLIGetParameter( pcCommandString, 2, &xParameterStringLength );
            uint8_t mode = 0;
            if( pcModeParam != NULL && xParameterStringLength > 0 )
            {
                mode = (uint8_t)atoi( pcModeParam );
            }
            dvr_api_get_list( mode );
            sprintf( pcWriteBuffer, "DVR: Get file list command sent (mode=%s)\r\n", mode ? "photo" : "video" );
        }
        else if( strncmp( pcParameter, "pbstart", strlen( "pbstart" ) ) == 0 )
        {
            /* Get second parameter: mode, third parameter: index */
            const char *pcModeParam = FreeRTOS_CLIGetParameter( pcCommandString, 2, &xParameterStringLength );
            const char *pcIdxParam = FreeRTOS_CLIGetParameter( pcCommandString, 3, &xParameterStringLength );
            uint8_t mode = 0;
            uint16_t index = 0;
            if( pcModeParam != NULL && xParameterStringLength > 0 )
            {
                mode = (uint8_t)atoi( pcModeParam );
            }
            if( pcIdxParam != NULL && xParameterStringLength > 0 )
            {
                index = (uint16_t)atoi( pcIdxParam );
            }
            dvr_api_pb_start( mode, index );
            sprintf( pcWriteBuffer, "DVR: Playback start command sent (mode=%s, index=%d)\r\n",
                     mode ? "photo" : "video", index );
        }
        else if( strncmp( pcParameter, "pbpause", strlen( "pbpause" ) ) == 0 )
        {
            dvr_api_pb_pause();
            sprintf( pcWriteBuffer, "DVR: Playback pause command sent\r\n" );
        }
        else if( strncmp( pcParameter, "pbstop", strlen( "pbstop" ) ) == 0 )
        {
            dvr_api_pb_stop();
            sprintf( pcWriteBuffer, "DVR: Playback stop command sent\r\n" );
        }
        else if( strncmp( pcParameter, "pbff", strlen( "pbff" ) ) == 0 )
        {
            dvr_api_pb_ff();
            sprintf( pcWriteBuffer, "DVR: Playback fast-forward command sent\r\n" );
        }
        else if( strncmp( pcParameter, "pbfb", strlen( "pbfb" ) ) == 0 )
        {
            dvr_api_pb_fb();
            sprintf( pcWriteBuffer, "DVR: Playback fast-backward command sent\r\n" );
        }
        else if( strncmp( pcParameter, "getsts", strlen( "getsts" ) ) == 0 )
        {
            dvr_api_get_status();
            sprintf( pcWriteBuffer, "DVR: Get status command sent\r\n" );
        }
        else if( strncmp( pcParameter, "delfile", strlen( "delfile" ) ) == 0 )
        {
            /* Get second parameter: mode, third parameter: index */
            const char *pcModeParam = FreeRTOS_CLIGetParameter( pcCommandString, 2, &xParameterStringLength );
            const char *pcIdxParam = FreeRTOS_CLIGetParameter( pcCommandString, 3, &xParameterStringLength );
            uint8_t mode = 0;
            uint16_t index = 0;
            if( pcModeParam != NULL && xParameterStringLength > 0 )
            {
                mode = (uint8_t)atoi( pcModeParam );
            }
            if( pcIdxParam != NULL && xParameterStringLength > 0 )
            {
                index = (uint16_t)atoi( pcIdxParam );
            }
            else
            {
                sprintf( pcWriteBuffer, "DVR: Usage: dvr delfile <mode> <index> (mode: 0=F video, 1=R video, 2=F photo, 3=R photo)\r\n" );
                return pdFALSE;
            }
            dvr_api_del_file( mode, index );
            sprintf( pcWriteBuffer, "DVR: Delete file command sent (mode=%s, index=%d)\r\n",
                     mode == 0 ? "F video" : (mode == 1 ? "R video" : (mode == 2 ? "F photo" : "R photo")), index );
        }
        else if( strncmp( pcParameter, "gettf", strlen( "gettf" ) ) == 0 )
        {
            /* Issue the query. The reply is parsed asynchronously in dvr_usb_task. */
            uint32_t total = 0, free_bytes = 0;
            uint8_t  ok = dvr_api_get_tf_capacity(&total, &free_bytes);
            dvr_api_get_tf_capacity_query();
            sprintf( pcWriteBuffer,
                     "DVR: Get TF capacity command sent (cached: total=%u, free=%u, %s)\r\n",
                     total, free_bytes, ok ? "valid" : "no-response-yet");
        }
        else
        {
            sprintf( pcWriteBuffer, "DVR: Unknown command. Use: getid|recstart|recstop|snap|sos|getlist|delfile|pbstart|pbpause|pbstop|pbff|pbfb|getsts|gettf\r\n" );
        }
    }
    else
    {
        sprintf( pcWriteBuffer, "DVR: Usage: dvr [getid|recstart|recstop|snap|sos|getlist|delfile|pbstart|pbpause|pbstop|pbff|pbfb|getsts|gettf]\r\n" );
    }

    return pdFALSE;
}

/*
 * Implements the "dvrstatus" command line command.
 */
static BaseType_t prvDVRStatusCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    if( !dvr_api_check_exists() )
    {
        sprintf( pcWriteBuffer, "DVR: elene file not found (USB DVR not connected)\r\n" );
    }
    else if( !dvr_api_is_running() )
    {
        sprintf( pcWriteBuffer, "DVR: Task not running\r\n" );
    }
    else
    {
        uint8_t sd = dvr_get_sd_status();
        uint8_t rec = dvr_get_rec_status();
        uint8_t lock = dvr_get_lock_status();
        uint8_t mic = dvr_get_mic_status();
        uint8_t err = dvr_get_sd_error_status();
        uint8_t full = dvr_get_sd_full_status();
        uint16_t video_cnt = dvr_get_video_list_count();
        uint16_t photo_cnt = dvr_get_photo_list_count();
        uint8_t view = dvr_get_view_mode();

        sprintf( pcWriteBuffer,
                 "DVR Status:\r\n"
                 "  SD Card: %s\r\n"
                 "  Recording: %s\r\n"
                 "  File Locked: %s\r\n"
                 "  MIC: %s\r\n"
                 "  SD Error: %s\r\n"
                 "  SD Full: %s\r\n"
                 "  Video Files: %d\r\n"
                 "  Photo Files: %d\r\n"
                 "  View Mode: %d\r\n",
                 sd ? "Present" : "Not Present",
                 rec ? "Yes" : "No",
                 lock ? "Yes" : "No",
                 mic ? "On" : "Off",
                 err ? "Yes" : "No",
                 full ? "Yes" : "No",
                 video_cnt,
                 photo_cnt,
                 view );
    }

    return pdFALSE;
}

/*
 * Implements the "dvrview" command line command.
 */
static BaseType_t prvDVRViewCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    const char *pcParameter;
    BaseType_t xParameterStringLength;

    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    /* Obtain the first parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter(
        pcCommandString,
        1,
        &xParameterStringLength );

    if( pcParameter != NULL )
    {
        uint8_t mode = (uint8_t)atoi( pcParameter );
        if( mode > 4 )
        {
            mode = 0;
        }
        dvr_api_view_switch( mode );
        sprintf( pcWriteBuffer, "DVR: View switch command sent (mode=%d: %s)\r\n",
                 mode,
                 mode == 0 ? "front" : (mode == 1 ? "rear" : (mode == 2 ? "f+r" : (mode == 3 ? "r+f" : "hzh"))) );
    }
    else
    {
        sprintf( pcWriteBuffer, "DVR: Usage: dvrview [0|1|2|3|4] (0=front, 1=rear, 2=f+r, 3=r+f, 4=hzh)\r\n" );
    }

    return pdFALSE;
}

/*
 * Implements the "dvrdsp" command line command.
 * Usage: dvrdsp [x] [y] [w] [h] - Set display window position and size
 *        dvrdsp -1 - Get current display window settings
 */
static BaseType_t prvDVRDisplayCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    const char *pcParameter;
    BaseType_t xParameterStringLength;
    int32_t x, y, w, h;

    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    /* Obtain the first parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter(
        pcCommandString,
        1,
        &xParameterStringLength );

    if( pcParameter != NULL )
    {
        /* Check if it's a get status request (-1) */
        if( strncmp( pcParameter, "-1", strlen( "-1" ) ) == 0 )
        {
            dvr_api_get_display_window( &x, &y, &w, &h );
            sprintf( pcWriteBuffer, "DVR Display Window: x=%d y=%d w=%d h=%d\r\n", x, y, w, h );
        }
        else
        {
            /* Get x parameter */
            x = atoi( pcParameter );

            /* Get y parameter */
            pcParameter = FreeRTOS_CLIGetParameter( pcCommandString, 2, &xParameterStringLength );
            if( pcParameter == NULL )
            {
                sprintf( pcWriteBuffer, "DVR: Usage: dvrdsp [x] [y] [w] [h] or dvrdsp -1 to get current settings\r\n" );
                return pdFALSE;
            }
            y = atoi( pcParameter );

            /* Get w parameter */
            pcParameter = FreeRTOS_CLIGetParameter( pcCommandString, 3, &xParameterStringLength );
            if( pcParameter == NULL )
            {
                sprintf( pcWriteBuffer, "DVR: Usage: dvrdsp [x] [y] [w] [h] or dvrdsp -1 to get current settings\r\n" );
                return pdFALSE;
            }
            w = atoi( pcParameter );

            /* Get h parameter */
            pcParameter = FreeRTOS_CLIGetParameter( pcCommandString, 4, &xParameterStringLength );
            if( pcParameter == NULL )
            {
                sprintf( pcWriteBuffer, "DVR: Usage: dvrdsp [x] [y] [w] [h] or dvrdsp -1 to get current settings\r\n" );
                return pdFALSE;
            }
            h = atoi( pcParameter );

            /* Set display window */
            dvr_api_set_display_window( x, y, w, h );
            sprintf( pcWriteBuffer, "DVR: Display window set to x=%d y=%d w=%d h=%d\r\n", x, y, w, h );
        }
    }
    else
    {
        sprintf( pcWriteBuffer, "DVR: Usage: dvrdsp [x] [y] [w] [h] or dvrdsp -1 to get current settings\r\n" );
    }

    return pdFALSE;
}

/*
 * Implements the "dvrpreview" command line command.
 * Usage: dvrpreview [0|1] - 0=disable preview (skip jpeg decode), 1=enable preview
 *        dvrpreview -1 - Get current preview status
 */
static BaseType_t prvDVRPreviewCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    const char *pcParameter;
    BaseType_t xParameterStringLength;

    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    /* Obtain the first parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter(
        pcCommandString,
        1,
        &xParameterStringLength );

    if( pcParameter != NULL )
    {
        /* Check if it's a get status request (-1) */
        if( strncmp( pcParameter, "-1", strlen( "-1" ) ) == 0 )
        {
            uint8_t enable = dvr_api_get_preview_enable();
            sprintf( pcWriteBuffer, "DVR Preview: %s (dvr_preview_enable=%d)\r\n",
                     enable ? "Enabled" : "Disabled", enable );
        }
        else
        {
            uint8_t enable = (uint8_t)atoi( pcParameter );
            dvr_api_set_preview_enable( enable ? 1 : 0 );
            sprintf( pcWriteBuffer, "DVR Preview: %s\r\n", enable ? "Enabled" : "Disabled" );
        }
    }
    else
    {
        sprintf( pcWriteBuffer, "DVR: Usage: dvrpreview [0|1] or dvrpreview -1 to get status\r\n" );
    }

    return pdFALSE;
}

/*
 * Implements the "dvrfps" command line command.
 * Usage: dvrfps [0|1]   - 0=disable the per-second `DVR: [FPS:xx]` log, 1=enable
 *        dvrfps -1      - query current state
 * Default state is ON.
 */
static BaseType_t prvDVRFpsCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    const char *pcParameter;
    BaseType_t xParameterStringLength;

    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    /* Obtain the first parameter string. */
    pcParameter = FreeRTOS_CLIGetParameter(
        pcCommandString,
        1,
        &xParameterStringLength );

    if( pcParameter != NULL )
    {
        /* Query: dvrfps -1 */
        if( strncmp( pcParameter, "-1", strlen( "-1" ) ) == 0 )
        {
            uint8_t enable = dvr_api_get_fps_print();
            sprintf( pcWriteBuffer, "DVR FPS print: %s (dvr_fps_print_enable=%d)\r\n",
                     enable ? "ON" : "OFF", enable );
        }
        else
        {
            uint8_t enable = (uint8_t)atoi( pcParameter );
            dvr_api_set_fps_print( enable ? 1 : 0 );
            sprintf( pcWriteBuffer, "DVR FPS print: %s\r\n", enable ? "ON" : "OFF" );
        }
    }
    else
    {
        sprintf( pcWriteBuffer, "DVR: Usage: dvrfps [0|1] or dvrfps -1 to get status (default ON)\r\n" );
    }

    return pdFALSE;
}

/*
 * Implements the "dvrfilelist" command line command.
 *
 * Streams the cached DVR file names back to the CLI in chunks using
 * the standard FreeRTOS+CLI continuation pattern (return pdPASS to be
 * called again with the next chunk, pdFALSE when done).
 *
 * State machine over re-invocations:
 *   state 0..1 : front-camera video     (header + entries)
 *   state 2..3 : rear-camera  video     (header + entries)
 *   state 4..5 : front-camera photo     (header + entries)
 *   state 6..7 : rear-camera  photo     (header + entries)
 */
typedef enum
{
    DVRFL_S_FV_HEAD = 0,
    DVRFL_S_FV_ENTRIES,
    DVRFL_S_RV_HEAD,
    DVRFL_S_RV_ENTRIES,
    DVRFL_S_FP_HEAD,
    DVRFL_S_FP_ENTRIES,
    DVRFL_S_RP_HEAD,
    DVRFL_S_RP_ENTRIES,
    DVRFL_S_DONE
} dvrfl_state_t;

static BaseType_t prvDVRFileListCommand( char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString )
{
    static dvrfl_state_t state = DVRFL_S_DONE;
    static uint16_t idx = 0;
    static char names_buf[30 * DVR_NAME_MAX];   /* longest bucket: photos (30) */
    static uint16_t count = 0;

    ( void ) pcCommandString;
    ( void ) xWriteBufferLen;
    configASSERT( pcWriteBuffer );

    /* First call after the user typed `dvrfilelist`: start streaming. */
    if( state == DVRFL_S_DONE )
    {
        state = DVRFL_S_FV_HEAD;
        idx   = 0;
    }

    switch( state )
    {
        case DVRFL_S_FV_HEAD:
            count = dvr_api_get_video_list_f( names_buf, 30 );
            sprintf( pcWriteBuffer, "--- Front Video (%u) ---\r\n", (unsigned)count );
            state = DVRFL_S_FV_ENTRIES;
            idx = 0;
            return pdPASS;

        case DVRFL_S_FV_ENTRIES:
            if( idx < count )
            {
                sprintf( pcWriteBuffer, "  %s\r\n", (char *)( names_buf + (size_t)idx * DVR_NAME_MAX ) );
                idx++;
                return pdPASS;
            }
            state = DVRFL_S_RV_HEAD;
            return pdPASS;

        case DVRFL_S_RV_HEAD:
            count = dvr_api_get_video_list_r( names_buf, 30 );
            sprintf( pcWriteBuffer, "--- Rear  Video (%u) ---\r\n", (unsigned)count );
            state = DVRFL_S_RV_ENTRIES;
            idx = 0;
            return pdPASS;

        case DVRFL_S_RV_ENTRIES:
            if( idx < count )
            {
                sprintf( pcWriteBuffer, "  %s\r\n", (char *)( names_buf + (size_t)idx * DVR_NAME_MAX ) );
                idx++;
                return pdPASS;
            }
            state = DVRFL_S_FP_HEAD;
            return pdPASS;

        case DVRFL_S_FP_HEAD:
            count = dvr_api_get_photo_list_f( names_buf, 30 );
            sprintf( pcWriteBuffer, "--- Front Photo (%u) ---\r\n", (unsigned)count );
            state = DVRFL_S_FP_ENTRIES;
            idx = 0;
            return pdPASS;

        case DVRFL_S_FP_ENTRIES:
            if( idx < count )
            {
                sprintf( pcWriteBuffer, "  %s\r\n", (char *)( names_buf + (size_t)idx * DVR_NAME_MAX ) );
                idx++;
                return pdPASS;
            }
            state = DVRFL_S_RP_HEAD;
            return pdPASS;

        case DVRFL_S_RP_HEAD:
            count = dvr_api_get_photo_list_r( names_buf, 30 );
            sprintf( pcWriteBuffer, "--- Rear  Photo (%u) ---\r\n", (unsigned)count );
            state = DVRFL_S_RP_ENTRIES;
            idx = 0;
            return pdPASS;

        case DVRFL_S_RP_ENTRIES:
            if( idx < count )
            {
                sprintf( pcWriteBuffer, "  %s\r\n", (char *)( names_buf + (size_t)idx * DVR_NAME_MAX ) );
                idx++;
                return pdPASS;
            }
            /* Finished — emit a one-line summary and stop. */
            sprintf( pcWriteBuffer, "Done.\r\n" );
            state = DVRFL_S_DONE;
            idx   = 0;
            count = 0;
            return pdFALSE;

        case DVRFL_S_DONE:
        default:
            /* Should not be reached: prv entry-point resets to FV_HEAD. */
            pcWriteBuffer[ 0 ] = 0x00;
            state = DVRFL_S_DONE;
            return pdFALSE;
    }
}
#endif /* ENABLE_BD_USB_DVR_FUNC */
