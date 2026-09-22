#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
LIN 从节点模拟器（UART 层,绕过 LIN 收发器）

用途:
  AMT630HV100 仪表运行 lin_module 主节点,通过 UART3(19200 8N1) 发
  Break + 0x55 + PID 报头,等从节点回 8 字节数据 + 1 字节校验和。
  本脚本用 USB-TTL 串口板直连板子 UART3 的 TX/RX,在 PC 上模拟 SWB
  从节点,按 PID 回响应场,验证主节点调度/校验和/超时/睡眠唤醒/按键链路。

硬件接线(必须先查原理图确认 UART3_TXD/UART3_RXD 的测试点/排针):
  串口板 TX  -> 板子 UART3_RXD
  串口板 RX  -> 板子 UART3_TXD
  串口板 GND -> 板子 GND
  电平:板子 IO 多为 3.3V TTL,优先用 3.3V 串口板;5V 板需串接限流电阻
        或电平转换,避免损坏 UART3 引脚。
  注意:这是 UART 层对接,不经过 LIN 收发器,因此不能接真实 LIN 总线
        (方向盘 ECU)。验证的是应用层/链路层逻辑。

前提配置(app/hcn/common/config/hcn_config.h):
  #define HCN_LIN_ENABLE          // 开启
  //#define HCN_LIN_DEBUG_ENABLE   // 注释掉! 让 lin_module_init 起真实 master

依赖:
  pip install pyserial

运行:
  python lin_slave_sim.py --port COM5
  python lin_slave_sim.py --port COM5 --key up        # 模拟"上"键按下
  python lin_slave_sim.py --port COM5 --key mute      # 静音(自锁)
  python lin_slave_sim.py --port COM5 --hex 01 00 00 00 00 00 00 00
  python lin_slave_sim.py --port COM5 --no-data       # 不回响应,测主节点超时/DTC
  python lin_slave_sim.py --port COM5 --bad-cksum     # 故意回错校验和,测主节点校验失败

