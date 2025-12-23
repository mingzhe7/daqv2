#include <thread>
#include "xdma_api2_ip.h"
#include "xdma_api2_error.h"
#include "xdma_api2_tool.h"
#include "xdma_api2_platform.h"

XdmaErrorCode_t xdmav2_ip_ddr_mmap_v1_block_num_read(const pXdmaHandle_t xdma_handle, const uint32_t mmap_buffer_ch, uint32_t* const block_count, uint32_t* const used_block_num) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(block_count);
	Err_Check_ptr(used_block_num);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	if (handle_struct->mmap_ip_v1_list->size() <= mmap_buffer_ch)
	{
		return XDE_MMAP_CHANNEL_OUT_OF_RANGE;
	}
	const StructDDRMmapIPv1* pmmap_ip_v1 = &(handle_struct->mmap_ip_v1_list->at(mmap_buffer_ch));
	// 获取block已使用的数量
	Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user,
		pmmap_ip_v1->ch_ro_addr_avail_block_num, used_block_num);
	// 获取block的总量
	*block_count = StructDDRMmapIPv1::BLOCK_NUM;
	return XDE_NO_ERROR;
}

// dma的一种mmap ip管理模式的初始化，配置ip
XdmaErrorCode_t xdmav2_ip_ddr_mmap_v1_init(const pXdmaHandle_t xdma_handle, StructDmaModeMmapV1* const mode_config) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(mode_config);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	handle_struct->mmap_ip_v1_list->clear();
	const uint32_t mmap_size = mode_config->DDRSize / mode_config->ChannelNum;
	const uint32_t block_size = mmap_size / StructDDRMmapIPv1::BLOCK_NUM;
	// 配置所有的mmap，添加所有的选项
	for (uint32_t mmap_index = 0; mmap_index < mode_config->ChannelNum; mmap_index++)
	{
		StructDDRMmapIPv1 mmap_ip_v1;
		mmap_ip_v1.ch_block_index = 0;
		mmap_ip_v1.ch_block_read_offset = 0;
		mmap_ip_v1.ch_block_size = block_size;
		mmap_ip_v1.ch_ddr_start_addr = mode_config->DDRAddrOffset + mmap_size * mmap_index;
		mmap_ip_v1.ch_ro_addr_current_block_data_len = StructDDRMmapIPv1::ROADDR_CURRENT_BLOCK_DATA_LEN + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index;
		mmap_ip_v1.ch_wo_addr_switch_block = StructDDRMmapIPv1::RWADDR_SWITCH_BLOCK + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index;
		mmap_ip_v1.ch_ro_addr_avail_block_num = StructDDRMmapIPv1::ROADDR_AVAIL_BLOCK_NUM + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index;
		// 不使能
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMmapIPv1::RWADDR_ENABLE + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index,
			0);
		// mmap 起始地址
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMmapIPv1::RWADDR_START_ADDR + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index,
			mmap_ip_v1.ch_ddr_start_addr);
		// mmap 结束地址
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMmapIPv1::RWADDR_END_ADDR + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index,
			mmap_ip_v1.ch_ddr_start_addr + mmap_size - 1);
		// block 大小
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMmapIPv1::RWADDR_BLOCK_SIZE + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index,
			mmap_ip_v1.ch_block_size);
		// block 个数
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMmapIPv1::RWADDR_BLOCK_NUM + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index,
			StructDDRMmapIPv1::BLOCK_NUM);
		// max 突发连续周期数
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMmapIPv1::RWADDR_MAX_RWBUST + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index,
			StructDDRMmapIPv1::MAX_RWBUST);
		// min 突发连续周期数
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMmapIPv1::RWADDR_MIN_RWBUST + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index,
			StructDDRMmapIPv1::MIN_RWBUST);
		// block 超时
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMmapIPv1::RWADDR_BLOCK_TIMEOUT + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index,
			StructDDRMmapIPv1::BLOCK_TIMEOUT);
		handle_struct->mmap_ip_v1_list->emplace_back(mmap_ip_v1);
	}
	// mmap 读地址和fpga写地址同步为起始地址，参数配置生效
	// TODO:现无法控制复位信号，设置为当使能的时候让配置的参数生效或是即时生效
	// 开始让ip正常工作
	for (uint32_t mmap_index = 0; mmap_index < mode_config->ChannelNum; mmap_index++)
	{
		// 使能
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMmapIPv1::RWADDR_ENABLE + StructDDRMmapIPv1::BASE_ADDR_NEXT_OFFSET * mmap_index,
			1);
	}
	// 配置获取block的函数
	mode_config->block_num_read = xdmav2_ip_ddr_mmap_v1_block_num_read;
	return XDE_NO_ERROR;
}

