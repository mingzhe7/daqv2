#include <string>
#ifdef _WIN32
#include <Windows.h>
#include <SetupAPI.h>
#include <INITGUID.H>
#include <timezoneapi.h>
#endif
#ifdef __linux__
#include <dirent.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#endif // __linux__
#include "xdma_api2_platform.h"
#include "xdma_api2_error.h"

#ifdef _WIN32
#pragma comment(lib, "setupapi")
// XDMA的接口GUID
DEFINE_GUID(GUID_DEVINTERFACE_XDMA, 0x74c7e4a9, 0x6d5d, 0x4a70, 0xbc, 0x0d, 0x20, 0x69, 0x1d, 0xff, 0x9e, 0x9d);
#endif

// 获取xdma驱动安装后的版本信息
XdmaErrorCode_t xdmav2_pcie_version_getlist(std::vector<StructXdmaVersion>& xdma_version_list) {
	std::vector<StructXdmaVersion> version_list;
#ifdef _WIN32
	HDEVINFO DeviceInfoSet = SetupDiGetClassDevsA((LPGUID)&GUID_DEVINTERFACE_XDMA, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (DeviceInfoSet == INVALID_HANDLE_VALUE)
	{
		Err_Return_Sys(SetupDiGetClassDevsA);
	}
	// 枚举驱动程序信息
	SP_DEVINFO_DATA DeviceInfoData = { 0 };
	DeviceInfoData.cbSize = sizeof(DeviceInfoData);
	SP_DRVINFO_DATA_A DriverInfoData = { 0 };
	DriverInfoData.cbSize = sizeof(DriverInfoData);
	SYSTEMTIME systime = { 0 };
	StructXdmaVersion version = { 0 };
	for (DWORD i = 0; SetupDiEnumDeviceInfo(DeviceInfoSet, i, &DeviceInfoData) && SetupDiBuildDriverInfoList(DeviceInfoSet, &DeviceInfoData, SPDIT_COMPATDRIVER); i++) {

		for (DWORD j = 0; SetupDiEnumDriverInfoA(DeviceInfoSet, &DeviceInfoData, SPDIT_COMPATDRIVER, j, &DriverInfoData); j++)
		{
			// 获取到了安装驱动的信息
			FileTimeToSystemTime(&DriverInfoData.DriverDate, &systime);
			version.year = systime.wYear;
			version.month = systime.wMonth;
			version.day = systime.wDay;
			version.version = DriverInfoData.DriverVersion;
			version_list.emplace_back(version);
		}
	}
	// 清理
	SetupDiDestroyDeviceInfoList(DeviceInfoSet);
#endif // _WIN32
#ifdef __linux__
	// TODO: 安装时间和版本
#endif // __linux__
	xdma_version_list = version_list;
	return XDE_NO_ERROR;
}

// 获取xdma的基地址
XdmaErrorCode_t xdmav2_pcie_basepath_getlist(std::vector<std::string>& xdma_basepath_list) {
	std::vector<std::string> basepath_list;
#ifdef _WIN32
	// 获取xdma设备驱动支持的设备信息集列表
	HDEVINFO device_info = SetupDiGetClassDevsA((LPGUID)&GUID_DEVINTERFACE_XDMA, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE); // 返回设备信息集的句柄，此处返回xdma设备，筛选条件为：仅返回系统中当前存在的设备 & 返回支持指定设备接口类的设备
	if (device_info == INVALID_HANDLE_VALUE) // 没有发现指定的xdma设备或是出了其他错误
	{
		Err_Return_Sys(SetupDiGetClassDevsA);
	}

	// 提取设备信息集的接口地址以及为设备接口分配缓冲区的大小
	SP_DEVICE_INTERFACE_DATA device_interface = { 0 }; // 设备信息集的设备接口
	device_interface.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA); // 将结构大小参数设置为结构的实际大小
	for (DWORD index = 0;
		SetupDiEnumDeviceInterfaces(device_info, NULL, &GUID_DEVINTERFACE_XDMA, index, &device_interface); // 枚举设备信息集中包含的设备接口
		++index) // 从0开始重复递增 MemberIndex 并检索接口，直到SetupDiEnumDeviceInterfaces函数失败
	{
		// 获取设备接口所需的缓冲区大小并检查是否出错
		unsigned long detailLength = 0;
		if (!SetupDiGetDeviceInterfaceDetailA(device_info, &device_interface, NULL, 0, &detailLength, NULL) &&
			GetLastError() != ERROR_INSUFFICIENT_BUFFER)
		{
			SetupDiDestroyDeviceInfoList(device_info); // 删除设备信息集并释放所有关联的内存
			Err_Return_Sys(SetupDiGetDeviceInterfaceDetailA);
		}

		// 为设备接口详细信息分配堆上的空间
		PSP_DEVICE_INTERFACE_DETAIL_DATA_A dev_detail = reinterpret_cast<PSP_DEVICE_INTERFACE_DETAIL_DATA_A>(new CHAR[detailLength]);
		dev_detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);

		// 分配适当大小的缓冲区，获取接口详细信息，检查是否出错
		if (!SetupDiGetDeviceInterfaceDetailA(device_info, &device_interface, dev_detail, detailLength, NULL, NULL))
		{
			delete[] dev_detail; // 释放堆上空间
			SetupDiDestroyDeviceInfoList(device_info); // 删除设备信息集并释放所有关联的内存
			Err_Return_Sys(SetupDiGetDeviceInterfaceDetailA);
		}

		basepath_list.emplace_back(std::string(dev_detail->DevicePath)); // 添加xdma设备接口的路径

		delete[] dev_detail; // 释放堆上空间
	}

	SetupDiDestroyDeviceInfoList(device_info); // 删除设备信息集并释放所有关联的内存
