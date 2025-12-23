#pragma once

#ifdef _WIN32
#include <Windows.h>
#endif
#include <vector>
#include <mutex>

typedef enum {
	FILE_READONLY = 0,
	FILE_WRITEONLY = 1,
	FILE_READWRITE = 2
}EnumFileRWMode;
 
#ifdef _WIN32
const std::string XDMA_FILE_NAME_USER = "\\user";
const std::string XDMA_FILE_NAME_CONTROL = "\\control";
const std::string XDMA_FILE_NAME_BYPASS = "\\bypass";
const std::string XDMA_FILE_NAMEHEAD_EVENT = "\\event_";
const std::string XDMA_FILE_NAMEHEAD_H2C = "\\h2c_";
const std::string XDMA_FILE_NAMEHEAD_C2H = "\\c2h_";
constexpr DWORD XDMA_FILE_RWMODE_LIST[3] = { GENERIC_READ , GENERIC_WRITE, GENERIC_READ | GENERIC_WRITE };
#endif
#ifdef __linux__
const std::string XDMA_FILE_NAME_USER = "user";
const std::string XDMA_FILE_NAME_CONTROL = "control";
const std::string XDMA_FILE_NAME_BYPASS = "bypass";
const std::string XDMA_FILE_NAMEHEAD_EVENT = "events_";
const std::string XDMA_FILE_NAMEHEAD_H2C = "h2c_";
const std::string XDMA_FILE_NAMEHEAD_C2H = "c2h_";
#endif // __linux__

typedef void* pFileHandle_t;
constexpr int32_t XDMA_MAX_NUM_CHANNELS = 4; // xdma最大读写通道个数，最多有 4个 c2h 和 4 个 h2c
constexpr int32_t XDMA_MAX_NUM_IRQ = 16; // 最多有 16个 中断
constexpr int XDMA_FILES_HANDLE_NUM = XDMA_MAX_NUM_IRQ + XDMA_MAX_NUM_CHANNELS * 2 + 3; //xdma所有文件的最大个数
constexpr uint32_t MAX_MMAP_DMA_RW_LEN = 64 * 1024 * 1024; // TODO: mmap 模式的dma单次传输极限长度，linux下未验证
constexpr uint32_t MAX_STREAM_DMA_RW_LEN = 4096 * 1000; // TODO: stream 模式dma单次传输的极限长度,linux下未验证
constexpr uint32_t MAX_USER_REG_ADDR_RW_LEN = 1024 * 1024 - 4; // TODO: 1MB大小的user寄存器读写空间,会随ip配置而变化

// 文件读写模式
constexpr EnumFileRWMode XDMA_FILE_READ_WRITE_MODE_LIST[XDMA_FILES_HANDLE_NUM] = {
	FILE_READWRITE, FILE_READWRITE, FILE_READWRITE,
	// event 目前不知道是怎么使用，暂时先使用 rw
	FILE_READWRITE,FILE_READWRITE,FILE_READWRITE,FILE_READWRITE,
	FILE_READWRITE,FILE_READWRITE,FILE_READWRITE,FILE_READWRITE,
	FILE_READWRITE,FILE_READWRITE,FILE_READWRITE,FILE_READWRITE,
	FILE_READWRITE,FILE_READWRITE,FILE_READWRITE,FILE_READWRITE,
	FILE_WRITEONLY,	FILE_WRITEONLY,	FILE_WRITEONLY,	FILE_WRITEONLY, // h2c
	FILE_READONLY, FILE_READONLY, FILE_READONLY, FILE_READONLY
};

