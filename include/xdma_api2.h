#pragma once
/**
 *@brief 导出文件，导出可用的api2接口函数
 */

// 平台区分，兼容 Windows11 Windows10 Windows7 Linux
#ifndef XDMA_V2_API
#ifdef  _WIN32
#ifdef XDMA_V2_EXPORT
#define XDMA_V2_API     __declspec(dllexport)
#else
#define XDMA_V2_API     __declspec(dllimport)
#endif // XDMA_V2_EXPORT
#endif // _WIN32
#ifdef __linux__
#ifdef XDMA_V2_EXPORT
#define XDMA_V2_API    __attribute__ ((visibility("default")))
#else
#define XDMA_V2_API
#endif // XDMA_V2_EXPORT
#endif // __linux__
#endif // !XDMA_V2_API

#include <cstdint>
#include <cstdbool>
#include <cstddef>  // 包含 NULL 的定义

typedef void* pXdmaHandle_t;
typedef int32_t XdmaErrorCode_t;

// 错误码
typedef enum {
	XDE_DEV_UUID_INVALID = -100, // 设备uuid不存在
	XDE_DEV_INDEX_OUT_OF_RANGE = -99, // 设备的索引值超出了缓冲区索引个数
	XDE_NULLPTR = -98, // 空指针
	XDE_XDMA_BASEPATH = -97, // XDMA的接口路径错误
	XDE_READLEN_NOT_MATCH_REQUIRE = -96, // 请求读取长度和实际读取长度不一致
	XDE_WRITELEN_NOT_MATCH_REQUIRE = -95, // 请求写入长度和实际写入长度不一致
	XDE_DMA_CHANNEL_OUT_OF_RANGE = -94, // DMA通道不存在
	XDE_DMA_CHANNEL_HANDLE_IS_NULL = -93, // DMA通道的接口未开启
	XDE_REG_HANDLE_IS_NULL = -92, // REG的接口未开启
	XDE_INVALID_HANDLE = -91, // 设备句柄不存在或未注册
	XDE_UNKNOW_ENUM = -90, // 值不在枚举的范围内
	XDE_SYSTEM_ERROR = -89, // 系统函数错误
	XDE_REG_WRITE_READ_NOT_MATCH = -88, // 寄存器的写入与读出不匹配
	XDE_REENTRY = -87, // 重入或是重复调用
	XDE_IP_ERROR = -86, // 固件IP出现了意料之外的错误
	XDE_ADDR_OUT_OF_RANGE = -85, // 地址超出了最大范围
	XDE_MMAP_CHANNEL_OUT_OF_RANGE = -84, //mmap 的通道输入超出分配的通道个数
	// 在这添加更多的错误码...

	XDE_NO_ERROR = 0 // 没错误
}EnumXdmaError;

// 设备总线信息
typedef struct _StructDevInfo {
	uint32_t vendorId = 0; // 厂商Id，一般用于查看厂商信息
	uint32_t deviceId = 0; // 产品Id，用于区分不同的硬件组合类型 0x1073
	bool isStreamMode = false; // 是否是stream模式传输，否则是mmap模式传输
	uint8_t h2cChannelNum = 0; // Host-to-Card - write to device 通道个数
	uint8_t c2hChannelNum = 0; // Card-to-Host - read from device 通道个数
}StructDevInfo;

// dma传输的工作模式，配置了会影响 dma read write的内部工作方式
typedef enum {
	DMA_MODE_RAW_DEFAULT = 0, // 默认模式，原始的mmap读写和stream读写, 搭配 NULL
	DMA_MODE_MMAP_V1 = 1, // 如果当前是mmap模式，则切换为mmap ip管理的dma读取方式, 搭配 StructDmaModeMmapV1
	DMA_MODE_DDR_MULTI_CH_V1 = 2, // 如果是mmap模式。则切换为 ddr_multi_ch_rw_v1.0 管理的dma读写方式，搭配 StructDdrMultiChV1
	// 在这添加更多的dma工作模式...

}EnumDmaMode;

// 搭配mmap v1 IP的dma工作模式
typedef struct _StructDmaModeMmapV1 {
	uint32_t ChannelNum = 1; // mmap的个数,一般只需要修改这个
	uint32_t DDRSize = 0x40000000UL * 2U; // mmap所有区域在ddr中占用的字节个数
	uint32_t DDRAddrOffset = 0; // mmap区域在ddr中的偏移地址
	// 获取fifo内部的block总个数和已使用block个数，分析缓冲区溢出问题
	XdmaErrorCode_t(*block_num_read)(const pXdmaHandle_t xdma_handle, const uint32_t mmap_buffer_ch, uint32_t* const block_count, uint32_t* const used_block_num) = NULL;
}StructDmaModeMmapV1;

// 搭配 ddr_multi_ch_rw_v1.0 的dma工作模式
typedef struct _StructDmaModeMultiChV1 {
	uint32_t C2HChannelNum = 4; // 设备传给软件的mmap通道个数,0~16个
	bool C2HTrySyncConfig = false; // 是否尝试同步已有的c2h配置，需配置c2h通道个数
	uint32_t C2HDDRSize = 0x40000000UL * 2U; // 总占用空间大小,内部均分
	uint32_t C2HDDRAddrOffset = 0; // 占用空间的起始地址
	uint32_t H2CChannelNum = 1; // 软件传给设备的mmap通道个数,0~16个
	uint32_t H2CDDRSize = 0x40000000UL; // 总占用空间大小,内部均分
	uint32_t H2CDDRAddrOffset = 0x40000000UL * 2U; // 占用空间的起始地址
}StructDmaModeMultiChV1;