#endif // _WIN32
#ifdef __linux__
	DIR *dir = NULL;
	const char* xdma_dir = "/dev/";
	// 打开文件夹
	dir = opendir(xdma_dir);
	if (dir == NULL)
	{
		Err_Return_Sys(opendir);
	}
	
	// 读文件夹内文件
	char file_name[50] = {};
	int file_name_len = 0;
	for (struct dirent *ptr = readdir(dir); ptr != NULL; ptr = readdir(dir)) {
		if (ptr->d_type == DT_CHR) { // 字符设备类型 
			file_name_len = sprintf(file_name, "xdma%d_", (int32_t)basepath_list.size()); // 使用 xdma+数字比较
			if (strncmp(ptr->d_name, file_name, file_name_len) == 0) {
				basepath_list.emplace_back(std::string(xdma_dir).append(file_name));
			}
		}
	}
	closedir(dir);
#endif // __linux__
	xdma_basepath_list = basepath_list;
	return XDE_NO_ERROR;
}

// 获取厂商ID
XdmaErrorCode_t xdmav2_pcie_get_vendor_id(const std::string& xdma_basepath, uint32_t* const pvendorId) {
	Err_Check_ptr(pvendorId);

	uint32_t tmpVendorId = 0;
#ifdef _WIN32
	// 提取出厂商Id
	size_t index = xdma_basepath.find("pci#ven_");
	if (std::string::npos == index)
	{
		Err_Return_BasePath(xdma_basepath.c_str());
	}
	index = index + sizeof("pci#ven_") - 1; // 计算出厂商Id的位置
	std::string str = xdma_basepath.substr(index, 4); // 截取出厂商Id的字符串
	tmpVendorId = std::stoi(str, 0, 16); // 将16进制数值字符串转为整数
	if (0 == tmpVendorId)
	{
		Err_Return_BasePath(xdma_basepath.c_str());
	}
#endif // _WIN32
#ifdef __linux__
	// 获取id基础路径
	char id_base_path[150] = {};
	sprintf(id_base_path, "/sys/class/xdma/%scontrol/device/", xdma_basepath.c_str() + 5);
	// vendor id
	{
		char vid_file_path[200] = {};
		int vid_fd = 0;
		char vid_str[20] = {};
		size_t vid_str_len = 0;
		sprintf(vid_file_path, "%svendor", id_base_path);
		vid_fd = open(vid_file_path, O_RDONLY);
		if (vid_fd == -1) {
			Err_Return_Sys(open);
		}
		vid_str_len = read(vid_fd, vid_str, 10);
		tmpVendorId = strtol(vid_str, (char**)(vid_str + vid_str_len), 16);
		close(vid_fd);
	}
#endif // __linux__
	// 将提取出的数值赋值给入口参数
	* pvendorId = tmpVendorId;
	return XDE_NO_ERROR;
}

