#pragma once
/**
 *@brief 负责窗口信息的打印
 */

#include <cstdio>
// #include <string>

static constexpr const char* GetPathName(const char* path, int32_t len) {
	for (int32_t i = len - 1; i >= 0; i--)
	{
		if (path[i] == '\\' || path[i] == '/')
		{
			return path + i + 1;
		}
	}
	return path;
}

// 回调用于外部输出的
static void (*log_print)(char* string, int len) = NULL;
// 配置是否追踪寄存器打印
static bool log_is_trace_reg = false;

#define print_base(flag, fmt, ...)  do{ \
if (log_print == NULL) \
{ \
	fprintf(stderr, "[%s]%s(%d)%s: " fmt "\n", flag, GetPathName(__FILE__, sizeof(__FILE__)), __LINE__, __FUNCTION__, ##__VA_ARGS__); \
} \
else\
{ \
	char print_buffer[1024] = {0}; \
	int print_len = snprintf(print_buffer, sizeof(print_buffer), "[%s]%s(%d)%s: " fmt, flag, GetPathName(__FILE__, sizeof(__FILE__)), __LINE__, __FUNCTION__, ##__VA_ARGS__); \
	log_print(print_buffer, print_len); \
} \
} while(0)

// 打印信息
#ifdef _DEBUG
#define print_trace(fmt, ...) print_base("Trace", fmt, ##__VA_ARGS__)
#define print_debug(fmt, ...) print_base("Debug", fmt, ##__VA_ARGS__)
#define print_info(fmt, ...)  print_base("Info", fmt, ##__VA_ARGS__)
#define print_warn(fmt, ...)  print_base("Warn", fmt, ##__VA_ARGS__)
#define print_error(fmt, ...) print_base("Error", fmt, ##__VA_ARGS__)
#define print_fatal(fmt, ...) print_base("Fatal", fmt, ##__VA_ARGS__)
#else
#define print_trace(fmt, ...) 
#define print_debug(fmt, ...) 
#define print_info(fmt, ...)  print_base("Info", fmt, ##__VA_ARGS__)
#define print_warn(fmt, ...)  print_base("Warn", fmt, ##__VA_ARGS__)
#define print_error(fmt, ...) print_base("Error", fmt, ##__VA_ARGS__)
#define print_fatal(fmt, ...) print_base("Fatal", fmt, ##__VA_ARGS__)
#endif // _DEBUG