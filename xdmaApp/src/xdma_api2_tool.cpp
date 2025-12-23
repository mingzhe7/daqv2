#include <thread>
#include "xdma_api2_platform.h"
#include "xdma_api2_tool.h"
#include "xdma_api2_error.h"
#include "xdma_api2_ip.h"

// 读user bypass control寄存器
XdmaErrorCode_t xdmav2_file_reg_read_word(StructFileOperater& file_opt, const uint32_t reg_read_addr, uint32_t* const preg_read_data) {
	Err_Check_ptr(preg_read_data);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	constexpr uint32_t len_to_read = 4;
	uint32_t actual_read_len = 0;
	// reg_type 前3个的顺序和 EnumXdmaRegType 枚举的索引保持一致
	Err_Check_RegHandle(XDMA_FILE_NAME_LIST[file_opt.file_type].c_str(), file_opt.file_handle);
	Err_Check_func(err, xdmav2_pcie_file_lite_read, file_opt, reg_read_addr, (uint8_t*)preg_read_data, len_to_read, &actual_read_len);
	Err_Check_ReadLen(xdmav2_pcie_file_lite_read, len_to_read, actual_read_len);
	return XDE_NO_ERROR;
}

// 写user bypass control寄存器
XdmaErrorCode_t xdmav2_file_reg_write_word(StructFileOperater& file_opt, const uint32_t reg_write_addr, const uint32_t reg_write_data) {
	XdmaErrorCode_t err = XDE_NO_ERROR;
	constexpr uint32_t len_to_write = 4;
	uint32_t actual_write_len = 0;
	// reg_type 前3个的顺序和 EnumXdmaRegType 枚举的索引保持一致
	Err_Check_RegHandle(XDMA_FILE_NAME_LIST[file_opt.file_type].c_str(), file_opt.file_handle);
	Err_Check_func(err, xdmav2_pcie_file_lite_write, file_opt, reg_write_addr, (uint8_t*)&reg_write_data, len_to_write, &actual_write_len);
	Err_Check_WriteLen(xdmav2_pcie_file_lite_write, len_to_write, actual_write_len);
	return XDE_NO_ERROR;
}

// 写入并读出校验user bypass control寄存器
XdmaErrorCode_t xdmav2_file_reg_write_word_check(StructFileOperater& file_opt, const uint32_t reg_write_addr, const uint32_t reg_write_data) {
	XdmaErrorCode_t err = XDE_NO_ERROR;
	uint32_t read_data = 0;
	Err_Check_func(err, xdmav2_file_reg_write_word, file_opt, reg_write_addr, reg_write_data);
	Err_Check_func(err, xdmav2_file_reg_read_word, file_opt, reg_write_addr, &read_data);
	if (reg_write_data != read_data)
	{
		print_error("寄存器地址0x%X,写入0x%X,读出0x%X,不匹配", reg_write_addr, reg_write_data, read_data);
		return XDE_REG_WRITE_READ_NOT_MATCH;
	}
	return XDE_NO_ERROR;
}

// 获取xdma的传输类型，是stream还是mmap
XdmaErrorCode_t xdmav2_mode_get(StructFileOperater& file_control_opt, bool* const is_stream) {
	Err_Check_ptr(is_stream);
	if (file_control_opt.file_type != XDMA_FILE_CONTROL)
	{
		return XDE_UNKNOW_ENUM; // 这个不应该发生，在此先返回未知枚举错误
	}

	XdmaErrorCode_t err = XDE_NO_ERROR;
	constexpr uint32_t IDENTIFIER_IS_STREAM_MASK = 0x00008000;
	constexpr uint32_t IDENTIFIER_IS_STREAM = 0x00008000; 	// identifier寄存器的 [15,15]代表 is_stream
	uint32_t reg = 0;
	// 读取control的0位置,h2c_0 engine 的 identifier寄存器, 0x1fc08006
	Err_Check_func(err, xdmav2_file_reg_read_word, file_control_opt, 0, &reg);

	*is_stream = (reg & IDENTIFIER_IS_STREAM_MASK) == IDENTIFIER_IS_STREAM;
	return XDE_NO_ERROR;
}

