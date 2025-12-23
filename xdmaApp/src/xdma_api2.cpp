#include <cstring>

#ifndef XDMA_V2_EXPORT
#define XDMA_V2_EXPORT
#endif // !XDMA_V2_EXPORT

#include "xdma_api2.h"
#include "xdma_api2_platform.h"
#include "xdma_api2_tool.h"
#include "xdma_api2_error.h"
#include "xdma_api2_hub.h"
#include "xdma_api2_ip.h"

// 配置回调的打印
void xdmav2_config_log(void (*const log_func)(char* string, int len)) {
	log_print = log_func;
}

// 配置寄存器追踪打印
void xdmav2_config_reg_trace(const bool is_trace_reg){
	log_is_trace_reg = is_trace_reg;
}

// 扫描获取可用的pcie设备个数
XdmaErrorCode_t xdmav2_dev_scan(uint32_t* const pdev_num) {
	Err_Check_ptr(pdev_num);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	std::vector<pXdmaHandle_t> lost_handle; // 失效句柄集合
	std::vector<std::string> basepath_vector;
	std::string path;
	// 获取接口地址列表
	Err_Check_func(err, xdmav2_pcie_basepath_getlist, basepath_vector);
	// 更新注册信息
	xdmav2_hub_path_update(basepath_vector, lost_handle);
	// 清理失效句柄
	size_t lost_handle_num = lost_handle.size();
	for (size_t i = 0; i < lost_handle_num; i++)
	{
		Err_Check_func(err, xdmav2_handle_close, &lost_handle[i]);
	}
	// 赋值扫描到的设备个数
	*pdev_num = (uint32_t)basepath_vector.size();
	return XDE_NO_ERROR;
}

// 获取扫描的pcie列表的指定位置信息
XdmaErrorCode_t xdmav2_dev_info_read(const uint32_t dev_index, StructDevInfo* const pdev_info) {
	Err_Check_ptr(pdev_info);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	std::string path;
	StructFileOperater control_file_opt;
	StructDevInfo info = {};
	// 获取设备路径
	Err_Check_func(err, xdmav2_hub_path_tryget_byindex, dev_index, path);
	// 获取设备ID
	Err_Check_func(err, xdmav2_pcie_get_device_id, path, &info.deviceId);
	// 获取厂商ID
	Err_Check_func(err, xdmav2_pcie_get_vendor_id, path, &info.vendorId);
	// 打开control
	Err_Check_func(err, xdmav2_file_open_type, path, XDMA_FILE_CONTROL, control_file_opt);
	// 获取传输模式
	Err_Check_func(err, xdmav2_mode_get, control_file_opt, &info.isStreamMode);
	// 获取读通道个数
	Err_Check_func(err, xdmav2_ch_num_get, control_file_opt, true, &info.c2hChannelNum);
	// 获取写通道个数
	Err_Check_func(err, xdmav2_ch_num_get, control_file_opt, false, &info.h2cChannelNum);
	// 关闭control
	Err_Check_func(err, xdmav2_pcie_file_close, control_file_opt);
	// 赋值
	*pdev_info = info;
	return XDE_NO_ERROR;
}

// 打开指定的pcie设备，初始化相关资源,当uuid未初始化或设备uuid重复时，使用index来查看
XdmaErrorCode_t xdmav2_handle_open(const uint32_t dev_index, pXdmaHandle_t* const pxdma_handle) {
	Err_Check_ptr(pxdma_handle);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle handle_struct = {};
	bool is_reentry = false;
	std::string path;
	// 获取设备路径
	Err_Check_func(err, xdmav2_hub_path_tryget_byindex, dev_index, path);
	// 检查重入
	is_reentry = xdmav2_hub_path_is_already_register(path);
	Err_Check_Reentry(is_reentry);
	// 打开control 这个一定存在
	Err_Check_func(err, xdmav2_file_open_type, path, XDMA_FILE_CONTROL, handle_struct.files_opt.list[XDMA_FILE_CONTROL]);
	// 获取PCIE信息
	Err_Check_func(err, xdmav2_dev_info_read, dev_index, &handle_struct.xdma_info);
	// 打开所有文件 handle
	Err_Check_func(err, xdmav2_all_file_open, &handle_struct, path);
	// 选择dma代码段模式
	Err_Check_func(err, xdmav2_handle_dma_config, &handle_struct, DMA_MODE_RAW_DEFAULT, NULL);

	StructXdmaHandle* phandle_struct = new StructXdmaHandle();
	// handle注册
	err = xdmav2_hub_handle_regist(path, phandle_struct);
	if (err != XDE_NO_ERROR)
	{
		delete phandle_struct;
		return err;
	}
	memcpy(phandle_struct, &handle_struct, sizeof(handle_struct));

	*pxdma_handle = phandle_struct;
	return XDE_NO_ERROR;
}

