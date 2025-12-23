#pragma once
#include <stddef.h>
#include "xdma_api2.h"

// ddr mmap rx v1.0 IP
typedef struct _StructDDRMmapIPv1 {
	static const uint32_t BASE_ADDR = 0x1f000; // 基地址
	static const uint32_t BASE_ADDR_NEXT_OFFSET = 0x10000; // 通道偏移地址
	static const uint32_t ROADDR_STATUS_FLAG = BASE_ADDR | (0 << 2);  // 状态标识
	static const uint32_t RWADDR_ENABLE = BASE_ADDR | (1 << 2);  // ip使能
	static const uint32_t RWADDR_START_ADDR = BASE_ADDR | (2 << 2); // ip区域ddr起始地址
	static const uint32_t RWADDR_END_ADDR = BASE_ADDR | (3 << 2); // ip区域ddr结束地址
	static const uint32_t RWADDR_BLOCK_SIZE = BASE_ADDR | (4 << 2); // ip区域ddr分区大小
	static const uint32_t RWADDR_BLOCK_NUM = BASE_ADDR | (5 << 2); // ip区域ddr分区个数
	static const uint32_t RWADDR_MAX_RWBUST = BASE_ADDR | (6 << 2); // ip写入ddr最大burst时钟个数
	static const uint32_t RWADDR_MIN_RWBUST = BASE_ADDR | (7 << 2); // ip写入ddr最小burst时钟个数
	static const uint32_t RWADDR_BLOCK_TIMEOUT = BASE_ADDR | (8 << 2); // ip间断写分区的超时时间
	static const uint32_t ROADDR_CURRENT_BLOCK_DATA_LEN = BASE_ADDR | (9 << 2); // 起始未读出分区内数据量
	static const uint32_t RWADDR_SWITCH_BLOCK = BASE_ADDR | (10 << 2); // 更新下一个分区的寄存器数据
	static const uint32_t ROADDR_AVAIL_BLOCK_NUM = BASE_ADDR | (11 << 2); // 未读出分区的个数

	static const uint32_t BLOCK_NUM = 128; // 默认分区个数
	static const uint32_t MAX_RWBUST = 32; // 默认最大burst时钟个数
	static const uint32_t MIN_RWBUST = 0; // 默认最小burst时钟个数
	static const uint32_t BLOCK_TIMEOUT = 250 * 1000 * 20; // 默认间断写分区的超时时间

	uint32_t ch_ddr_start_addr = 0; // 当前ip的ddr起始读地址
	uint32_t ch_block_size = 0; // 当前ip的分区大小
	uint32_t ch_block_read_offset = 0; // 当前ip分区的已读出数据量
	uint32_t ch_block_index = 0; //当前ip的准备读出的分区索引
	uint32_t ch_ro_addr_current_block_data_len = 0; // 起始未读出分区内数据量 地址
	uint32_t ch_wo_addr_switch_block = 0; // 更新下一个分区的寄存器数据 地址
	uint32_t ch_ro_addr_avail_block_num = 0; // 未读出分区的个数 地址
}StructDDRMmapIPv1;

