#!/usr/bin/env python3
"""
UDP loopback sender for UDPClient integration test.

用法：
    # 终端 1：启动 IOC（baseconfig.json: dataSource=udp）
    cd test_sim && ./start_ioc.sh

    # 终端 2：发命令使 IOC 进入 start 状态
    cd test_sim && ./send_commands.sh    # 注意 UDP 模式下 simctrl=enable 会报错，
                                          # 是预期行为；runctrl=start 应该成功

    # 终端 3：发包 + 看图像
    python3 asynROS_monitor_TPX4/scripts/udp_loopback_sender.py \\
            --port 4660 --count 100
    pvget -w 5 TPX4:Image | head -20
"""
import argparse
import socket
import struct
import time

TPX4_DATA_HEADER      = 0xa0a0a0a0b0b0b0b0
PACKET_END_MAGIC      = 0xe0e0e0e0f0f0f0f0

def make_tpx4_packet(pid: int, sid: int, payload_qwords: int = 100) -> bytes:
    """
    构造一个 TPX4 帧：
      [0:8]   head magic
      [8:16]  T0
      [16:24] T0_sync
      [24:32] PID(48b) + SID + 占位
      [32:40] sizeField (uint64, qword count)
      [40 : 40+8*payload_qwords]   payload（这里全填 0，仅触发 GPU pipeline）
      [tail-16 : tail-8]    checksum (随便填)
      [tail-8  : tail]      PACKET_END_MAGIC
    总长 = 56 + 8 * payload_qwords (与 dataPacker.cpp:257 公式一致)
    """
    parts = []
    parts.append(struct.pack('<Q', TPX4_DATA_HEADER))           # head
    parts.append(struct.pack('<Q', 0))                          # T0
    parts.append(struct.pack('<Q', 0))                          # T0_sync
    parts.append(struct.pack('<Q', (pid & ((1<<48)-1)) | ((sid & 0xFFFF) << 48)))  # PID/SID
    parts.append(struct.pack('<Q', payload_qwords))             # sizeField
    parts.append(b'\x00' * (8 * payload_qwords))                # payload
    parts.append(struct.pack('<Q', 0))                          # checksum
    parts.append(struct.pack('<Q', PACKET_END_MAGIC))           # tail
    return b''.join(parts)

def main():
    p = argparse.ArgumentParser()
    p.add_argument('--host',  default='127.0.0.1')
    p.add_argument('--port',  type=int, default=4660,
                   help='IOC 监听端口（rbcpConfig 内部 bind 的 local port）')
    p.add_argument('--count', type=int, default=100)
    p.add_argument('--qwords', type=int, default=100,
                   help='payload qword 数；总包长 = 56 + 8*qwords')
    p.add_argument('--gap-ms', type=float, default=10.0)
    args = p.parse_args()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    for i in range(args.count):
        pkt = make_tpx4_packet(pid=i, sid=0, payload_qwords=args.qwords)
        sock.sendto(pkt, (args.host, args.port))
        if args.gap_ms > 0:
            time.sleep(args.gap_ms / 1000.0)
    print(f'sent {args.count} TPX4 packets to {args.host}:{args.port}')

if __name__ == '__main__':
    main()