// 获取xdma的传输通道个数
XdmaErrorCode_t xdmav2_ch_num_get(StructFileOperater& file_control_opt, const bool is_c2h, uint8_t* const ch_num) {
	Err_Check_ptr(ch_num);
	if (file_control_opt.file_type != XDMA_FILE_CONTROL)
	{
		return XDE_UNKNOW_ENUM; // 这个不应该发生，在此先返回未知枚举错误
	}

	constexpr uint64_t BLOCK_OFFSET = 0x1000ul; // h2c block 在0 c2h block 在后
	constexpr uint64_t ENGINE_OFFSET = 0x100ul; // h2c_0 h2c_1 或是 c2h_0 c2h_1之间间隔
	constexpr uint32_t XDMA_ID = 0x1FC00000ul;
	constexpr uint32_t XDMA_ID_MASK = 0xFFF00000UL;
	XdmaErrorCode_t err = XDE_NO_ERROR;
	uint8_t num = 0;
	for (int32_t channel = 0; channel < XDMA_MAX_NUM_CHANNELS; channel++)
	{
		uint32_t reg = 0;
		const uint32_t addr = (is_c2h ? BLOCK_OFFSET : 0) + (channel * ENGINE_OFFSET);
		Err_Check_func(err, xdmav2_file_reg_read_word, file_control_opt, addr, &reg);
		num += (reg & XDMA_ID_MASK) == XDMA_ID ? 1 : 0;
	}

	*ch_num = num;
	return XDE_NO_ERROR;
}

// 打开所有类型的路径，得到文件handle
XdmaErrorCode_t xdmav2_file_open_type(const std::string& xdma_basepath, const EnumXdmaFileType file_type, StructFileOperater& file_opt) {
	XdmaErrorCode_t err = XDE_NO_ERROR;
	std::string file_path(xdma_basepath + XDMA_FILE_NAME_LIST[file_type]);
	Err_Check_func(err, xdmav2_pcie_file_open, file_path, XDMA_FILE_READ_WRITE_MODE_LIST[file_type], file_opt);
	file_opt.file_type = file_type;
	return XDE_NO_ERROR;
}

// dma读 原始mmap模式
XdmaErrorCode_t xdmav2_file_dma_mmap_read(const pXdmaHandle_t xdma_handle, const uint32_t mmap_addr, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(pread_buffer);
	Err_Check_ptr(pactual_read_count);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	uint8_t* buffer = pread_buffer + data_offset;
	// mmap 模式 只需要接1个通道
	Err_Check_DMAChannelHandle(0, handle_struct->files_opt.body.file_opt_c2h[0].file_handle);
	Err_Check_func(err, xdmav2_pcie_file_read_addr, handle_struct->files_opt.body.file_opt_c2h[0], mmap_addr, buffer, data_len, pactual_read_count);
	return XDE_NO_ERROR;
}

// dma读 原始stream模式
XdmaErrorCode_t xdmav2_file_dma_stream_read(const pXdmaHandle_t xdma_handle, const uint32_t stream_ch, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(pread_buffer);
	Err_Check_ptr(pactual_read_count);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	uint8_t* buffer = pread_buffer + data_offset;
	Err_Check_DMAChannel(stream_ch);
	Err_Check_DMAChannelHandle(stream_ch, handle_struct->files_opt.body.file_opt_c2h[stream_ch].file_handle);
	Err_Check_func(err, xdmav2_pcie_file_read_stream, handle_struct->files_opt.body.file_opt_c2h[stream_ch], buffer, data_len, pactual_read_count);
	return XDE_NO_ERROR;
}

// dma写 原始mmap写
XdmaErrorCode_t xdmav2_file_dma_mmap_write(const pXdmaHandle_t xdma_handle, const uint32_t mmap_addr, uint8_t* const pwrite_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_write_count) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(pwrite_buffer);
	Err_Check_ptr(pactual_write_count);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	uint8_t* buffer = pwrite_buffer + data_offset;
	Err_Check_DMAChannelHandle(0, handle_struct->files_opt.body.file_opt_h2c[0].file_handle);
	Err_Check_func(err, xdmav2_pcie_file_write_addr, handle_struct->files_opt.body.file_opt_h2c[0], mmap_addr, buffer, data_len, pactual_write_count);
	return XDE_NO_ERROR;
}

