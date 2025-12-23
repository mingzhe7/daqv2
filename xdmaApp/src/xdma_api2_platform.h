#pragma once
/**
 *@brief 负责统一win和linux平台的系统操作
 */

#include "xdma_api2.h"
#include "xdma_api2_platform_type.h"

XdmaErrorCode_t xdmav2_pcie_version_getlist(std::vector<StructXdmaVersion> &xdma_version_list);
XdmaErrorCode_t xdmav2_pcie_basepath_getlist(std::vector<std::string>& xdma_basepath_list);
XdmaErrorCode_t xdmav2_pcie_get_vendor_id(const std::string& xdma_basepath, uint32_t* const pvendorId);
XdmaErrorCode_t xdmav2_pcie_get_device_id(const std::string& xdma_basepath, uint32_t* const pdeviceId);
XdmaErrorCode_t xdmav2_pcie_file_open(const std::string& file_path, const EnumFileRWMode file_rw_mode, StructFileOperater& file_opt);
XdmaErrorCode_t xdmav2_pcie_file_close(StructFileOperater& file_opt);
XdmaErrorCode_t xdmav2_pcie_file_lite_read(StructFileOperater& file_opt, const uint32_t read_addr, uint8_t* const read_buffer, const uint32_t len_to_read, uint32_t* const actual_read_len);
XdmaErrorCode_t xdmav2_pcie_file_lite_write(StructFileOperater& file_opt, const uint32_t write_addr, uint8_t* const write_buffer, const uint32_t len_to_write, uint32_t* const actual_write_len);
XdmaErrorCode_t xdmav2_pcie_file_read_addr(StructFileOperater& file_opt, const uint32_t read_addr, uint8_t* const read_buffer, const uint32_t len_to_read, uint32_t* const actual_read_len);
XdmaErrorCode_t xdmav2_pcie_file_write_addr(StructFileOperater& file_opt, const uint32_t write_addr, uint8_t* const write_buffer, const uint32_t len_to_write, uint32_t* const actual_write_len);
XdmaErrorCode_t xdmav2_pcie_file_read_stream(StructFileOperater& file_opt, uint8_t* const read_buffer, const uint32_t len_to_read, uint32_t* const actual_read_len);
XdmaErrorCode_t xdmav2_pcie_file_write_stream(StructFileOperater& file_opt, uint8_t* const write_buffer, const uint32_t len_to_write, uint32_t* const actual_write_len);