// 获取设备ID
XdmaErrorCode_t xdmav2_pcie_get_device_id(const std::string& xdma_basepath, uint32_t* const pdeviceId) {
	Err_Check_ptr(pdeviceId);

	uint32_t tmpDeviceId = 0;
#ifdef _WIN32
	// 提取出设备Id
	size_t index = xdma_basepath.find("&dev_");
	if (std::string::npos == index)
	{
		Err_Return_BasePath(xdma_basepath.c_str());
	}
	index = index + sizeof("&dev_") - 1; // 计算出设备Id的位置
	std::string str = xdma_basepath.substr(index, 4); // 截取出设备Id的字符串
	tmpDeviceId = stoi(str, 0, 16); // 将16进制数值字符串转为整数
	if (0 == tmpDeviceId)
	{
		Err_Return_BasePath(xdma_basepath.c_str());
	}
#endif // _WIN32
#ifdef __linux__
	// 获取id基础路径
	char id_base_path[150] = {};
	sprintf(id_base_path, "/sys/class/xdma/%scontrol/device/", xdma_basepath.c_str() + 5);
	// device id
	{
		char pid_file_path[200] = {};
		int pid_fd = 0;
		char pid_str[20] = {};
		size_t pid_str_len = 0;
		sprintf(pid_file_path, "%sdevice", id_base_path);
		pid_fd = open(pid_file_path, O_RDONLY);
		if (pid_fd == -1){
			Err_Return_Sys(open);
		}
		pid_str_len = read(pid_fd, pid_str, 10);
		tmpDeviceId = strtol(pid_str, (char **) (pid_str + pid_str_len), 16);
		close(pid_fd);
	}
#endif // __linux__
	// 将提取出的数值赋值给入口参数
	*pdeviceId = tmpDeviceId;
	return XDE_NO_ERROR;
}