// ddr_multi_ch_rw_v1.0
typedef struct _StructDDRMultiChV1 {
	static const uint32_t BASE_ADDR = 0x1f000; // 基地址
	static const uint32_t BASE_ADDR_NEXT_OFFSET = 0x100; // 通道偏移地址
	static const uint32_t ROADDR_REG_VERSION = BASE_ADDR | (0 << 2); // ip版本
	static const uint32_t ROADDR_RET_IP_STATUS = BASE_ADDR | (1 << 2); // ip状态
	static const uint32_t RWADDR_C2H_DDR_START_ADDR = BASE_ADDR | (2 << 2); // 软件读数据ddr起始地址
	static const uint32_t RWADDR_C2H_DDR_END_ADDR = BASE_ADDR | (3 << 2); // 软件读数据ddr结束地址
	static const uint32_t RWADDR_C2H_BLOCK_SIZE = BASE_ADDR | (4 << 2); // 软件读数据ddr内部分区大小
	static const uint32_t RWADDR_C2H_BLOCK_NUM = BASE_ADDR | (5 << 2); // 软件读数据ddr内部分区个数
	static const uint32_t RWADDR_C2H_DDR_TIMEOUT = BASE_ADDR | (6 << 2); // 固件间断写分区超时时间
	static const uint32_t RWADDR_C2H_ENABLE = BASE_ADDR | (7 << 2); // 固件写数据使能
	static const uint32_t WOADDR_C2H_SWITCH_BLOCK = BASE_ADDR | (8 << 2); // 更新下一个分区的寄存器数据
	static const uint32_t ROADDR_C2H_CURRENT_BLOCK_DATA_LEN = BASE_ADDR | (9 << 2); // 起始未读出分区内数据量
	static const uint32_t ROADDR_C2H_AVAIL_BLOCK_NUM = BASE_ADDR | (10 << 2); // 未读出分区的个数
	static const uint32_t ROADDR_C2H_CURRENT_BLOCK_DDR_ADDR = BASE_ADDR | (11 << 2); // 起始未读出分区在ddr的起始地址
	static const uint32_t WOADDR_H2C_DDR_DATA_START_ADDR = BASE_ADDR | (12 << 2); // 软件已写入数据的起始地址
	static const uint32_t WOADDR_H2C_DDR_DATA_SIZE = BASE_ADDR | (13 << 2); // 软件已写入数据的数据量
	static const uint32_t WOADDR_H2C_DDR_SEND_DATA = BASE_ADDR | (14 << 2); // 提交当前的数据块给固件处理
	static const uint32_t RWADDR_H2C_ENABLE = BASE_ADDR | (15 << 2); // 固件读数据使能
	static const uint32_t RWADDR_H2C_DDR_TIMEOUT = BASE_ADDR | (16 << 2); // 固件读数据超时时间
	static const uint32_t ROADDR_H2C_CURRENT_DDR_PROCESS_ADDR = BASE_ADDR | (17 << 2); // 固件当前正在处理的数据地址
	static const uint32_t ROADDR_H2C_WAIT_PROCESS_NUM = BASE_ADDR | (18 << 2); // 固件当前未处理或处理中的已提交数据个数
	static const uint32_t WOADDR_RESET = BASE_ADDR | (19 << 2); // 复位

	static const uint32_t C2H_BLOCK_NUM = 128; // 默认分区个数
	static const uint32_t C2H_BLOCK_TIMEOUT = 250 * 1000 * 20; // 默认固件写分区的超时时间
	static const uint32_t H2C_ONE_SEND_TIMEOUT = 250 * 1000 * 20; // 默认固件读一次的超时时间
	static const uint32_t H2C_BLOCK_NUM = 32; // 默认给软件的分区写个数

	uint32_t c2h_block_size = 0; // 软件读数据ddr的分区大小
	uint32_t c2h_block_read_offset = 0; // 软件读数据当前分区的已读出数据量
	uint32_t c2h_current_block_addr = 0; // 软件读数据当前分区的起始地址
	uint32_t c2h_ro_addr_current_block_data_len = 0; // 起始未读出分区内数据量 寄存器地址
	uint32_t c2h_wo_addr_switch_block = 0; // 更新下一个分区的寄存器数据 寄存器地址
	uint32_t c2h_ro_addr_avail_block_num = 0; // 未读出分区的个数 寄存器地址
	uint32_t c2h_ro_addr_current_block_ddr_addr = 0; // 起始未读出分区在ddr的起始地址 寄存器地址
	uint32_t h2c_block_size = 0; // 软件写数据的ddr分区大小
	uint32_t h2c_ddr_size = 0; // 该通道的大小
	uint32_t h2c_ddr_head_addr = 0; // 该通道的ddr起始地址
	uint32_t h2c_wo_addr_ddr_data_start_addr = 0; // 该通道写ddr数据的起始地址
	uint32_t h2c_wo_addr_ddr_data_size = 0; // 该通道写ddr数据的长度
	uint32_t h2c_wo_addr_send_data = 0; // 该通道发送写数据起始和写数据长度给固件
	uint32_t h2c_ro_addr_current_ddr_process_addr = 0; // 该通道的正在处理数据的头部地址
	uint32_t h2c_ro_addr_wait_process_num = 0; // 固件当前未处理或处理中的已提交数据个数 寄存器地址
}StructDDRMultiChV1;