// dma读，mmap ip管理的一种
XdmaErrorCode_t xdmav2_ip_ddr_mmap_v1_read(const pXdmaHandle_t xdma_handle, const uint32_t mmap_buffer_ch, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(pread_buffer);
	Err_Check_ptr(pactual_read_count);
	
	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	if (handle_struct->mmap_ip_v1_list->size() <= mmap_buffer_ch)
	{
		return XDE_MMAP_CHANNEL_OUT_OF_RANGE;
	}
	StructDDRMmapIPv1* pmmap_ip_v1 = &(handle_struct->mmap_ip_v1_list->at(mmap_buffer_ch));
	uint32_t last_to_read = data_len;
	uint32_t current_block_data_len = 0;
	uint32_t current_avail_block_num = 0;
	uint32_t current_read_len = 0;
	uint32_t current_actual_read_len = 0;
	while (last_to_read > 0)
	{
		// 获取数据个数
		Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user,
			pmmap_ip_v1->ch_ro_addr_avail_block_num, &current_avail_block_num);
		if (current_avail_block_num <= 0)
		{
			break;
		}
		// 获取数据量
		Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user,
			pmmap_ip_v1->ch_ro_addr_current_block_data_len, &current_block_data_len);
		if (current_block_data_len <= 0)
		{
			break;
		}
		if (current_block_data_len > pmmap_ip_v1->ch_block_size)
		{
			print_error("ip DDRMmapIPv1的block读取大小(%u)大于block分配的大小(%u)", current_block_data_len, pmmap_ip_v1->ch_block_size);
			return XDE_IP_ERROR;
		}
		// 计算读取数据量
		if (pmmap_ip_v1->ch_block_read_offset < current_block_data_len)
		{
			// 数据长度检查
			if (current_block_data_len - pmmap_ip_v1->ch_block_read_offset > last_to_read)
			{
				current_read_len = last_to_read;
			}
			else
			{
				current_read_len = current_block_data_len - pmmap_ip_v1->ch_block_read_offset;
			}
			//dma长度约束
			if (current_read_len > handle_struct->files_opt.body.file_opt_c2h[0].MAX_RW_LEN)
			{
				current_read_len = handle_struct->files_opt.body.file_opt_c2h[0].MAX_RW_LEN;
			}
			// 有数据，读数据
			Err_Check_func(err, xdmav2_pcie_file_read_addr, handle_struct->files_opt.body.file_opt_c2h[0],
				pmmap_ip_v1->ch_ddr_start_addr + pmmap_ip_v1->ch_block_read_offset + pmmap_ip_v1->ch_block_index * pmmap_ip_v1->ch_block_size,
				pread_buffer + data_offset + data_len - last_to_read,
				current_read_len, &current_actual_read_len);
			// 数据长度校验
			Err_Check_ReadLen(xdmav2_pcie_file_read_addr, current_read_len, current_actual_read_len);
			last_to_read -= current_actual_read_len;
			pmmap_ip_v1->ch_block_read_offset += current_actual_read_len;
		}
		// 切换block
		if (pmmap_ip_v1->ch_block_read_offset >= current_block_data_len)
		{
			pmmap_ip_v1->ch_block_read_offset = 0;
			pmmap_ip_v1->ch_block_index = (pmmap_ip_v1->ch_block_index + 1) % pmmap_ip_v1->BLOCK_NUM;
			Err_Check_func(err, xdmav2_file_reg_write_word, handle_struct->files_opt.body.file_opt_user,
				pmmap_ip_v1->ch_wo_addr_switch_block, 1);
		}
	}

	*pactual_read_count = data_len - last_to_read;
	return XDE_NO_ERROR;
}

