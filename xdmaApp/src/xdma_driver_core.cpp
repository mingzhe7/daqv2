#include <memory>
#include <cstring>

#ifndef XDMA_V2_EXPORT
#define XDMA_V2_EXPORT
#endif // !XDMA_V2_EXPORT

#include "xdma_driver_core.h"
#include "xdma_api2_log.h"
#include "xdma_api2_error.h"
#include "xdma_api2_tool.h"
#include "xdma_api2_hub.h"
#include "xdma_api2_platform.h"
#include "xdma_api2_ip.h"

XdmaHandle xdma_open(const int32_t vendorId, const int32_t deviceId, const int32_t slotId) {
	XdmaHandle handle = NULL;
	uint32_t dev_num = 0;
	StructDevInfo pcie_info = {};
	uint32_t reg_read_slotId = 0;
	uint32_t vid = 0;
	constexpr uint32_t ANY_VENDOR_ID_NUM = 0u; // 任意厂商ID,代表在open中不指定筛选哪一个id
	constexpr uint32_t ANY_DEVICE_ID_NUM = 0u; // 任意设备ID,代表在open中不指定筛选哪一个id
	constexpr uint32_t ANY_SLOT_ID_NUM = 0u; // 任意槽位号ID,代表在open中不指定筛选哪一个id
	std::string path;
	// 扫描设备，没有设备直接返回
	if (xdmav2_dev_scan(&dev_num) != XDE_NO_ERROR) {

		return NULL;
	}
	else if (dev_num == 0)
	{
		print_warn("扫描到%u个设备", dev_num);
		return NULL;
	}
	for (uint32_t dev_index = 0; dev_index < dev_num; dev_index++)
	{
		if (xdmav2_dev_info_read(dev_index, &pcie_info) != XDE_NO_ERROR)
		{
			return NULL;
		}
		if (xdmav2_hub_path_tryget_byindex(dev_index, path) != XDE_NO_ERROR) {
			return NULL;
		}
		// vid pid 检查
		if (vendorId != ANY_VENDOR_ID_NUM || deviceId != ANY_DEVICE_ID_NUM)
		{
			if (xdmav2_pcie_get_vendor_id(path, &vid) != XDE_NO_ERROR) {
				return NULL;
			}
			if((deviceId != ANY_DEVICE_ID_NUM && pcie_info.deviceId != (uint32_t)deviceId) ||
					(vendorId != ANY_VENDOR_ID_NUM && vid != (uint32_t)vendorId))
			{
				continue;
			}
		}
		// 先打开handle
		if (xdmav2_handle_open(dev_index, &handle) != XDE_NO_ERROR)
		{
			return NULL;
		}
		// slotId 检查, 读寄存器0 位置的槽位号
		if (xdmav2_handle_reg_read(handle, 0, &reg_read_slotId) != XDE_NO_ERROR)
		{
			return NULL;
		}
		if (slotId == ANY_SLOT_ID_NUM || reg_read_slotId == (uint32_t)slotId)
		{
			return handle; // 找到handle了
		}
		// 不是这个，关闭handle
		if (xdmav2_handle_close(&handle) != XDE_NO_ERROR)
		{
			return NULL;
		}
	}
	return NULL; // 没找到
}

