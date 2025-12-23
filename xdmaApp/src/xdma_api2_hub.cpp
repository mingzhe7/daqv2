#include <mutex>
#include <unordered_map>
#include <algorithm>

#include "xdma_api2_hub.h"
#include "xdma_api2_tool.h"
#include "xdma_api2.h"
#include "xdma_api2_error.h"

typedef struct _StructPathUuidOpt
{
	std::vector<std::string> path_info_list; // 扫描到的设备接口和UUID对应列表列表
	std::mutex locker;
}StructPathInfoOpt;
static StructPathInfoOpt sys_path; // 设备扫描获取的设备接口与uuid以及相关的锁

typedef struct _StructRegistOpt
{
	std::unordered_map<pXdmaHandle_t, std::string> regist_map; // 已注册的设备接口和UUID及handle键值对
	std::mutex locker;
}StructRegistOpt;
static StructRegistOpt sys_regist; // 设备注册的handle和设备识别信息以及相关的锁

// 更新系统设备状态，返回已丢失设备的失效句柄
void xdmav2_hub_path_update(const std::vector<std::string>& path_list, std::vector<pXdmaHandle_t> &lost_handle_list) {
	lost_handle_list.clear();
	{
		std::lock_guard<std::mutex> lock(sys_path.locker);
		// 更新设备列表
		sys_path.path_info_list = path_list;
		{
			std::lock_guard<std::mutex> lock2(sys_regist.locker);
			// 检查已注册句柄，对应设备是否已不存在
			for (auto& regist_info: sys_regist.regist_map)
			{
				if (std::find(sys_path.path_info_list.begin(), sys_path.path_info_list.end(), regist_info.second) == sys_path.path_info_list.end())
				{
					// 记录失效句柄
					lost_handle_list.emplace_back((pXdmaHandle_t)regist_info.first);
				}
			}
		}
	}
}

// 尝试获取指定uuid的设备路径通过索引
XdmaErrorCode_t xdmav2_hub_path_tryget_byindex(const uint32_t index, std::string& path) {
	{
		std::lock_guard<std::mutex> lock(sys_path.locker);
		if (index >= sys_path.path_info_list.size()) {
			print_error("设备索引值=%u 超出设备个数=%zd", index, sys_path.path_info_list.size());
			return XDE_DEV_INDEX_OUT_OF_RANGE;
		}else{
			// 找到
			path = sys_path.path_info_list[index];
			return XDE_NO_ERROR;
		}
	}
}

// 尝试从handle获取path
XdmaErrorCode_t xdmav2_hub_regist_path_tryget(const pXdmaHandle_t handle, std::string& path) {
	Err_Check_ptr(handle);
	{
		std::lock_guard<std::mutex> lock(sys_regist.locker);
		for (auto& regist_info: sys_regist.regist_map)
		{
			if (regist_info.first == handle) {
				path = regist_info.second;
				return XDE_NO_ERROR; // 按理说1个handle只会出现一次
			}
		}
	}
	// 如果handle不存在，则返回
	print_error("设备句柄=%p不存在或未注册", handle);
	return XDE_INVALID_HANDLE;
}

// 检查是否已经注册
bool xdmav2_hub_path_is_already_register(const std::string& path) {
	{
		std::lock_guard<std::mutex> lock(sys_regist.locker);
		// 重入检查
		for (auto& regist_info: sys_regist.regist_map)
		{
			if (regist_info.second == path) {
				return true;
			}
		}
	}
	return false;
}

// 注册handle和path
XdmaErrorCode_t xdmav2_hub_handle_regist(const std::string& path, const pXdmaHandle_t handle) {
	Err_Check_ptr(handle);
	if (xdmav2_hub_path_is_already_register(path))
	{
		print_warn("设备及句柄%p已经注册过了", handle);
		return XDE_REENTRY;
	}
	{
		std::lock_guard<std::mutex> lock(sys_regist.locker);
		// 注册handle
		sys_regist.regist_map.insert({handle, path});
	}
	return XDE_NO_ERROR;
}

// 移除handle的注册
XdmaErrorCode_t xdmav2_hub_handle_remove(const pXdmaHandle_t handle) {
	Err_Check_ptr(handle);
	{
		std::lock_guard<std::mutex> lock(sys_regist.locker);
		std::string path;
		for (auto& regist_info: sys_regist.regist_map)
		{
			if (regist_info.first == handle) {
				path = regist_info.second;
				break; // 按理说1个handle只会出现一次
			}
		}
		if (!path.empty())
		{
			sys_regist.regist_map.erase(handle); // 移除注册
			return XDE_NO_ERROR; 
		}
	}
	// 如果handle不存在，则返回
	print_error("设备句柄=%p不存在或未注册", handle);
	return XDE_INVALID_HANDLE;
}
