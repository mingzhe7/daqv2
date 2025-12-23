#pragma once
/**
 *@brief 负责大多数的错误码判断和处理
 */

#ifdef _WIN32
#include <Windows.h>
#endif // _WIN32
#ifdef __linux__
#include <cerrno>
#include <cstring>
#endif // __linux__

#include "xdma_api2_log.h"

// 函数参数检查
#ifdef _DEBUG
#define Err_Check_ptr(p)  do{ if(nullptr == p) { print_error("空指针%s", #p); return XDE_NULLPTR; }} while(0)
#define Err_Check_DMAChannel(ch) do{ if (ch < 0 || ch > XDMA_MAX_NUM_CHANNELS) { print_error("dma通道 %u 不存在", ch); return XDE_DMA_CHANNEL_OUT_OF_RANGE; }} while(0)
#define Err_Check_DMAChannelHandle(ch, ch_handle) do{ if (ch_handle == NULL) { print_error("dma通道 %u 的接口未开启", ch); return XDE_DMA_CHANNEL_HANDLE_IS_NULL; }} while(0)
#else
#define Err_Check_ptr(...)
#define Err_Check_DMAChannel(...)
#define Err_Check_DMAChannelHandle(...)
#endif

#define Err_Check_RegHandle(reg_str, reg_handle) do{ if (reg_handle == NULL) { print_error("reg %s 的接口未开启", reg_str); return XDE_REG_HANDLE_IS_NULL; }} while(0)
#define Err_Check_WriteLen(func, towrite, actual) do{ if (towrite != actual) { print_warn("调用%s写数据,请求写入长度 %u 和实际写入长度 %u 不一致", #func, towrite, actual); return XDE_WRITELEN_NOT_MATCH_REQUIRE; }} while(0)
#define Err_Check_ReadLen(func, toread, actual) do{ if (toread != actual) { print_warn("调用%s读数据,请求读取长度 %u 和实际读取长度 %u 不一致", #func, toread, actual); return XDE_READLEN_NOT_MATCH_REQUIRE; }} while(0)
#define Err_Check_Reentry(isReentry) do{ if (isReentry) { print_warn("无需重复调用"); return XDE_REENTRY; }} while(0)
#define Err_Check_func(err, func, ...) do{ err = func(__VA_ARGS__); if (XDE_NO_ERROR != err) return err;} while(0)
#define Err_Return_BasePath(path) do{ print_fatal("XDMA的接口路径错误,路径=%s", path); return XDE_XDMA_BASEPATH; } while(0)
#define Err_Return_UnknowEnum(type_enum) do{ print_fatal("%s的值 %d 不在枚举的范围内", #type_enum, type_enum); return XDE_UNKNOW_ENUM; } while(0)
#define Err_Check_RWAddr(addr,max_addr) do{ if(addr > max_addr){print_error("传输地址=0x%X超出最大的指定地址=0x%X", addr, max_addr); return XDE_ADDR_OUT_OF_RANGE;} }while(0)

#define Warn_Check_RWLen(len,max_len) do{ if(len > max_len){print_warn("传输长度超出最大的指定长度,现将长度重置为最大长度"); len = max_len;} }while(0)


// 错误码获取信息
static inline const char* errno_str() noexcept {
#ifdef _WIN32
	static char* lpMsgBuf = 0;
	FormatMessageA(
		FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
		NULL,
		GetLastError(),
		MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
		(LPSTR) & lpMsgBuf,
		0,
		NULL);
	size_t len = strlen(lpMsgBuf);
	if (len > 2)
	{
		lpMsgBuf[len - 1] = '\0';
		lpMsgBuf[len - 2] = '\0';
	}
	return lpMsgBuf;
#endif // _WIN32
#ifdef __linux__
	return strerror(errno);
#endif // __linux__
}

static inline const int errno_code() noexcept {
#ifdef _WIN32
	return GetLastError();
#endif // _WIN32
#ifdef __linux__
	return errno;
#endif // __linux__
}

#define Err_Print_Sys(err, func) do{ print_fatal("调用%s时发生了系统错误,系统错误码=%d,%s", #func, errno_code(), errno_str()); err = XDE_SYSTEM_ERROR; } while(0)
#define Err_Return_Sys(func) do{ print_fatal("调用%s时发生了系统错误,系统错误码=%d,%s", #func, errno_code(), errno_str()); return XDE_SYSTEM_ERROR; } while(0)
#define Err_Return_Sys_With_addr(func, addr) do{ print_fatal("调用%s时发生了系统错误,地址=0x%X,系统错误码=%d,%s", #func, addr, errno_code(), errno_str()); return XDE_SYSTEM_ERROR; } while(0)