// 初始化读写的空间
XdmaErrorCode_t xdmav2_ip_ddr_multi_ch_v1_init(const pXdmaHandle_t xdma_handle, StructDmaModeMultiChV1* const mode_config) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(mode_config);

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	handle_struct->ddr_multi_ch_v1_c2h_list->clear();
	handle_struct->ddr_multi_ch_v1_h2c_list->clear();
	// c2h初始化
	for (uint32_t ch_index = 0; ch_index < mode_config->C2HChannelNum; ch_index++)
	{
		StructDDRMultiChV1 multiChV1C2H;
		multiChV1C2H.c2h_block_read_offset = 0;
		multiChV1C2H.c2h_wo_addr_switch_block = StructDDRMultiChV1::WOADDR_C2H_SWITCH_BLOCK + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index;
		multiChV1C2H.c2h_ro_addr_current_block_data_len = StructDDRMultiChV1::ROADDR_C2H_CURRENT_BLOCK_DATA_LEN + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index;
		multiChV1C2H.c2h_ro_addr_avail_block_num = StructDDRMultiChV1::ROADDR_C2H_AVAIL_BLOCK_NUM + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index;
		multiChV1C2H.c2h_ro_addr_current_block_ddr_addr = StructDDRMultiChV1::ROADDR_C2H_CURRENT_BLOCK_DDR_ADDR + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index;
		if (mode_config->C2HTrySyncConfig)
		{
			uint32_t c2h_channel_block_size = 0;
			// 获取分区大小
			Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user,
				StructDDRMultiChV1::RWADDR_C2H_BLOCK_SIZE + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
				&c2h_channel_block_size);
			multiChV1C2H.c2h_block_size = c2h_channel_block_size;
		}
		else
		{
			const uint32_t c2h_channel_ddr_size = mode_config->C2HDDRSize / mode_config->C2HChannelNum;
			multiChV1C2H.c2h_block_size = c2h_channel_ddr_size / StructDDRMultiChV1::C2H_BLOCK_NUM;
			// 失能
			Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
				StructDDRMultiChV1::RWADDR_C2H_ENABLE + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
				0);
			// 配置起始地址
			Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
				StructDDRMultiChV1::RWADDR_C2H_DDR_START_ADDR + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
				mode_config->C2HDDRAddrOffset + c2h_channel_ddr_size * ch_index);
			// 配置结束地址
			Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
				StructDDRMultiChV1::RWADDR_C2H_DDR_END_ADDR + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
				mode_config->C2HDDRAddrOffset + c2h_channel_ddr_size * ch_index + c2h_channel_ddr_size - 1);
			// 配置分区大小
			Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
				StructDDRMultiChV1::RWADDR_C2H_BLOCK_SIZE + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
				multiChV1C2H.c2h_block_size);
			// 配置分区个数
			Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
				StructDDRMultiChV1::RWADDR_C2H_BLOCK_NUM + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
				StructDDRMultiChV1::C2H_BLOCK_NUM);
			// 配置分区超时
			Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
				StructDDRMultiChV1::RWADDR_C2H_DDR_TIMEOUT + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
				StructDDRMultiChV1::C2H_BLOCK_TIMEOUT);
		}
		// 使能
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMultiChV1::RWADDR_C2H_ENABLE + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
			1);
		// 添加配置
		handle_struct->ddr_multi_ch_v1_c2h_list->emplace_back(multiChV1C2H);
	}
	// h2c初始化
	for (uint32_t ch_index = 0; ch_index < mode_config->H2CChannelNum; ch_index++)
	{
		StructDDRMultiChV1 multiChV1H2C;
		multiChV1H2C.h2c_ddr_size = mode_config->H2CDDRSize / mode_config->H2CChannelNum;
		multiChV1H2C.h2c_ddr_head_addr = mode_config->H2CDDRAddrOffset + multiChV1H2C.h2c_ddr_size * ch_index;
		multiChV1H2C.h2c_block_size = multiChV1H2C.h2c_ddr_size / StructDDRMultiChV1::H2C_BLOCK_NUM;
		multiChV1H2C.h2c_wo_addr_ddr_data_start_addr = StructDDRMultiChV1::WOADDR_H2C_DDR_DATA_START_ADDR + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index;
		multiChV1H2C.h2c_wo_addr_ddr_data_size = StructDDRMultiChV1::WOADDR_H2C_DDR_DATA_SIZE + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index;
		multiChV1H2C.h2c_wo_addr_send_data = StructDDRMultiChV1::WOADDR_H2C_DDR_SEND_DATA + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index;
		multiChV1H2C.h2c_ro_addr_current_ddr_process_addr = StructDDRMultiChV1::ROADDR_H2C_CURRENT_DDR_PROCESS_ADDR + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index;
		multiChV1H2C.h2c_ro_addr_wait_process_num = StructDDRMultiChV1::ROADDR_H2C_WAIT_PROCESS_NUM + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index;
		// 失能
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMultiChV1::RWADDR_H2C_ENABLE + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
			0);
		// 配置ddr写超时
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMultiChV1::RWADDR_H2C_DDR_TIMEOUT + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
			StructDDRMultiChV1::H2C_ONE_SEND_TIMEOUT);
		// 使能
		Err_Check_func(err, xdmav2_file_reg_write_word_check, handle_struct->files_opt.body.file_opt_user,
			StructDDRMultiChV1::RWADDR_H2C_ENABLE + StructDDRMultiChV1::BASE_ADDR_NEXT_OFFSET * ch_index,
			1);
		// 添加配置
		handle_struct->ddr_multi_ch_v1_h2c_list->emplace_back(multiChV1H2C);
	}

	return XDE_NO_ERROR;
}