// 释放设备操作句柄资源
XdmaErrorCode_t xdmav2_handle_close(pXdmaHandle_t* const pxdma_handle) {
	Err_Check_ptr(pxdma_handle);
	Err_Check_Reentry(NULL == *pxdma_handle);

	StructXdmaHandle* handle_struct = (StructXdmaHandle*)*pxdma_handle;
	XdmaErrorCode_t err = XDE_NO_ERROR;
	Err_Check_func(err, xdmav2_hub_handle_remove, handle_struct);
	// 清理释放
	for (auto & file_opt : handle_struct->files_opt.list)
	{
		if (file_opt.file_handle != NULL)
		{
			Err_Check_func(err, xdmav2_pcie_file_close, file_opt);
		}
	}
	delete *pxdma_handle; // 释放

	*pxdma_handle = NULL;
	return XDE_NO_ERROR;
}

// 读寄存器
XdmaErrorCode_t xdmav2_handle_reg_read(const pXdmaHandle_t xdma_handle, const uint32_t reg_read_addr, uint32_t* const preg_read_data) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(preg_read_data);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user, reg_read_addr, preg_read_data);
	// 是否跟踪寄存器读写
	if (log_is_trace_reg)
	{
		print_info("reg_read_addr=0x%X,reg_read_data=0x%X", reg_read_addr, *preg_read_data);
	}
	return XDE_NO_ERROR;
}

// 写寄存器
XdmaErrorCode_t xdmav2_handle_reg_write(const pXdmaHandle_t xdma_handle, const uint32_t reg_write_addr, const uint32_t reg_write_data) {
	Err_Check_ptr(xdma_handle);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	Err_Check_func(err, xdmav2_file_reg_write_word, handle_struct->files_opt.body.file_opt_user, reg_write_addr, reg_write_data);
	// 是否跟踪寄存器读写
	if (log_is_trace_reg)
	{
		print_info("reg_write_addr=0x%X,reg_write_data=0x%X", reg_write_addr, reg_write_data);
	}
	return XDE_NO_ERROR;
}

// 配置dma模式，直接读写，使用mmap ip管理的读写
XDMA_V2_API XdmaErrorCode_t xdmav2_handle_dma_config(const pXdmaHandle_t xdma_handle, const EnumDmaMode dma_mode, const void* mode_config) {
	Err_Check_ptr(xdma_handle);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	switch (dma_mode)
	{
	case DMA_MODE_RAW_DEFAULT:
		if (handle_struct->xdma_info.isStreamMode)
		{
			handle_struct->dma_read_func = xdmav2_file_dma_stream_read;
			handle_struct->dma_write_func = xdmav2_file_dma_stream_write;
		}
		else
		{
			handle_struct->dma_read_func = xdmav2_file_dma_mmap_read;
			handle_struct->dma_write_func = xdmav2_file_dma_mmap_write;
		}
		break;

	case DMA_MODE_MMAP_V1:
		if (!handle_struct->xdma_info.isStreamMode)
		{
			if (handle_struct->mmap_ip_v1_list == nullptr)
			{
				handle_struct->mmap_ip_v1_list = new std::vector<StructDDRMmapIPv1>;
			}
			Err_Check_func(err, xdmav2_ip_ddr_mmap_v1_init, xdma_handle, (StructDmaModeMmapV1*)mode_config);
			handle_struct->dma_read_func = xdmav2_ip_ddr_mmap_v1_read;
		}
		break;

	case DMA_MODE_DDR_MULTI_CH_V1:
		if (!handle_struct->xdma_info.isStreamMode)
		{
			if (handle_struct->ddr_multi_ch_v1_c2h_list == nullptr)
			{
				handle_struct->ddr_multi_ch_v1_c2h_list = new std::vector<StructDDRMultiChV1>;
			}
			if (handle_struct->ddr_multi_ch_v1_h2c_list == nullptr)
			{
				handle_struct->ddr_multi_ch_v1_h2c_list = new std::vector<StructDDRMultiChV1>;
			}
			Err_Check_func(err, xdmav2_ip_ddr_multi_ch_v1_init, xdma_handle, (StructDmaModeMultiChV1*)mode_config);
			handle_struct->dma_read_func = xdmav2_ip_ddr_multi_ch_v1_read;
			handle_struct->dma_write_func = xdmav2_ip_ddr_multi_ch_v1_write;
		}
		break;

	default:
		Err_Return_UnknowEnum(dma_mode);
	}
	return XDE_NO_ERROR;
}

// dma读大量数据
XdmaErrorCode_t xdmav2_handle_dma_read(const pXdmaHandle_t xdma_handle, const uint32_t addr_or_ch, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count) {
	Err_Check_ptr(xdma_handle);
	return ((StructXdmaHandle*)xdma_handle)->dma_read_func(xdma_handle, addr_or_ch, pread_buffer, data_offset, data_len, pactual_read_count);
}

// dma写大量数据
XdmaErrorCode_t xdmav2_handle_dma_write(const pXdmaHandle_t xdma_handle, const uint32_t addr_or_ch, uint8_t* const pwrite_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_write_count) {
	Err_Check_ptr(xdma_handle);
	return ((StructXdmaHandle*)xdma_handle)->dma_write_func(xdma_handle, addr_or_ch, pwrite_buffer, data_offset, data_len, pactual_write_count);
}