// 数值当作 XDMA_FILE_NAME_LIST 的 index
typedef enum {
	XDMA_FILE_USER,
	XDMA_FILE_CONTROL,
	XDMA_FILE_BYPASS,
	XDMA_FILE_EVENT_0, XDMA_FILE_EVENT_1, XDMA_FILE_EVENT_2, XDMA_FILE_EVENT_3,
	XDMA_FILE_EVENT_4, XDMA_FILE_EVENT_5, XDMA_FILE_EVENT_6, XDMA_FILE_EVENT_7,
	XDMA_FILE_EVENT_8, XDMA_FILE_EVENT_9, XDMA_FILE_EVENT_10, XDMA_FILE_EVENT_11,
	XDMA_FILE_EVENT_12, XDMA_FILE_EVENT_13, XDMA_FILE_EVENT_14, XDMA_FILE_EVENT_15,
	XDMA_FILE_H2C_0, XDMA_FILE_H2C_1, XDMA_FILE_H2C_2, XDMA_FILE_H2C_3,
	XDMA_FILE_C2H_0, XDMA_FILE_C2H_1, XDMA_FILE_C2H_2, XDMA_FILE_C2H_3
} EnumXdmaFileType;

// basepath 文件名
const std::string XDMA_FILE_NAME_LIST[XDMA_FILES_HANDLE_NUM] = {
	XDMA_FILE_NAME_USER , XDMA_FILE_NAME_CONTROL ,XDMA_FILE_NAME_BYPASS ,
	XDMA_FILE_NAMEHEAD_EVENT + "0" , XDMA_FILE_NAMEHEAD_EVENT + "1", XDMA_FILE_NAMEHEAD_EVENT + "2",XDMA_FILE_NAMEHEAD_EVENT + "3",
	XDMA_FILE_NAMEHEAD_EVENT + "4",XDMA_FILE_NAMEHEAD_EVENT + "5",XDMA_FILE_NAMEHEAD_EVENT + "6",XDMA_FILE_NAMEHEAD_EVENT + "7",
	XDMA_FILE_NAMEHEAD_EVENT + "8",XDMA_FILE_NAMEHEAD_EVENT + "9",XDMA_FILE_NAMEHEAD_EVENT + "10",XDMA_FILE_NAMEHEAD_EVENT + "11",
	XDMA_FILE_NAMEHEAD_EVENT + "12",XDMA_FILE_NAMEHEAD_EVENT + "13",XDMA_FILE_NAMEHEAD_EVENT + "14",XDMA_FILE_NAMEHEAD_EVENT + "15",
	XDMA_FILE_NAMEHEAD_H2C + "0",XDMA_FILE_NAMEHEAD_H2C + "1",XDMA_FILE_NAMEHEAD_H2C + "2",XDMA_FILE_NAMEHEAD_H2C + "3",
	XDMA_FILE_NAMEHEAD_C2H + "0",XDMA_FILE_NAMEHEAD_C2H + "1",XDMA_FILE_NAMEHEAD_C2H + "2",XDMA_FILE_NAMEHEAD_C2H + "3"
};

// 文件操作
typedef struct _StructFileOperater {
	pFileHandle_t file_handle = NULL;
	EnumXdmaFileType file_type = XDMA_FILE_USER;
	uint32_t MAX_RW_LEN = 0xffffffff; // 读写长度限制
	uint32_t MAX_ADDR = 0xffffffff; // 地址范围限制
	std::recursive_mutex file_mutex;
}StructFileOperater;

typedef struct _StructXDMAFilesHandle {
	StructFileOperater file_opt_user;
	StructFileOperater file_opt_control;
	StructFileOperater file_opt_bypass;
	StructFileOperater file_opt_event[XDMA_MAX_NUM_IRQ];
	StructFileOperater file_opt_h2c[XDMA_MAX_NUM_CHANNELS];
	StructFileOperater file_opt_c2h[XDMA_MAX_NUM_CHANNELS];
}StructXDMAFilesHandle;

// 所有文件操作集合
typedef union _UnionXDMAFilesOpt {
	StructXDMAFilesHandle body;
	StructFileOperater list[XDMA_FILES_HANDLE_NUM] = {};
	_UnionXDMAFilesOpt() {}
	~_UnionXDMAFilesOpt() {}
}UnionXDMAFilesOpt;

// xdma安装信息的版本信息，包含日期
typedef struct _StructXdmaVersion {
	uint16_t year = 0;
	uint16_t month = 0;
	uint16_t day = 0;
	uint64_t version = 0;
}StructXdmaVersion;