/**
*
* @file hcn_lin_core.c
*
* @brief LIN帧层驱动 - UART3独占管理,Break/报头发送,PID奇偶,
*        增强/经典校验和,响应场收发(带超时)
*
* @ingroup PackageName
*
* @date	2026/08/26
* @author och
*
*/

#include <string.h>
#include <FreeRTOS.h>
#include "task.h"
#include "chip.h"  ///< 须先于uart.h:circ_buf.h的__INLINE宏定义于此
#include "uart.h"
#include "log/hcn_log.h"
#include "lin_module/hcn_lin.h"

///< 微秒延时(libcpu-amt630hv100/source/timer.c,避免包含timer.h与AWTK同名头冲突)
extern void udelay(uint32_t usec);

#ifdef HCN_LIN_ENABLE

///< UART1/UART3为16550风格寄存器(同驱动UART485_*组),偏移与驱动内部定义一致
#define LIN_UART_REG_FCR       (0x008)  ///< FIFO Control Register
#define LIN_UART_REG_LCR       (0x00C)  ///< Line Control Register
#define LIN_UART_REG_LSR       (0x014)  ///< Line Status Register
#define LIN_UART_LSR_THRE      (1 << 5) ///< THR空
#define LIN_UART_LSR_TEMT      (1 << 6) ///< 发送器空(含移位器)
#define LIN_UART_LCR_BREAK     (1 << 6) ///< 发送Break(强制TX显性)

///< FIFO配置:FIFO使能+收/发FIFO复位+触发阈值(与驱动vUartInit写入值一致)
#define LIN_UART_FCR_RST       ((2 << 6) | (3 << 4) | 7)

///< Break场:至少13个位时间的显性电平,加1位余量
#define LIN_BREAK_BITS         (14)

///< 同步场字节
#define LIN_SYNC_BYTE          (0x55)

///< 帧间响应超时时间ms(数据场9字节*10bit/19200≈4.7ms,留裕量)
#ifdef HCN_LIN_USB_SIM_DEBUG
///< USB串口板模拟联调:PC侧往返延迟(USB CDC+python轮询)40~100ms,
///< 放宽响应窗口(出货勿开,真实LIN从节点响应<5ms)
#define LIN_RESPONSE_TIMEOUT_MS (150)
#else
#define LIN_RESPONSE_TIMEOUT_MS (20)
#endif

static UartPort_t *s_lin_uap = NULL;

///< 读寄存器(与libcpu驱动同风格)
static inline uint32_t lin_reg_read(uint32_t off) {
    return *(volatile uint32_t *)((uintptr_t)s_lin_uap->regbase + off);
}

///< 写寄存器
static inline void lin_reg_write(uint32_t off, uint32_t val) {
    *(volatile uint32_t *)((uintptr_t)s_lin_uap->regbase + off) = val;
}

///< 位时间us
static inline uint32_t lin_bit_time_us(void) {
    return (uint32_t)(1000000u / HCN_LIN_BAUDRATE);
}

///< 等待发送器完全空闲(FIFO+移位器排空)
static void lin_wait_tx_idle(void) {
    int guard = 10000;

    while (!(lin_reg_read(LIN_UART_REG_LSR) & LIN_UART_LSR_TEMT)) {
        if (--guard <= 0) {
            hcn_log_error("lin wait tx idle timeout!\n");
            return;
        }
        udelay(lin_bit_time_us());
    }
}

/**
 * @brief 计算保护标识符PID(6bit ID + 2bit奇偶)
 *        P0=ID0^ID1^ID2^ID4, P1=~(ID1^ID3^ID4^ID5)
 */
uint8_t lin_pid_calc(uint8_t frame_id) {
    uint8_t id = frame_id & LIN_FRAM_ID_MASK;
    uint8_t p0 = ((id >> 0) ^ (id >> 1) ^ (id >> 2) ^ (id >> 4)) & 0x01;
    uint8_t p1 = ~((id >> 1) ^ (id >> 3) ^ (id >> 4) ^ (id >> 5)) & 0x01;

    return (uint8_t)((p0 << 6) | (p1 << 7) | id);
}

///< 校验PID奇偶位是否正确
bool lin_pid_verify(uint8_t pid) {
    return (pid == lin_pid_calc(pid & LIN_FRAM_ID_MASK));
}

/**
 * @brief 计算校验和(带进位加和取反)
 *        增强型:PID+数据场;经典型(0x3C/0x3D):仅数据场
 */
uint8_t lin_checksum_calc(uint8_t pid, const uint8_t *data, uint8_t len) {
    uint16_t sum = 0;
    uint8_t id = pid & LIN_FRAM_ID_MASK;

    if ((id != LIN_FRAM_ID_MASTER_REQ) && (id != LIN_FRAM_ID_SLAVE_RSP)) {
        sum += pid;
    }

    for (uint8_t i = 0; i < len; i++) {
        sum += data[i];
        if (sum > 0xFF) {
            sum -= 0xFF;
        }
    }

    return (uint8_t)(~sum);
}

///< 发送Break场:至少13位显性电平(LCR BREAK位+定时)
static void lin_send_break(void) {
    lin_wait_tx_idle();
    lin_reg_write(LIN_UART_REG_LCR, lin_reg_read(LIN_UART_REG_LCR) | LIN_UART_LCR_BREAK);
    udelay(LIN_BREAK_BITS * lin_bit_time_us());
    lin_reg_write(LIN_UART_REG_LCR, lin_reg_read(LIN_UART_REG_LCR) & ~LIN_UART_LCR_BREAK);
}