// dma写 原始stream写
XdmaErrorCode_t xdmav2_file_dma_stream_write(const pXdmaHandle_t xdma_handle, const uint32_t stream_ch, uint8_t* const pwrite_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_write_count) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(pwrite_buffer);
	Err_Check_ptr(pactual_write_count);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	uint8_t* buffer = pwrite_buffer + data_offset;
	Err_Check_DMAChannel(stream_ch);
	Err_Check_DMAChannelHandle(stream_ch, handle_struct->files_opt.body.file_opt_h2c[stream_ch].file_handle);
	Err_Check_func(err, xdmav2_pcie_file_write_stream, handle_struct->files_opt.body.file_opt_h2c[stream_ch], buffer, data_len, pactual_write_count);
	return XDE_NO_ERROR;
}

// 打开所有的文件路径
XdmaErrorCode_t xdmav2_all_file_open(const pXdmaHandle_t xdma_handle, const std::string path) {
	Err_Check_ptr(xdma_handle);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	for (size_t file_type = 0; file_type < XDMA_FILES_HANDLE_NUM; file_type++)
	{
		if (handle_struct->files_opt.list[file_type].file_handle != NULL)
		{
			continue; // 已经打开的不再重复打开
		}

		if (file_type == XDMA_FILE_USER)
		{
			// 可能不存在，不影响
			xdmav2_file_open_type(path, (EnumXdmaFileType)file_type, handle_struct->files_opt.list[file_type]);
			// 赋值最大寄存器读写范围
			handle_struct->files_opt.list[file_type].MAX_ADDR = MAX_USER_REG_ADDR_RW_LEN;
		}
		else if (file_type == XDMA_FILE_CONTROL)
		{
			Err_Check_func(err, xdmav2_file_open_type, path, (EnumXdmaFileType)file_type, handle_struct->files_opt.list[file_type]);
		}
		else if (file_type == XDMA_FILE_BYPASS)
		{
			// 可能不存在，不影响
			xdmav2_file_open_type(path, (EnumXdmaFileType)file_type, handle_struct->files_opt.list[file_type]);
		}
		else if (file_type >= XDMA_FILE_EVENT_0 && file_type <= XDMA_FILE_EVENT_15)
		{
			Err_Check_func(err, xdmav2_file_open_type, path, (EnumXdmaFileType)file_type, handle_struct->files_opt.list[file_type]);
		}
		else if (file_type >= XDMA_FILE_H2C_0 && file_type <= XDMA_FILE_H2C_3)
		{
			if ((file_type - XDMA_FILE_H2C_0) >= handle_struct->xdma_info.h2cChannelNum)
			{
				continue; // 不存在的h2c通道不打开
			}
			Err_Check_func(err, xdmav2_file_open_type, path, (EnumXdmaFileType)file_type, handle_struct->files_opt.list[file_type]);
			// 赋值最大读写长度
			if (handle_struct->xdma_info.isStreamMode)
			{
				handle_struct->files_opt.list[file_type].MAX_RW_LEN = MAX_STREAM_DMA_RW_LEN;
			}
			else
			{
				handle_struct->files_opt.list[file_type].MAX_RW_LEN = MAX_MMAP_DMA_RW_LEN;
			}
		}
		else if(file_type >= XDMA_FILE_C2H_0 && file_type <= XDMA_FILE_C2H_3)
		{
			if ((file_type - XDMA_FILE_C2H_0) >= handle_struct->xdma_info.c2hChannelNum)
			{
				continue; // 不存在的c2h通道不打开
			}
			Err_Check_func(err, xdmav2_file_open_type, path, (EnumXdmaFileType)file_type, handle_struct->files_opt.list[file_type]);
			// 赋值最大读写长度
			if (handle_struct->xdma_info.isStreamMode)
			{
				handle_struct->files_opt.list[file_type].MAX_RW_LEN = MAX_STREAM_DMA_RW_LEN;
			}
			else
			{
				handle_struct->files_opt.list[file_type].MAX_RW_LEN = MAX_MMAP_DMA_RW_LEN;
			}
		}
		else
		{
			return XDE_UNKNOW_ENUM;
		}
	}
	return XDE_NO_ERROR;
}