// 读操作
XdmaErrorCode_t xdmav2_ip_ddr_multi_ch_v1_read(const pXdmaHandle_t xdma_handle, const uint32_t mmap_buffer_ch, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(pread_buffer);
	Err_Check_ptr(pactual_read_count);
	*pactual_read_count = 0;

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	if (handle_struct->ddr_multi_ch_v1_c2h_list->size() <= mmap_buffer_ch)
	{
		return XDE_MMAP_CHANNEL_OUT_OF_RANGE;
	}
	StructDDRMultiChV1* pmulti_ch_v1_c2h = &(handle_struct->ddr_multi_ch_v1_c2h_list->at(mmap_buffer_ch));
	uint32_t last_to_read = data_len;
	uint32_t current_block_data_len = 0;
	uint32_t current_avail_block_num = 0;
	uint32_t current_read_len = 0;
	uint32_t current_actual_read_len = 0;
	while (last_to_read > 0)
	{
		// 获取数据个数
		Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user,
			pmulti_ch_v1_c2h->c2h_ro_addr_avail_block_num, &current_avail_block_num);
		if (current_avail_block_num <= 0)
		{
			break;
		}
		// 获取数据量
		Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user,
			pmulti_ch_v1_c2h->c2h_ro_addr_current_block_data_len, &current_block_data_len);
		if (current_block_data_len <= 0)
		{
			break;
		}
		if (current_block_data_len > pmulti_ch_v1_c2h->c2h_block_size)
		{
			print_error("ip DDRMmapIPv1的block读取大小(%u)大于block分配的大小(%u)", current_block_data_len, pmulti_ch_v1_c2h->c2h_block_size);
			return XDE_IP_ERROR;
		}
		// 计算读取数据量
		if (pmulti_ch_v1_c2h->c2h_block_read_offset < current_block_data_len)
		{
			// 获取地址
			if (pmulti_ch_v1_c2h->c2h_block_read_offset == 0)
			{
				Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user,
					pmulti_ch_v1_c2h->c2h_ro_addr_current_block_ddr_addr, &pmulti_ch_v1_c2h->c2h_current_block_addr);
			}
			// 数据长度检查
			if (current_block_data_len - pmulti_ch_v1_c2h->c2h_block_read_offset > last_to_read)
			{
				current_read_len = last_to_read;
			}
			else
			{
				current_read_len = current_block_data_len - pmulti_ch_v1_c2h->c2h_block_read_offset;
			}
			//dma长度约束
			if (current_read_len > handle_struct->files_opt.body.file_opt_c2h[0].MAX_RW_LEN)
			{
				current_read_len = handle_struct->files_opt.body.file_opt_c2h[0].MAX_RW_LEN;
			}
			// 有数据，读数据
			Err_Check_func(err, xdmav2_pcie_file_read_addr, handle_struct->files_opt.body.file_opt_c2h[0],
				pmulti_ch_v1_c2h->c2h_current_block_addr + pmulti_ch_v1_c2h->c2h_block_read_offset,
				pread_buffer + data_offset + data_len - last_to_read,
				current_read_len, &current_actual_read_len);
			// 数据长度校验
			Err_Check_ReadLen(xdmav2_pcie_file_read_addr, current_read_len, current_actual_read_len);
			last_to_read -= current_actual_read_len;
			pmulti_ch_v1_c2h->c2h_block_read_offset += current_actual_read_len;
		}
		// 切换block
		if (pmulti_ch_v1_c2h->c2h_block_read_offset >= current_block_data_len)
		{
			pmulti_ch_v1_c2h->c2h_block_read_offset = 0;
			Err_Check_func(err, xdmav2_file_reg_write_word, handle_struct->files_opt.body.file_opt_user,
				pmulti_ch_v1_c2h->c2h_wo_addr_switch_block, 1);
		}
	}

	*pactual_read_count = data_len - last_to_read;
	return XDE_NO_ERROR;
}

