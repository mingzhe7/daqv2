#pragma once
/**
 *@brief 负责与特定的ip交互，这些ip必须在固件中存在
 */

#include "xdma_api2_ip_type.h"
#include "xdma_api2_platform_type.h"

// ddr mmap rx v1.0 IP
XdmaErrorCode_t xdmav2_ip_ddr_mmap_v1_init(const pXdmaHandle_t xdma_handle, StructDmaModeMmapV1* const mode_config);
XdmaErrorCode_t xdmav2_ip_ddr_mmap_v1_read(const pXdmaHandle_t xdma_handle, const uint32_t mmap_buffer_ch, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count);

// ddr_multi_ch_rw_v1.0 IP
XdmaErrorCode_t xdmav2_ip_ddr_multi_ch_v1_init(const pXdmaHandle_t xdma_handle, StructDmaModeMultiChV1* const mode_config);
XdmaErrorCode_t xdmav2_ip_ddr_multi_ch_v1_read(const pXdmaHandle_t xdma_handle, const uint32_t mmap_buffer_ch, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count);
XdmaErrorCode_t xdmav2_ip_ddr_multi_ch_v1_write(const pXdmaHandle_t xdma_handle, const uint32_t mmap_buffer_ch, uint8_t* const pwrite_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_write_count);