///< 发送唤醒信号:显性电平500us±10% + 隐性静默(规范4.3.1)
static void lin_send_wakeup_pulse(void) {
    lin_wait_tx_idle();
    lin_reg_write(LIN_UART_REG_LCR, lin_reg_read(LIN_UART_REG_LCR) | LIN_UART_LCR_BREAK);
    udelay(500);
    lin_reg_write(LIN_UART_REG_LCR, lin_reg_read(LIN_UART_REG_LCR) & ~LIN_UART_LCR_BREAK);
}

/**
 * @brief 发送帧头(Break+同步场+PID)
 * @return 0成功 -1串口未打开/写失败
 */
int lin_send_header(uint8_t pid) {
    uint8_t hdr[2];

    if (!s_lin_uap) {
        hcn_log_error("lin uart not open!\n");
        return -1;
    }

    lin_send_break();

    hdr[0] = LIN_SYNC_BYTE;
    hdr[1] = pid;
    if (iUartWrite(s_lin_uap, hdr, sizeof(hdr), pdMS_TO_TICKS(10)) != sizeof(hdr)) {
        hcn_log_error("lin send header fail!\n");
        return -1;
    }

    return 0;
}

/**
 * @brief 接收响应场(数据+校验和)并校验
 * @param pid 帧头PID(增强校验和用)
 * @param data 输出缓冲
 * @param len 期望数据长度
 * @return 0成功 -1超时/校验失败
 */
int lin_read_response(uint8_t pid, uint8_t *data, uint8_t len) {
    uint8_t buf[LIN_FRAME_DATA_MAX + 1];
    int got = 0;
    int need = len + 1;
    TickType_t start = xTaskGetTickCount();

    if (!s_lin_uap) {
        return -1;
    }

    while (got < need) {
        int n = iUartRead(s_lin_uap, buf + got, need - got, pdMS_TO_TICKS(5));
        got += n;
        if ((xTaskGetTickCount() - start) > pdMS_TO_TICKS(LIN_RESPONSE_TIMEOUT_MS)) {
            break;
        }
    }

    if (got < need) {
        return -1;
    }

    if (buf[len] != lin_checksum_calc(pid, buf, len)) {
        hcn_log_error("lin pid:0x%02x checksum error!\n", pid);
        return -1;
    }

    memcpy(data, buf, len);
    return 0;
}

/**
 * @brief 发送响应场(数据+校验和)
 * @return 0成功 -1失败
 */
int lin_write_response(uint8_t pid, const uint8_t *data, uint8_t len) {
    uint8_t buf[LIN_FRAME_DATA_MAX + 1];

    if (!s_lin_uap) {
        return -1;
    }

    memcpy(buf, data, len);
    buf[len] = lin_checksum_calc(pid, buf, len);

    if (iUartWrite(s_lin_uap, buf, len + 1, pdMS_TO_TICKS(10)) != (len + 1)) {
        hcn_log_error("lin send response fail!\n");
        return -1;
    }

    return 0;
}

/**
 * @brief 发送唤醒信号并等待总线静默(规范4.3.1/4.3.2:
 *        显性500us+隐性150ms,主节点随后发报头场)
 */
void lin_send_wakeup_signal(void) {
    if (!s_lin_uap) {
        return;
    }

    lin_send_wakeup_pulse();
    vTaskDelay(pdMS_TO_TICKS(150));
}

///< 排空驱动RX环形缓冲,返回丢弃的字节数
static int lin_drain_rx_ring(void) {
    uint8_t tmp[16];
    int total = 0;
    int n;

    while ((n = iUartRead(s_lin_uap, tmp, sizeof(tmp), 0)) > 0) {
        total += n;
    }

    return total;
}

/**
 * @brief 清空接收通路(丢弃残留脏数据,与LIN矩阵无关)
 *        1.排空驱动环形缓冲(已触发中断搬运的字节)
 *        2.复位硬件RX FIFO(低于触发阈值、尚未搬走的字节)
 *        调用点(init/start/wakeup)均处于总线静默期,复位FIFO不会误删有效帧
 */
void lin_flush_rx(void) {
    int total = 0;

    if (!s_lin_uap) {
        return;
    }

    total = lin_drain_rx_ring();

    ///< FIFO复位位写1自清零,触发阈值配置与驱动vUartInit一致
    lin_reg_write(LIN_UART_REG_FCR, LIN_UART_FCR_RST);

    total += lin_drain_rx_ring();

    if (total > 0) {
        hcn_log_debug("lin flush rx, discard %d bytes\n", total);
    }
}

/**
 * @brief 打开并初始化LIN串口(UART3独占)
 * @return 0成功 -1失败
 */
int lin_core_init(void) {
    s_lin_uap = xUartOpen(HCN_LIN_PORT);
    if (!s_lin_uap) {
        hcn_log_error("open uart %d for lin fail!\n", HCN_LIN_PORT);
        return -1;
    }

    ///< flags=0为8N1(与MCU通信串口一致用法)
    vUartInit(s_lin_uap, HCN_LIN_BAUDRATE, 0);
    lin_flush_rx();

    hcn_log_info("lin uart %d init ok, baudrate:%d\n", HCN_LIN_PORT, HCN_LIN_BAUDRATE);

    return 0;
}

#endif ///< HCN_LIN_ENABLE
