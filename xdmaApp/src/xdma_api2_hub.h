#pragma once
/**
 *@brief 负责注册handle以及管理系统path
 */

#include <vector>
#include <string>
#include "xdma_api2.h"

void xdmav2_hub_path_update(const std::vector<std::string>& path_list, std::vector<pXdmaHandle_t>& lost_handle_list);
XdmaErrorCode_t xdmav2_hub_regist_path_tryget(const pXdmaHandle_t handle, std::string& path);
bool xdmav2_hub_path_is_already_register(const std::string& path);
XdmaErrorCode_t xdmav2_hub_handle_regist(const std::string& path, const pXdmaHandle_t handle);
XdmaErrorCode_t xdmav2_hub_handle_remove(const pXdmaHandle_t handle);
XdmaErrorCode_t xdmav2_hub_path_tryget_byindex(const uint32_t index, std::string& path);
