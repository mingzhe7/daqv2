#pragma once
#include "xdma_api2.h"

// v1.0 api 兼容, 错误码不再兼容

typedef void* XdmaHandle;
#define MAX_SLOT_NUM  32
#define MAX_XDMA_CH_NUM 4
#define MAX_PATH 260

// 存储板卡信息
typedef struct
{
	int vendorId; // 厂商Id
	int deviceId; // 产品Id
	int slotId; // 槽位号
	bool isStreamMode; // 是否是stream模式传输，否则是mmap模式传输
}XdmaInfo;

// 数据传输方向
typedef enum
{
	DMA_C2H = 1, // 读取
	DMA_H2C = 0 // 写入
} DMA_DIR;

// v1.0 api
// 设计参考了简仪的FirmDriveCore.h，移除了注册码激活函数和设备识别编号，精简了结构体
// 缺陷：1.槽位号可能存在重复，错误
//		2.更精细的模式控制带来了上层调用的繁琐
//		3.设备在不同程序上识别号会出现重复
#ifdef __cplusplus
extern "C" {
#endif
	XDMA_V2_API XdmaHandle xdma_open(const int32_t vendorId, const int32_t deviceId, const int32_t slotId);
	XDMA_V2_API XdmaErrorCode_t xdma_get_card_slots(int32_t* const slotIdList, int32_t* const slotNumber);
	XDMA_V2_API XdmaErrorCode_t xdma_close(const XdmaHandle handle);
	
	XDMA_V2_API XdmaErrorCode_t xdma_get_dev_info(const XdmaHandle handle, XdmaInfo* const deviceInfo);
	
	XDMA_V2_API XdmaErrorCode_t xdma_reg_read(const XdmaHandle handle, const uint32_t addr, uint32_t* const data);
	XDMA_V2_API XdmaErrorCode_t xdma_reg_write(const XdmaHandle handle, const uint32_t addr, const uint32_t data);
	
	XDMA_V2_API XdmaErrorCode_t xdma_stream_open(const XdmaHandle handle, const DMA_DIR stream_dir, const uint32_t dma_ch_id);
	XDMA_V2_API XdmaErrorCode_t xdma_stream_write(const XdmaHandle handle, const uint32_t dma_ch_id, void* const buffer, const uint32_t wr_size, const uint32_t timeout, uint32_t* const actual_wr_size);
	XDMA_V2_API XdmaErrorCode_t xdma_stream_read(const XdmaHandle handle, const uint32_t dma_ch_id, void* const buffer, const uint32_t rd_size, const uint32_t timeout, uint32_t* const actual_rd_size);
	XDMA_V2_API XdmaErrorCode_t xdma_stream_close(const XdmaHandle handle, const DMA_DIR stream_dir, const uint32_t dma_ch_id);
	
	XDMA_V2_API XdmaErrorCode_t xdma_mmap_open(const XdmaHandle handle, const DMA_DIR mmap_dir, const uint32_t dma_ch_id);
	XDMA_V2_API XdmaErrorCode_t xdma_mmap_read(const XdmaHandle handle, const uint32_t dma_ch_id, void* const pUserBuf, const uint32_t offset, const uint32_t length, uint32_t* const pnActualBytesRead);
	XDMA_V2_API XdmaErrorCode_t xdma_mmap_write(const XdmaHandle handle, const uint32_t dma_ch_id, void* const pUserBuf, const uint32_t offset, const uint32_t length, uint32_t* const pnActualBytesWriten);
	XDMA_V2_API XdmaErrorCode_t xdma_mmap_close(const XdmaHandle handle, const DMA_DIR mmap_dir, const uint32_t dma_ch_id);

#ifdef __cplusplus
}
#endif