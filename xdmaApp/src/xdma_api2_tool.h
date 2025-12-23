#pragma once
/**
 *@brief 负责包装一些常用的操作
 */

#include "xdma_api2_tool_type.h"

XdmaErrorCode_t xdmav2_mode_get(StructFileOperater& file_control_opt, bool* const is_stream);
XdmaErrorCode_t xdmav2_ch_num_get(StructFileOperater& file_control_opt, const bool is_c2h, uint8_t* const ch_num);
XdmaErrorCode_t xdmav2_file_reg_read_word(StructFileOperater& file_opt, const uint32_t reg_read_addr, uint32_t* const preg_read_data);
XdmaErrorCode_t xdmav2_file_reg_write_word(StructFileOperater& file_opt, const uint32_t reg_write_addr, const uint32_t reg_write_data);
XdmaErrorCode_t xdmav2_file_reg_write_word_check(StructFileOperater& file_opt, const uint32_t reg_write_addr, const uint32_t reg_write_data);
XdmaErrorCode_t xdmav2_file_open_type(const std::string& xdma_basepath, const EnumXdmaFileType file_type, StructFileOperater& file_opt);
XdmaErrorCode_t xdmav2_file_dma_mmap_read(const pXdmaHandle_t xdma_handle, const uint32_t mmap_addr, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count);
XdmaErrorCode_t xdmav2_file_dma_stream_read(const pXdmaHandle_t xdma_handle, const uint32_t stream_ch, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count);
XdmaErrorCode_t xdmav2_file_dma_mmap_write(const pXdmaHandle_t xdma_handle, const uint32_t mmap_addr, uint8_t* const pwrite_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_write_count);
XdmaErrorCode_t xdmav2_file_dma_stream_write(const pXdmaHandle_t xdma_handle, const uint32_t stream_ch, uint8_t* const pwrite_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_write_count);
XdmaErrorCode_t xdmav2_all_file_open(const pXdmaHandle_t xdma_handle, const std::string path);
XdmaErrorCode_t xdmav2_eeprom_read_uuid(StructFileOperater& file_opt, uint64_t* const uuid);