// v2.0 api
	// 要求: 1.所有api只能返回错误码或无返回
	//       2.数组类型的参数若有长度要求，使用先build获取数量，再使用index获取某个数值
	//       3.release版本没有参数检查，力求高效
	//       4.实现内部注册机制，检查重入问题
#ifdef __cplusplus
extern "C" {
#endif
/**
 * @brief 设备扫描，扫描EveracqXdma驱动已加载的设备
 * @param pdev_num 设备个数
 * @return 错误码
 */
XDMA_V2_API XdmaErrorCode_t xdmav2_dev_scan(uint32_t* const pdev_num);
/**
 * @brief 获取设备识别信息，使用小于dev_num的设备索引值获取指定索引设备信息
 * @param dev_index 设备索引值，应在Scan函数获取的dev_num数值范围内
 * @param pdev_info 设备识别信息
 * @return 错误码
 */
XDMA_V2_API XdmaErrorCode_t xdmav2_dev_info_read(const uint32_t dev_index, StructDevInfo* const pdev_info);
/**
 * @brief 使用设备索引值获取设备的句柄
 * @param dev_index 设备索引值，应在Scan函数获取的dev_num数值范围内
 * @param pxdma_handle 设备操作句柄
 * @return 错误码
 */
XDMA_V2_API XdmaErrorCode_t xdmav2_handle_open(const uint32_t dev_index, pXdmaHandle_t* const pxdma_handle);
/**
 * @brief 释放设备操作句柄资源
 * @param pxdma_handle 设备操作句柄
 * @return 错误码
 */
XDMA_V2_API XdmaErrorCode_t xdmav2_handle_close(pXdmaHandle_t* const pxdma_handle);
/**
 * @brief 读取寄存器的值
 * @param xdma_handle 设备操作句柄
 * @param reg_read_addr 寄存器地址
 * @param preg_read_data 读到的寄存器的值
 * @return 错误码
 */
XDMA_V2_API XdmaErrorCode_t xdmav2_handle_reg_read(const pXdmaHandle_t xdma_handle, const uint32_t reg_read_addr, uint32_t* const preg_read_data);
/**
 * @brief 往寄存器写值
 * @param xdma_handle 设备操作句柄
 * @param reg_write_addr 寄存器地址
 * @param reg_write_data 要写的值
 * @return 错误码
 */
XDMA_V2_API XdmaErrorCode_t xdmav2_handle_reg_write(const pXdmaHandle_t xdma_handle, const uint32_t reg_write_addr, const uint32_t reg_write_data);
/**
 * @brief 配置Dma的传输策略，默认的策略是RAW
 * @param xdma_handle 设备操作句柄
 * @param dma_mode 传输策略
 * @param mode_config 传输配的参数
 * @return 错误码
 */
XDMA_V2_API XdmaErrorCode_t xdmav2_handle_dma_config(const pXdmaHandle_t xdma_handle, const EnumDmaMode dma_mode, const void* mode_config);
/**
 * @brief dma读数据
 * @param xdma_handle 设备操作句柄
 * @param addr_or_ch 地址或是通道，由dma_config的模式决定
 * @param pread_buffer 数据缓存，读取数据存放位置
 * @param data_offset 缓存中的偏移位置，存放的起始位置
 * @param data_len 缓存中可使用的长度，要读取的数据量，字节数
 * @param pactual_read_count 实际读取到的数据量，字节数
 * @return 错误码
 */
XDMA_V2_API XdmaErrorCode_t xdmav2_handle_dma_read(const pXdmaHandle_t xdma_handle, const uint32_t addr_or_ch, uint8_t* const pread_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_read_count);
/**
 * @brief dma写数据
 * @param xdma_handle 设备操作句柄
 * @param addr_or_ch 地址或是通道，由dma_config的模式决定
 * @param pwrite_buffer 数据缓存，写入数据存放位置
 * @param data_offset 缓存中的偏移位置，写入数据的起始位置
 * @param data_len 缓存中可使用的长度，要写入的数据量，字节数
 * @param pactual_write_count 实际写入的数据量，字节数
 * @return 错误码
 */
XDMA_V2_API XdmaErrorCode_t xdmav2_handle_dma_write(const pXdmaHandle_t xdma_handle, const uint32_t addr_or_ch, uint8_t* const pwrite_buffer, const uint32_t data_offset, const uint32_t data_len, uint32_t* const pactual_write_count);
/**
 * @brief 配置打印信息回调
 * @param log_func 打印回调函数
 * @return 无
 */
XDMA_V2_API void xdmav2_config_log(void (*const log_func)(char* string, int len));
/**
 * @brief 配置寄存器读写跟踪打印
 * @param is_trace_reg 是否追踪寄存器读写
 * @return 无
 */
XDMA_V2_API void xdmav2_config_reg_trace(const bool is_trace_reg);
#ifdef __cplusplus
}
#endif