// 写操作
XdmaErrorCode_t xdmav2_ip_ddr_multi_ch_v1_write(const pXdmaHandle_t xdma_handle, const uint32_t mmap_buffer_ch, uint8_t* const pwrite_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_write_count) {
	Err_Check_ptr(xdma_handle);
	Err_Check_ptr(pwrite_buffer);
	Err_Check_ptr(pactual_write_count);
	*pactual_write_count = 0;

	XdmaErrorCode_t err = XDE_NO_ERROR;
	StructXdmaHandle* handle_struct = (StructXdmaHandle*)xdma_handle;
	if (handle_struct->ddr_multi_ch_v1_h2c_list->size() <= mmap_buffer_ch)
	{
		return XDE_MMAP_CHANNEL_OUT_OF_RANGE;
	}
	StructDDRMultiChV1* pmulti_ch_v1_h2c = &(handle_struct->ddr_multi_ch_v1_h2c_list->at(mmap_buffer_ch));
	uint32_t last_to_write = data_len;
	uint32_t current_write_len = 0;
	uint32_t current_actual_write_len = 0;
	uint32_t wait_process_num = 0;
	uint32_t current_ddr_process_addr = 0;
	uint32_t ddr_data_write_addr = 0;
	while (last_to_write > 0) {
		// 获取正在处理的块的起始地址
		Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user,
			pmulti_ch_v1_h2c->h2c_ro_addr_current_ddr_process_addr, &current_ddr_process_addr);
		// 获取剩余未处理块个数
		Err_Check_func(err, xdmav2_file_reg_read_word, handle_struct->files_opt.body.file_opt_user,
			pmulti_ch_v1_h2c->h2c_ro_addr_wait_process_num, &wait_process_num);
		// 计算写地址
		if (wait_process_num == 0)
		{
			// 可以从开头开始写
			ddr_data_write_addr = pmulti_ch_v1_h2c->h2c_ddr_head_addr;
		}
		else {
	
			// 计算下一个可写区块的地址
			if (current_ddr_process_addr >= pmulti_ch_v1_h2c->h2c_ddr_head_addr + pmulti_ch_v1_h2c->h2c_ddr_size - pmulti_ch_v1_h2c->h2c_block_size * wait_process_num)
			{
				// 需要从开头往后写
				ddr_data_write_addr = (uint64_t)current_ddr_process_addr + pmulti_ch_v1_h2c->h2c_block_size * wait_process_num - pmulti_ch_v1_h2c->h2c_ddr_size;
			}
			else {
				// 接着往后写
				ddr_data_write_addr = current_ddr_process_addr + pmulti_ch_v1_h2c->h2c_block_size * wait_process_num;
			}
		}
		// 计算写长度
		if (last_to_write > pmulti_ch_v1_h2c->h2c_block_size)
		{
			current_write_len = pmulti_ch_v1_h2c->h2c_block_size;
		}
		else
		{
			current_write_len = last_to_write;
		}
		// 写数据
		Err_Check_func(err, xdmav2_pcie_file_write_addr, handle_struct->files_opt.body.file_opt_h2c[0],
			ddr_data_write_addr,
			pwrite_buffer + data_offset + data_len - last_to_write,
			current_write_len, &current_actual_write_len);
		// 数据长度校验
		Err_Check_WriteLen(xdmav2_pcie_file_write_addr, current_write_len, current_actual_write_len);
		// 发送数据信息
		Err_Check_func(err, xdmav2_file_reg_write_word, handle_struct->files_opt.body.file_opt_user,
			pmulti_ch_v1_h2c->h2c_wo_addr_ddr_data_start_addr, ddr_data_write_addr);
		Err_Check_func(err, xdmav2_file_reg_write_word, handle_struct->files_opt.body.file_opt_user,
			pmulti_ch_v1_h2c->h2c_wo_addr_ddr_data_size, current_write_len);
		Err_Check_func(err, xdmav2_file_reg_write_word, handle_struct->files_opt.body.file_opt_user,
			pmulti_ch_v1_h2c->h2c_wo_addr_send_data, 1);
		last_to_write -= current_actual_write_len;
	}

	*pactual_write_count = data_len - last_to_write;
	return XDE_NO_ERROR;
}