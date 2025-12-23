#include <vector>
#include <cstring>

#ifndef XDMA_V2_EXPORT
#define XDMA_V2_EXPORT
#endif // !XDMA_V2_EXPORT

#include "uxi_xdma.h"
#include "xdma_api2_error.h"
#include "xdma_api2_hub.h"
#include "xdma_api2_platform.h"
#include "xdma_api2_tool.h"

struct UxiXdma {
	pXdmaHandle_t handle = NULL;
	StructDevInfo xdma_info;
	XdmaInfo info = { 0 }; // 在用户为获取前为空
};

static std::vector<int32_t> dev8001_index_list;
static bool is_filter_8001 = true;

XdmaErrorCode_t uxixdma_get_device_indexs(int32_t* const index_count) {
	Err_Check_ptr(index_count);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	uint32_t dev_num = 0;
	StructDevInfo dev_info = {};
	Err_Check_func(err, xdmav2_dev_scan, &dev_num);
	// 开始筛选 8001设备
	if (is_filter_8001)
	{
		dev8001_index_list.clear();
		for (uint32_t i = 0; i < dev_num; i++)
		{
			Err_Check_func(err, xdmav2_dev_info_read, i, &dev_info);
			if (dev_info.deviceId == 0x8001)
			{
				dev8001_index_list.emplace_back(i);
			}
		}
	}

	*index_count = (int32_t)dev8001_index_list.size();
	return XDE_NO_ERROR;
}

XdmaErrorCode_t uxixdma_open(const int32_t index, UxiXdmaHandle* const handle) {
	Err_Check_ptr(handle);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	int32_t index_count = 0;
	Err_Check_func(err, uxixdma_get_device_indexs, &index_count);
	if (index < 0 || index >= index_count)
	{
		print_error("设备的索引值%d超出了缓冲区索引个数%d\n", index, index_count);
		return XDE_DEV_INDEX_OUT_OF_RANGE;
	}

	int32_t all_index = dev8001_index_list[index];
	UxiXdma handle_struct = {};
	StructDmaModeMmapV1 mmap_mode_v1;
	mmap_mode_v1.ChannelNum = 1;
	mmap_mode_v1.DDRAddrOffset = 0;
	mmap_mode_v1.DDRSize = 0x40000000UL * 2U;
	Err_Check_func(err, xdmav2_handle_open, all_index, &handle_struct.handle);
	// 配置ddr mmap模式读取
	Err_Check_func(err, xdmav2_handle_dma_config, handle_struct.handle, DMA_MODE_MMAP_V1, &mmap_mode_v1);
	// 添加信息
	Err_Check_func(err, xdmav2_dev_info_read, all_index, &handle_struct.xdma_info);

	*handle = new UxiXdma(handle_struct);
	return XDE_NO_ERROR;
}

XdmaErrorCode_t uxixdma_close(UxiXdmaHandle* const handle) {
	Err_Check_ptr(handle);

	UxiXdma* uxiHandle = (UxiXdma*)*handle;
	XdmaErrorCode_t err = XDE_NO_ERROR;
	Err_Check_func(err, xdmav2_handle_close, &uxiHandle->handle);
	delete uxiHandle;

	*handle = NULL;
	return err;
}

XdmaErrorCode_t uxixdma_get_info(const UxiXdmaHandle handle, XdmaInfo* const deviceInfo) {
	Err_Check_ptr(handle);
	Err_Check_ptr(deviceInfo);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	UxiXdma* uxiHandle = (UxiXdma*)handle;
	std::string path_info;
	if (uxiHandle->info.vendorId == 0) // 一般厂商id不为0，为0就是没赋值
	{
		uxiHandle->info.isStreamMode = uxiHandle->xdma_info.isStreamMode;
		uxiHandle->info.vendorId = uxiHandle->xdma_info.vendorId;
		uxiHandle->info.deviceId = uxiHandle->xdma_info.deviceId;
		Err_Check_func(err, xdma_reg_read, uxiHandle->handle, 0,  (uint32_t*) & uxiHandle->info.slotId);
	}

	memcpy(deviceInfo, &uxiHandle->info, sizeof(XdmaInfo));
	return XDE_NO_ERROR;
}

XdmaErrorCode_t uxixdma_reg_read(const UxiXdmaHandle handle, const uint32_t addr, uint32_t* const data) {
	Err_Check_ptr(handle);
	Err_Check_ptr(data);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	UxiXdma* uxiHandle = (UxiXdma*)handle;
	Err_Check_func(err, xdmav2_handle_reg_read, uxiHandle->handle, addr, data);
	return XDE_NO_ERROR;
}

XdmaErrorCode_t uxixdma_reg_write(const UxiXdmaHandle handle, const uint32_t addr, const uint32_t data) {
	Err_Check_ptr(handle);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	UxiXdma* uxiHandle = (UxiXdma*)handle;
	Err_Check_func(err, xdmav2_handle_reg_write, uxiHandle->handle, addr, data);
	return XDE_NO_ERROR;
}

XdmaErrorCode_t uxixdma_read_pipe(const UxiXdmaHandle handle, const uint32_t dma_ch, void* const data_buf, const uint32_t offset, const uint32_t length, const uint32_t timeout, uint32_t* const actual_len) {
	Err_Check_ptr(handle);
	Err_Check_ptr(data_buf);
	Err_Check_ptr(actual_len);
	(timeout);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	UxiXdma* uxiHandle = (UxiXdma*)handle;
	Err_Check_func(err, xdmav2_handle_dma_read, uxiHandle->handle, dma_ch, (uint8_t*)data_buf, offset, length, actual_len);
	
	return XDE_NO_ERROR;
}

XdmaErrorCode_t uxixdma_write_pipe(const UxiXdmaHandle handle, const uint32_t dma_ch, void* const data_buf, const uint32_t offset, const uint32_t length, const uint32_t timeout, uint32_t* const actual_len) {
	Err_Check_ptr(handle);
	Err_Check_ptr(data_buf);
	Err_Check_ptr(actual_len);
	(timeout);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	UxiXdma* uxiHandle = (UxiXdma*)handle;
	Err_Check_func(err, xdmav2_handle_dma_write, uxiHandle->handle, dma_ch, (uint8_t*)data_buf, offset, length, actual_len);

	return XDE_NO_ERROR;
}