// 打开接口,全部以read write模式打开
// TODO: 如果有更好的方式监测是否存在则无需排除这两个文件 user 和 bypass 路径不存在时不报错
XdmaErrorCode_t xdmav2_pcie_file_open(const std::string& file_path, const EnumFileRWMode file_rw_mode, StructFileOperater& file_opt) {
	Err_Check_Reentry(NULL != file_opt.file_handle); // !=NULL代表重复进入

	pFileHandle_t file_handle = NULL;
#ifdef _WIN32
	file_handle = CreateFileA(file_path.c_str(), XDMA_FILE_RWMODE_LIST[file_rw_mode], 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (INVALID_HANDLE_VALUE == file_handle)
	{
		if (GetLastError() == ERROR_INVALID_PARAMETER)
		{
			if (file_path.find(XDMA_FILE_NAME_BYPASS) != std::string::npos)
			{
				print_warn("设备bypass接口不存在");
				file_handle = NULL;
			}
			else if (file_path.find(XDMA_FILE_NAME_USER) != std::string::npos)
			{
				print_warn("设备user接口不存在");
				file_handle = NULL;
			}
			else
			{
				Err_Return_Sys(CreateFileA);
			}
		}
		else
		{
			Err_Return_Sys(CreateFileA);
		}
	}
#endif // _WIN32
#ifdef __linux__
	if (file_path.find(XDMA_FILE_NAMEHEAD_C2H) != std::string::npos) {
		// c2h 使用 fopen  rb
		file_handle = fopen(file_path.c_str(), "rb");
		if (file_handle == NULL) {
			Err_Return_Sys(fopen);
		}
	}else if(file_path.find(XDMA_FILE_NAMEHEAD_H2C) != std::string::npos) {
		// h2c 使用 fopen  wb
		file_handle = fopen(file_path.c_str(), "wb");
		if (file_handle == NULL) {
			Err_Return_Sys(fopen);
		}
	}else {
		// user control 使用 open rw
		int fd = open(file_path.c_str(), O_RDWR);
		if (fd == -1){
			if (errno == 2)
			{
				if (file_path.find(XDMA_FILE_NAME_BYPASS) != std::string::npos)
				{
					print_warn("设备bypass接口不存在");
					file_handle = NULL;
				}
				else if (file_path.find(XDMA_FILE_NAME_USER) != std::string::npos)
				{
					print_warn("设备user接口不存在");
					file_handle = NULL;
				}
				else
				{
					Err_Return_Sys(open);
				}
			}
			else
			{
				Err_Return_Sys(open);
			}
		} else {
			file_handle = fdopen(fd, "r+b");
			if (file_handle == NULL) {
				Err_Return_Sys(fdopen);
			}
		}
	}
	if (file_handle != NULL)
	{
		setbuf((FILE*)file_handle, NULL);  // 取消读写缓冲区
	}
#endif // __linux__
	file_opt.file_handle = file_handle;
	return XDE_NO_ERROR;
}

// 关闭接口
XdmaErrorCode_t xdmav2_pcie_file_close(StructFileOperater& file_opt) {
	Err_Check_Reentry(NULL == file_opt.file_handle); // ==NULL代表重复进入

	{
		// 即将关闭，禁止其余读写，临界区
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
		pFileHandle_t file_handle = file_opt.file_handle;
#ifdef _WIN32
		if (!CloseHandle(file_handle)) {
			Err_Return_Sys(CloseHandle);
		}
#endif // _WIN32
#ifdef __linux__
		if (fclose((FILE*)file_handle) != 0) {
			Err_Return_Sys(fclose);
		}
#endif // __linux__
		file_opt.file_handle = NULL;
	}
	return XDE_NO_ERROR;
}

// 当前位置开始读，只有一个读的函数是进程安全的
XdmaErrorCode_t xdmav2_pcie_file_read_stream(StructFileOperater& file_opt, uint8_t* const read_buffer, const uint32_t len_to_read, uint32_t* const actual_read_len) {
	Err_Check_ptr(file_opt.file_handle);
	Err_Check_ptr(read_buffer);
	Err_Check_ptr(actual_read_len);
	*actual_read_len = 0;

	uint32_t read_bytes_num = 0;
	uint32_t vaild_len_to_read = len_to_read;
	Warn_Check_RWLen(vaild_len_to_read, file_opt.MAX_RW_LEN);
	{
		// 开始读取，禁止其余写入或移动指针
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
#ifdef _WIN32
		if (!ReadFile(file_opt.file_handle, read_buffer, vaild_len_to_read, (LPDWORD)&read_bytes_num, NULL))
		{
			Err_Return_Sys(ReadFile);
		}
#endif // _WIN32
#ifdef __linux__
		read_bytes_num = fread(read_buffer, 1, vaild_len_to_read, (FILE*)file_opt.file_handle);
#endif // __linux__
	}
	*actual_read_len = read_bytes_num;
	return XDE_NO_ERROR;
}

// 当前位置开始写，只有一个写的函数是进程安全的
XdmaErrorCode_t xdmav2_pcie_file_write_stream(StructFileOperater& file_opt, uint8_t* const write_buffer, const uint32_t len_to_write, uint32_t* const actual_write_len) {
	Err_Check_ptr(file_opt.file_handle);
	Err_Check_ptr(write_buffer);
	Err_Check_ptr(actual_write_len);
	*actual_write_len = 0;

	uint32_t write_bytes_num = 0;
	uint32_t vaild_len_to_write = len_to_write;
	Warn_Check_RWLen(vaild_len_to_write, file_opt.MAX_RW_LEN);
	{
		// 开始写入，禁止其余读取或移动指针
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
#ifdef _WIN32
		if (!WriteFile(file_opt.file_handle, write_buffer, vaild_len_to_write, (LPDWORD)&write_bytes_num, NULL))
		{
			Err_Return_Sys(WriteFile);
		}
#endif // _WIN32
#ifdef __linux__
		write_bytes_num = fwrite(write_buffer, 1, vaild_len_to_write, (FILE*)file_opt.file_handle);
#endif // __linux__
	}
	*actual_write_len = write_bytes_num;
	return XDE_NO_ERROR;
}

// 指定地址读，seek和read之间不能切换，需要加进程锁，可以是共享锁
XdmaErrorCode_t xdmav2_pcie_file_read_addr(StructFileOperater& file_opt, const uint32_t read_addr, uint8_t* const read_buffer, const uint32_t len_to_read, uint32_t* const actual_read_len) {
	Err_Check_ptr(file_opt.file_handle);
	Err_Check_ptr(read_buffer);
	Err_Check_ptr(actual_read_len);
	*actual_read_len = 0;

	uint32_t read_bytes_num = 0;
	uint32_t vaild_len_to_read = len_to_read;
	Warn_Check_RWLen(vaild_len_to_read, file_opt.MAX_RW_LEN);
#ifdef _WIN32
	{
		// 临界区
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
		// 偏移读地址
		if (INVALID_SET_FILE_POINTER == SetFilePointer(file_opt.file_handle, read_addr, NULL, FILE_BEGIN))
		{
			Err_Return_Sys_With_addr(SetFilePointer, read_addr);
		}
		// 读
		if (!ReadFile(file_opt.file_handle, read_buffer, vaild_len_to_read, (LPDWORD)&read_bytes_num, NULL))
		{
			Err_Return_Sys(ReadFile);
		}
	}
#endif // _WIN32
#ifdef __linux__
	{
		// 临界区
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
		// 偏移读地址
		if(fseek((FILE*)file_opt.file_handle, read_addr, SEEK_SET) != 0){
			Err_Return_Sys_With_addr(fseek, read_addr);
		}
		// 读
		read_bytes_num = fread(read_buffer, 1, vaild_len_to_read, (FILE*)file_opt.file_handle);
	}
#endif // __linux__
	*actual_read_len = read_bytes_num;
	return XDE_NO_ERROR;
}

// 指定地址写，seek和read之间不能切换，需要加进程锁，需要是独占锁
XdmaErrorCode_t xdmav2_pcie_file_write_addr(StructFileOperater& file_opt, const uint32_t write_addr, uint8_t* const write_buffer, const uint32_t len_to_write, uint32_t* const actual_write_len) {
	Err_Check_ptr(file_opt.file_handle);
	Err_Check_ptr(write_buffer);
	Err_Check_ptr(actual_write_len);
	*actual_write_len = 0;

	uint32_t write_bytes_num = 0;
	uint32_t vaild_len_to_write = len_to_write;
	Warn_Check_RWLen(vaild_len_to_write, file_opt.MAX_RW_LEN);
#ifdef _WIN32
	{
		// 临界区
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
		// 偏移写指针
		if (INVALID_SET_FILE_POINTER == SetFilePointer(file_opt.file_handle, write_addr, NULL, FILE_BEGIN))
		{
			Err_Return_Sys_With_addr(SetFilePointer, write_addr);
		}
		// 写
		if (!WriteFile(file_opt.file_handle, write_buffer, vaild_len_to_write, (LPDWORD)&write_bytes_num, NULL))
		{
			Err_Return_Sys(WriteFile);
		}
	}
#endif // _WIN32
#ifdef __linux__
	{
		// 临界区
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
		// 偏移写地址
		if(fseek((FILE*)file_opt.file_handle, write_addr, SEEK_SET) != 0){
			Err_Return_Sys_With_addr(fseek, write_addr);
		}
		// 写
		write_bytes_num = fwrite(write_buffer, 1, vaild_len_to_write, (FILE*)file_opt.file_handle);
	}
#endif // __linux__
	*actual_write_len = write_bytes_num;
	return XDE_NO_ERROR;
}

// AXI-Lite User, Control, Bypass 读
XdmaErrorCode_t xdmav2_pcie_file_lite_read(StructFileOperater& file_opt, const uint32_t read_addr, uint8_t* const read_buffer, const uint32_t len_to_read, uint32_t* const actual_read_len) {
	Err_Check_ptr(file_opt.file_handle);
	Err_Check_ptr(read_buffer);
	Err_Check_ptr(actual_read_len);
	*actual_read_len = 0;

	uint32_t read_bytes_num = 0;
	Err_Check_RWAddr(read_addr, file_opt.MAX_ADDR);
#ifdef _WIN32
	{
		// 临界区
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
		// 偏移读地址
		if (INVALID_SET_FILE_POINTER == SetFilePointer(file_opt.file_handle, read_addr, NULL, FILE_BEGIN))
		{
			Err_Return_Sys_With_addr(SetFilePointer, read_addr);
		}
		// 读
		if (!ReadFile(file_opt.file_handle, read_buffer, len_to_read, (LPDWORD)&read_bytes_num, NULL))
		{
			Err_Return_Sys(ReadFile);
		}
	}
#endif // _WIN32
#ifdef __linux__
	int fd = fileno((FILE*)file_opt.file_handle);
	{
		// 临界区
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
		read_bytes_num = pread(fd, read_buffer, len_to_read, read_addr);
		if (read_bytes_num == -1) {
			Err_Return_Sys_With_addr(pread, read_addr);
		}
	}
#endif // __linux__
	*actual_read_len = read_bytes_num;
	return XDE_NO_ERROR;
}

// AXI-Lite User, Control, Bypass 写
XdmaErrorCode_t xdmav2_pcie_file_lite_write(StructFileOperater& file_opt, const uint32_t write_addr, uint8_t* const write_buffer, const uint32_t len_to_write, uint32_t* const actual_write_len) {
	Err_Check_ptr(file_opt.file_handle);
	Err_Check_ptr(write_buffer);
	Err_Check_ptr(actual_write_len);
	*actual_write_len = 0;

	uint32_t write_bytes_num = 0;
	Err_Check_RWAddr(write_addr, file_opt.MAX_ADDR);
#ifdef _WIN32
	{
		// 临界区
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
		// 偏移写指针
		if (INVALID_SET_FILE_POINTER == SetFilePointer(file_opt.file_handle, write_addr, NULL, FILE_BEGIN))
		{
			Err_Return_Sys_With_addr(SetFilePointer, write_addr);
		}
		// 写
		if (!WriteFile(file_opt.file_handle, write_buffer, len_to_write, (LPDWORD)&write_bytes_num, NULL))
		{
			Err_Return_Sys(WriteFile);
		}
	}
#endif // _WIN32
#ifdef __linux__
	int fd = fileno((FILE*)file_opt.file_handle);
	{
		// 临界区
		std::lock_guard<std::recursive_mutex> lock(file_opt.file_mutex);
		write_bytes_num = pwrite(fd, write_buffer, len_to_write, write_addr);
		if (write_bytes_num == -1) {
			Err_Return_Sys_With_addr(pwrite, write_addr);
		}
	}
#endif // __linux__
	*actual_write_len = write_bytes_num;
	return XDE_NO_ERROR;
}

