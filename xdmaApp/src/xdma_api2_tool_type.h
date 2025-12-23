#pragma once

#include "xdma_api2.h"
#include "xdma_api2_platform_type.h"
#include "xdma_api2_ip_type.h"

typedef XdmaErrorCode_t(*xdmav2_file_dma_read)(const pXdmaHandle_t xdma_handle, const uint32_t addr_or_ch, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count);
typedef XdmaErrorCode_t(*xdmav2_file_dma_write)(const pXdmaHandle_t xdma_handle, const uint32_t addr_or_ch, uint8_t* const pwrite_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_write_count);

// xdma handle的实际内容
typedef struct _StructXdmaHandle {
	StructDevInfo xdma_info = {};
	UnionXDMAFilesOpt files_opt = {};
	xdmav2_file_dma_read dma_read_func = NULL;
	xdmav2_file_dma_write dma_write_func = NULL;
	std::vector<StructDDRMmapIPv1>* mmap_ip_v1_list = NULL;
	std::vector<StructDDRMultiChV1>* ddr_multi_ch_v1_c2h_list = NULL;
	std::vector<StructDDRMultiChV1>* ddr_multi_ch_v1_h2c_list = NULL;
	~_StructXdmaHandle() {
		if (mmap_ip_v1_list != nullptr)
		{
			delete mmap_ip_v1_list;
		}
		if (ddr_multi_ch_v1_c2h_list != nullptr)
		{
			delete ddr_multi_ch_v1_c2h_list;
		}
		if (ddr_multi_ch_v1_h2c_list != nullptr)
		{
			delete ddr_multi_ch_v1_h2c_list;
		}
	}
}StructXdmaHandle;

// eeprom的构成
typedef struct _StructEEPROMInfo{
	static const uint32_t UUID_H_ADDR = 0x0;
	static const uint32_t UUID_L_ADDR = 0x4;
}StructEEPROMInfo;