按键位定义见 hcn_lin_key.h 的 LIN_SIG_*(2bit 字段,start_bit 列在下方)。
默认响应全 0(所有键释放)。--key 可叠加多次。
"""

import argparse
import sys
import time

try:
    import serial
except ImportError:
    sys.stderr.write("请先安装: pip install pyserial\n")
    sys.exit(1)


# ---- LIN 帧定义(与 hcn_lin_master.c g_lin_sched_table 一致) ----
LIN_BAUDRATE = 19200
SWB_FRAME_ID = 0x31
SWB_FRAME_LEN = 8

# 按键名 -> (sig_id, start_bit, 2bit)  位定义见 hcn_lin_key.h
KEY_BITS = {
    "up":         (2,   6),
    "down":       (3,   0),
    "left":       (4,   4),
    "right":      (5,   2),
    "confirm":    (6,  12),
    "prev":       (7,  20),
    "next":       (9,  22),
    "ans":        (8,  16),
    "hangup":     (10, 18),
    "scrollup":   (0x20, 24),
    "scrolldown": (0x21, 26),
    "scrollok":   (0x22, 28),
    "beam":       (12, 32),
    "ac":         (13, 34),
    "back":       (14, 36),
    "media":      (15, 40),
    "home":       (16, 42),
    "mute":       (17, 44),
}


def pid_calc(frame_id):
    """复现 hcn_lin_core.c lin_pid_calc: 6bit ID + 2bit 奇偶."""
    fid = frame_id & 0x3F
    p0 = ((fid >> 0) ^ (fid >> 1) ^ (fid >> 2) ^ (fid >> 4)) & 0x01
    p1 = (~((fid >> 1) ^ (fid >> 3) ^ (fid >> 4) ^ (fid >> 5))) & 0x01
    return ((p0 << 6) | (p1 << 7) | fid) & 0xFF


def pid_verify(pid):
    return pid == pid_calc(pid & 0x3F)


def checksum_calc(pid, data):
    """复现 lin_checksum_calc: 增强型(PID 参与,诊断帧 0x3C/0x3D 除外)."""
    fid = pid & 0x3F
    s = 0
    if fid not in (0x3C, 0x3D):
        s += pid
    for d in data:
        s += d
        if s > 0xFF:
            s -= 0xFF
    return (~s) & 0xFF


def sig_set(data, start_bit, bit_len, val):
    """复现 lin_sig_set(Intel 小端位序,读改写)."""
    for b in range(bit_len):
        bit = start_bit + b
        if val & (1 << b):
            data[bit // 8] |= (1 << (bit % 8))
        else:
            data[bit // 8] &= ~(1 << (bit % 8)) & 0xFF
    return data


def build_response(keys, hex_bytes):
    """构造 8 字节 SWB_01 响应数据场."""
    if hex_bytes is not None:
        data = bytearray(hex_bytes)
        if len(data) != SWB_FRAME_LEN:
            sys.stderr.write("need %d bytes, got %d\n" % (SWB_FRAME_LEN, len(data)))
            sys.exit(1)
        return data
    data = bytearray(SWB_FRAME_LEN)
    for k in keys:
        if k not in KEY_BITS:
            sys.stderr.write("unknown key: %s\n" % k)
            sys.exit(1)
        _, start = KEY_BITS[k]
        sig_set(data, start, 2, 1)  # value 1 = Press
    return data


def parse_pid_from_stream(buf):
    """从字节流里找 0x55 同步 + 合法 PID,返回 (pid, 剩余buf)."""
    i = 0
    while i < len(buf) - 1:
        if buf[i] == 0x55:
            pid = buf[i + 1]
            if pid_verify(pid):
                return pid, buf[i + 2:]
        i += 1
    return None, buf


def main():
    ap = argparse.ArgumentParser(description="LIN SWB slave simulator over UART")
    ap.add_argument("--port", required=True, help="串口设备,如 COM5 / /dev/ttyUSB0")
    ap.add_argument("--baud", type=int, default=LIN_BAUDRATE)
    ap.add_argument("--key", action="append", default=[],
                    help="按下某键,可多次;可选: " + ",".join(KEY_BITS.keys()))
    ap.add_argument("--hex", nargs=8, type=lambda x: int(x, 16),
                    metavar="B0 B1 ... B7", help="自定义 8 字节响应(hex)")
    ap.add_argument("--no-data", action="store_true", help="不回响应,测主节点超时")
    ap.add_argument("--bad-cksum", action="store_true", help="故意回错校验和")
    ap.add_argument("--verbose", action="store_true", help="打印原始字节")
    args = ap.parse_args()

    ser = serial.Serial(args.port, args.baud, bytesize=8, parity='N',
                        stopbits=1, timeout=0.05)
    sys.stderr.write("[slave] %s @ %d 8N1 ready\n" % (args.port, args.baud))
    sys.stderr.write("[slave] key=%s hex=%s no_data=%s bad_cksum=%s\n" %
                     (args.key, args.hex, args.no_data, args.bad_cksum))

    data = build_response(args.key, args.hex)
    expected_pid = pid_calc(SWB_FRAME_ID)
    cks = checksum_calc(expected_pid, data)
    sys.stderr.write("[slave] resp data=%s cks=0x%02X\n" %
                     (" ".join("%02X" % b for b in data), cks))

    buf = bytearray()
    resp_count = 0
    try:
        while True:
            chunk = ser.read(64)
            if not chunk:
                continue
            if args.verbose:
                sys.stderr.write("rx: %s\n" %
                                 " ".join("%02X" % b for b in chunk))
            buf += chunk

            pid, buf = parse_pid_from_stream(buf)
            if pid is None:
                # 缓冲过长仍未同步,丢弃前半防止无限增长
                if len(buf) > 64:
                    del buf[:32]
                continue

            fid = pid & 0x3F
            fid_str = "0x%02X" % fid
            if fid == SWB_FRAME_ID:
                if args.no_data:
                    sys.stderr.write("[slave] hdr pid=0x%02X(%s) -> no resp (timeout test)\n"
                                     % (pid, fid_str))
                    continue
                if args.bad_cksum:
                    out = bytes(data) + bytes([(cks + 1) & 0xFF])
                else:
                    out = bytes(data) + bytes([cks])
                ser.write(out)
                resp_count += 1
                sys.stderr.write("[slave] hdr pid=0x%02X(%s) -> resp #%d: %s\n" %
                                 (pid, fid_str, resp_count,
                                  " ".join("%02X" % b for b in out)))
            elif fid == 0x3C:
                # 主节点 Go-to-Sleep(主请求,主自己回响应);从节点不应答
                sys.stderr.write("[slave] hdr pid=0x%02X(0x3C sleep) -> ignore\n" % pid)
            else:
                sys.stderr.write("[slave] hdr pid=0x%02X(%s) -> no table, ignore\n"
                                 % (pid, fid_str))
    except KeyboardInterrupt:
        sys.stderr.write("\n[slave] stop, responded %d times\n" % resp_count)
    finally:
        ser.close()


if __name__ == "__main__":
    main()
