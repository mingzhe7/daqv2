#pragma once
#include "xdma_driver_core.h"

typedef void* UxiXdmaHandle;

// api v1.1 uxi特殊版本，过滤 8001 设备 且使用mmap IP 间接传输数据
#ifdef __cplusplus
extern "C" {
#endif
	XDMA_V2_API XdmaErrorCode_t uxixdma_get_device_indexs(int32_t* const index_count);
	XDMA_V2_API XdmaErrorCode_t uxixdma_open(const int32_t index, UxiXdmaHandle* const handle);
	XDMA_V2_API XdmaErrorCode_t uxixdma_close(UxiXdmaHandle* const handle);
	XDMA_V2_API XdmaErrorCode_t uxixdma_get_info(const UxiXdmaHandle handle, XdmaInfo* const deviceInfo);

	XDMA_V2_API XdmaErrorCode_t uxixdma_reg_read(const UxiXdmaHandle handle, const uint32_t addr, uint32_t* const data);
	XDMA_V2_API XdmaErrorCode_t uxixdma_reg_write(const UxiXdmaHandle handle, const uint32_t addr, const uint32_t data);
	XDMA_V2_API XdmaErrorCode_t uxixdma_read_pipe(const UxiXdmaHandle handle, const uint32_t dma_ch, void* const data_buf, const uint32_t offset, const uint32_t length, const uint32_t timeout, uint32_t* const actual_len);
	XDMA_V2_API XdmaErrorCode_t uxixdma_write_pipe(const UxiXdmaHandle handle, const uint32_t dma_ch, void* const data_buf, const uint32_t offset, const uint32_t length, const uint32_t timeout, uint32_t* const actual_len);
#ifdef __cplusplus
}
#endif