XdmaErrorCode_t xdma_get_card_slots(int32_t* const slotIdList, int32_t* const slotNumber) {
	Err_Check_ptr(slotIdList);
	Err_Check_ptr(slotNumber);

	uint32_t dev_num = 0;
	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructDevInfo dev_info;
	StructFileOperater user_file_opt;
	std::string path;
	uint32_t slot_id = 0;
	// 扫描设备个数
	Err_Check_func(err, xdmav2_dev_scan, &dev_num);
	if (dev_num == 0)
	{
		// 不对 slotIdList 做清空处理，因为不知道数组大小
		*slotNumber = dev_num;
		return XDE_NO_ERROR;
	}
	// 取出所有的槽位号
	for (uint32_t dev_index = 0; dev_index < dev_num; dev_index++)
	{
		// 获取设备路径
		Err_Check_func(err, xdmav2_hub_path_tryget_byindex, dev_index, path);
		// 打开control
		Err_Check_func(err, xdmav2_file_open_type, path, XDMA_FILE_USER, user_file_opt);
		// 获取传输模式
		Err_Check_func(err, xdmav2_file_reg_read_word, user_file_opt, 0, &slot_id);
		// 关闭control
		Err_Check_func(err, xdmav2_pcie_file_close, user_file_opt);
		slotIdList[dev_index] = slot_id;
	}

	*slotNumber = dev_num;
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_close(const XdmaHandle handle) {
	Err_Check_ptr(handle);

	StructXdmaHandle* handle_struct = (StructXdmaHandle*)handle;
	XdmaErrorCode_t err = XDE_NO_ERROR;
	Err_Check_func(err, xdmav2_hub_handle_remove, handle_struct);
	// 清理释放
	for (size_t file_type = 0; file_type < XDMA_FILES_HANDLE_NUM; file_type++)
	{
		if (handle_struct->files_opt.list[file_type].file_handle != NULL)
		{
			Err_Check_func(err, xdmav2_pcie_file_close, handle_struct->files_opt.list[file_type]);
		}
	}
	delete handle;
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_get_dev_info(const XdmaHandle handle, XdmaInfo* const deviceInfo) {
	Err_Check_ptr(handle);
	Err_Check_ptr(deviceInfo);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)handle;
	uint32_t slot_id = 0;
	Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user, 0, &slot_id);
	deviceInfo->isStreamMode = handle_struct->xdma_info.isStreamMode;
	deviceInfo->deviceId = handle_struct->xdma_info.deviceId;
	deviceInfo->vendorId = handle_struct->xdma_info.vendorId;
	deviceInfo->slotId = slot_id;
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_reg_read(const XdmaHandle handle, const uint32_t addr, uint32_t* const data) {
	Err_Check_ptr(handle);
	Err_Check_ptr(data);
	XdmaErrorCode_t err = XDE_NO_ERROR;
	Err_Check_func(err, xdmav2_handle_reg_read, handle, addr, data);
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_reg_write(const XdmaHandle handle, const uint32_t addr, const uint32_t data) {
	Err_Check_ptr(handle);
	XdmaErrorCode_t err = XDE_NO_ERROR;
	Err_Check_func(err, xdmav2_handle_reg_write, handle, addr, data);
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_stream_open(const XdmaHandle handle, const DMA_DIR stream_dir, const uint32_t dma_ch_id) {
	Err_Check_ptr(handle);
	Err_Check_DMAChannel(dma_ch_id);

	StructXdmaHandle* handle_struct = (StructXdmaHandle*)handle;
	XdmaErrorCode_t err = XDE_NO_ERROR;
	std::string path;
	Err_Check_func(err, xdmav2_hub_regist_path_tryget, handle_struct, path);
	// 打开所有文件 handle
	if (stream_dir == DMA_C2H && handle_struct->files_opt.body.file_opt_c2h[dma_ch_id].file_handle == NULL && dma_ch_id < handle_struct->xdma_info.c2hChannelNum)
	{
		Err_Check_func(err, xdmav2_file_open_type, path, (EnumXdmaFileType)(XDMA_FILE_C2H_0 + dma_ch_id), handle_struct->files_opt.body.file_opt_c2h[dma_ch_id]);
	}
	else if(handle_struct->files_opt.body.file_opt_h2c[dma_ch_id].file_handle == NULL && dma_ch_id < handle_struct->xdma_info.h2cChannelNum)
	{
		Err_Check_func(err, xdmav2_file_open_type, path, (EnumXdmaFileType)(XDMA_FILE_H2C_0 + dma_ch_id), handle_struct->files_opt.body.file_opt_h2c[dma_ch_id]);
	}
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_stream_write(const XdmaHandle handle, const uint32_t dma_ch_id, void* const buffer, const uint32_t wr_size, const uint32_t timeout, uint32_t* const actual_wr_size) {
	Err_Check_ptr(handle);
	Err_Check_DMAChannel(dma_ch_id);
	Err_Check_ptr(buffer);
	Err_Check_ptr(actual_wr_size);
	(timeout);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)handle;
	Err_Check_func(err, xdmav2_pcie_file_write_stream, handle_struct->files_opt.body.file_opt_h2c[dma_ch_id], (uint8_t*)buffer, wr_size, actual_wr_size);
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_stream_read(const XdmaHandle handle, const uint32_t dma_ch_id, void* const buffer, const uint32_t rd_size, const uint32_t timeout, uint32_t* const actual_rd_size) {
	Err_Check_ptr(handle);
	Err_Check_DMAChannel(dma_ch_id);
	Err_Check_ptr(buffer);
	Err_Check_ptr(actual_rd_size);
	(timeout);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)handle;
	Err_Check_func(err, xdmav2_pcie_file_read_stream, handle_struct->files_opt.body.file_opt_c2h[dma_ch_id], (uint8_t*)buffer, rd_size, actual_rd_size);
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_stream_close(const XdmaHandle handle, const DMA_DIR stream_dir, const uint32_t dma_ch_id) {
	Err_Check_ptr(handle);
	Err_Check_DMAChannel(dma_ch_id);

	StructXdmaHandle* handle_struct = (StructXdmaHandle*)handle;
	XdmaErrorCode_t err = XDE_NO_ERROR;
	// 打开所有文件 handle
	if (stream_dir == DMA_C2H && handle_struct->files_opt.body.file_opt_c2h[dma_ch_id].file_handle != NULL)
	{
		Err_Check_func(err, xdmav2_pcie_file_close, handle_struct->files_opt.body.file_opt_c2h[dma_ch_id]);
	}
	else if (handle_struct->files_opt.body.file_opt_h2c[dma_ch_id].file_handle != NULL)
	{
		Err_Check_func(err, xdmav2_pcie_file_close, handle_struct->files_opt.body.file_opt_h2c[dma_ch_id]);
	}
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_mmap_open(const XdmaHandle handle, const DMA_DIR mmap_dir, const uint32_t dma_ch_id) {
	Err_Check_ptr(handle);
	Err_Check_DMAChannel(dma_ch_id);

	StructXdmaHandle* handle_struct = (StructXdmaHandle*)handle;
	XdmaErrorCode_t err = XDE_NO_ERROR;
	std::string path;
	Err_Check_func(err, xdmav2_hub_regist_path_tryget, handle_struct, path);
	// 打开所有文件 handle
	if (mmap_dir == DMA_C2H && handle_struct->files_opt.body.file_opt_c2h[dma_ch_id].file_handle == NULL && dma_ch_id < handle_struct->xdma_info.c2hChannelNum)
	{
		Err_Check_func(err, xdmav2_file_open_type, path, (EnumXdmaFileType)(XDMA_FILE_C2H_0 + dma_ch_id), handle_struct->files_opt.body.file_opt_c2h[dma_ch_id]);
	}
	else if (handle_struct->files_opt.body.file_opt_h2c[dma_ch_id].file_handle == NULL && dma_ch_id < handle_struct->xdma_info.h2cChannelNum)
	{
		Err_Check_func(err, xdmav2_file_open_type, path, (EnumXdmaFileType)(XDMA_FILE_H2C_0 + dma_ch_id), handle_struct->files_opt.body.file_opt_h2c[dma_ch_id]);
	}
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_mmap_read(const XdmaHandle handle, const uint32_t dma_ch_id, void* const pUserBuf, const uint32_t offset, const uint32_t length, uint32_t* const pnActualBytesRead) {
	Err_Check_ptr(handle);
	Err_Check_DMAChannel(dma_ch_id);
	Err_Check_ptr(pUserBuf);
	Err_Check_ptr(pnActualBytesRead);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)handle;
	Err_Check_func(err, xdmav2_pcie_file_read_addr, handle_struct->files_opt.body.file_opt_c2h[dma_ch_id], offset, (uint8_t*)pUserBuf, length, pnActualBytesRead);
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_mmap_write(const XdmaHandle handle, const uint32_t dma_ch_id, void* const pUserBuf, const uint32_t offset, const uint32_t length, uint32_t* const pnActualBytesWriten) {
	Err_Check_ptr(handle);
	Err_Check_DMAChannel(dma_ch_id);
	Err_Check_ptr(pUserBuf);
	Err_Check_ptr(pnActualBytesWriten);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)handle;
	Err_Check_func(err, xdmav2_pcie_file_write_addr, handle_struct->files_opt.body.file_opt_h2c[dma_ch_id], offset, (uint8_t*)pUserBuf, length, pnActualBytesWriten);
	return XDE_NO_ERROR;
}

XdmaErrorCode_t xdma_mmap_close(const XdmaHandle handle, const DMA_DIR mmap_dir, const uint32_t dma_ch_id) {
	Err_Check_ptr(handle);
	Err_Check_DMAChannel(dma_ch_id);

	StructXdmaHandle* handle_struct = (StructXdmaHandle*)handle;
	XdmaErrorCode_t err = XDE_NO_ERROR;
	// 打开所有文件 handle
	if (mmap_dir == DMA_C2H && handle_struct->files_opt.body.file_opt_c2h[dma_ch_id].file_handle != NULL)
	{
		Err_Check_func(err, xdmav2_pcie_file_close, handle_struct->files_opt.body.file_opt_c2h[dma_ch_id]);
	}
	else if (handle_struct->files_opt.body.file_opt_h2c[dma_ch_id].file_handle != NULL)
	{
		Err_Check_func(err, xdmav2_pcie_file_close, handle_struct->files_opt.body.file_opt_h2c[dma_ch_id]);
	}
	return XDE_NO_ERROR;
}
