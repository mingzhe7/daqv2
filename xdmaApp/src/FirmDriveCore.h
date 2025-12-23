/// --------------------------------------------------------------------------------
/// <summary>
/// JX Instruments Ltd http://www.jxinst.com/ 
/// </summary>
/// --------------------------------------------------------------------------------

#ifndef  _FirmDrive_H_
#define  _FirmDrive_H_
#if defined(_WIN32) || defined(WIN32)        /**Windows*/
#define WINDOWS_IMPL
#elif defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__) || defined(BSD)    /**Linux*/
#define LINUX_IMPL
#endif

#ifdef WINDOWS_IMPL
#include <windows.h>
#else

#endif

//Macro
#ifndef TRUE
#define TRUE 1
#endif // !TRUE
#ifndef FALSE
#define FALSE 0
#endif // !FALSE

#ifndef NULL
#define NULL (void*)0
#endif // !NULL

typedef int                BOOL;
typedef void*              PVOID;
typedef void*              HANDLE;
typedef unsigned char      BOOLEAN;
typedef char*              PCHAR;

typedef signed char        INT8;
typedef unsigned char      UINT8;
typedef signed short       INT16;
typedef unsigned short     UINT16;
typedef signed int         INT32;
typedef unsigned int       UINT32;

typedef long long INT64;
typedef unsigned long long UINT64;

#ifdef WINDOWS_IMPL
#ifdef FirmDrive_API_EXPORTS
#define DLL_API __declspec(dllexport)
#else
#define DLL_API __declspec(dllimport)
#endif
#else
#ifdef __cplusplus
#define EXTERN_C  extern "C"
#else
#define EXTERN_C  extern
#endif
#define DLL_API
#endif

typedef  void *FirmDriveDevice;

#define MAX_PATH  260

/// <summary>DMA方向</summary>
typedef enum {
	DMA_C2H, //client to host - read
	DMA_H2C	 // host to client - write
}DMA_DIR;

#pragma pack(push, 4)
//存储板卡信息
typedef struct
{
	int VID;//vendor ID
	int PID;//product ID
	int slotNum;
	BOOL connected; 
	int  reserved;
	BOOL fStreaming;//是否是stream接口
	char serialNumber[33];
	char vendorName[65];
	char model[65];
	char aliasName[65];
	char PlatformType[16];
	char HardwareVer[16];
	char FirmwareVer[16];
	char FrameworkVer[16];
	char DriverSetVer[16];
	char ProductionDate[16];
}FirmDriveInfo;

#pragma pack(pop)

// ********************************************************************************
/// <summary>
/// 打开并初始化设备，返回设备handle. vendorID必须根据要求指定正确的参数，productID与slotNum可以仅指定其中一个，另外一个为0表示该参数任意；
/// vendorID兼容vendorIDIndex输入
/// </summary>
/// <param name="vendorID">设备VendorId</param>
/// <param name="productID">设备DeviceId，默认为0时，打开第一块符合要求的板卡</param>
/// <param name="slotNum">设备所在PXI机箱卡槽号，使用PXI2PCIe转接板时，该值为31</param>
/// <param name="activeCode">VID PID对应的唯一授权码，不输入或输入错误时，程序运行在demo模式，只能连续运行10min；授权码获取请联系销售代表</param>
/// <returns>成功： DEVICE HANDLE; 失败：NULL</returns>
/// <created>Yasing,2017/10/19</created>
/// <changed>yasing,2019/1/23</changed>
// ********************************************************************************
EXTERN_C DLL_API FirmDriveDevice FirmDrive_Init(UINT32 vendorID, UINT32 productID, UINT32 slotNum);

// ********************************************************************************
/// <summary>
/// 使用VID PID和别名打开，别名通过FirmDrive设备管理器创建，该函数通常用于PCIe设备的打开
/// </summary>
/// <param name="vendorID">厂商VendorId</param>
/// <param name="productID">厂商productID</param>
/// <param name="aliasName">设备的别名，通过设备管理器设置</param>
/// <returns>成功：0；错误：错误码</returns>
/// <created>yasing,2019/5/10</created>
/// <changed>yasing,2019/5/10</changed>
EXTERN_C DLL_API FirmDriveDevice FirmDrive_Init_WithAliasName(UINT32 vendorID, UINT32 productID, const char* aliasName);

// ********************************************************************************
/// <summary>
/// 激活FirmDrive设备，激活码请联系生产厂家
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="activeCode">设备激活码，不激活时驱动只能试用10min</param>
/// <returns>成功：0；错误：错误码</returns>
/// <created>yasing,2019/5/10</created>
/// <changed>yasing,2019/5/10</changed>
// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_Active(FirmDriveDevice hDev, const char* activeCode);

// ********************************************************************************
/// <summary>
/// 获取当前设备信息
/// </summary>
/// <param name="hDev">设备handle</param>
/// <param name="deviceInfo">待查寻productID</param>
/// <returns>成功：0；错误：错误码</returns>
/// <created>Yasing,2017/10/19</created>
/// <changed>yasing,2019/6/20</changed>
// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_GetDevInfo(FirmDriveDevice hDev, FirmDriveInfo *deviceInfo);


// ********************************************************************************
/// <summary>
/// 根据查询条件获取设备信息列表，返回查询条件符合的设备个数
/// </summary>
/// <param name="vendorID">待查寻VendorId</param>
/// <param name="productID">待查寻productID</param>
/// <param name="deviceInfo">设备信息列表，具体包含信息参考结构体FirmDriveInfo</param>
/// <param name="numOfDevices">待查寻的设备个数</param>
/// <returns>符合查询条件的设备个数</returns>
/// <created>yasing,2019/6/17</created>
/// <changed>yasing,2019/6/20</changed>
// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_ScanDevices(UINT32 vendorID, UINT32 productID, FirmDriveInfo deviceInfo[], int numOfDevices);

/// ********************************************************************************
/// <summary>
/// 关闭指定设备，释放资源
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <returns>成功：0；错误：错误码</returns>
/// <created>Yasing,2017/10/19</created>
/// <changed>Yasing,2017/12/14</changed>
/// ******************************************************************************** 
EXTERN_C DLL_API int FirmDrive_Close(FirmDriveDevice hDev);

/// ********************************************************************************
/// <summary>
/// 获取最近一次指定板卡操作错误的详细信息
/// </summary>
/// <param name="hDev">指向设备的句柄</param>
/// <param name="pnErrorCode">返回错误码</param>
/// <param name="lpszErrorMessage">以文本格式返回详细错误信息</param>
/// <param name="nStrLen">用于存放错误信息的缓冲区大小</param>
/// <returns>成功：0； 错误： 错误码</returns>
/// <created>Yasing,2017/10/20</created>
/// <changed>yasing,2018/5/2</changed>
/// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_GetLastErr(FirmDriveDevice hDev, int *pnErrorCode, char *lpszErrorMessage, UINT32 nStrLen);

/// ********************************************************************************
/// <summary>
/// 写入指定偏移地址寄存器
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="offset">偏移地址，必须是4的整数倍</param>
/// <param name="regVal">要写入寄存器的值</param>
/// <returns>成功：0；错误：错误码</returns>
/// <created>Yasing,2017/10/19</created>
/// <changed>yasing,2018/1/16</changed>
/// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_WriteReg(FirmDriveDevice hDev, UINT32 offset, INT32 regVal);

/// ********************************************************************************
/// <summary>
/// 读取指定偏移地址寄存器,单次读取4个字节
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="offset">偏移地址，必须是4的整数倍</param>
/// <param name="regVal">寄存器的读出值</param>
/// <returns>成功：0；错误：错误码</returns>
/// <created>Yasing,2017/10/19</created>
/// <changed>yasing,2018/1/16</changed>
/// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_ReadReg(FirmDriveDevice hDev, UINT32 offset, INT32 *regVal);

/// ********************************************************************************
/// <summary>
/// 使用XDMA上的DMA Bypass接口读取指定偏移地址数据
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="pUserBuf">用户缓存</param>
/// <param name="offset">待读取的内存区域起始地址，必须是4的整倍数</param>
/// <param name="length">读出数据长度</param>
/// <param name="pnActualBytesRead">实际读取的数据长度,bytes</param>
/// <returns>成功：0；错误：错误码</returns>
/// <created>Yasing,2017/10/19</created>
/// <changed>yasing,2018/6/6</changed>
/// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_Read_Memory(FirmDriveDevice hDev, PVOID pUserBuf, UINT32 offset, UINT32 length, UINT32 *pnActualBytesRead);

/// ********************************************************************************
/// <summary>
///使用XDMA上的DMA Bypass接口向指定地址处的数据
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="pUserBuf"></param>
/// <param name="offset">偏移地址，一定是4的整数倍</param>
/// <param name="length">寄存器的读出数据buffer</param>
/// <param name="pnActualBytesWritten">实际写入的数据长度，bytes</param>
/// <returns>成功：0；错误：错误码</returns>
/// <created>Yasing,2017/10/19</created>
/// <changed>yasing,2018/6/6</changed>
/// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_Write_Memory(FirmDriveDevice hDev, PVOID pUserBuf, UINT32 offset, UINT32 length, UINT32 *pnActualBytesWritten);


/// ********************************************************************************
/// <summary>
/// XDMA的DMA接口分为Memory Map和Streaming两种方式,FirmDrive_DMA_S_Start()用于启动Streaming模式下的DMA传输
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="DMA_Direction">DMA方向，只能是DMA_C2H DMA_H2C</param>
/// <param name="dmaID">DMA通道，默认为0，DMA通道个数取决于固件开发人员XDMA中DMA通道数的配置</param>
/// <returns>成功：0；错误：错误码</returns>
/// <created>Yasing,2017/10/19</created>
/// <changed>Yasing,2017/12/19</changed>
/// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_DMA_S_Start(FirmDriveDevice hDev, DMA_DIR DMA_Direction, UINT32 dmaID);


/// ********************************************************************************
/// <summary>
/// XDMA的DMA接口分为Memory Map和Streaming两种方式,FirmDrive_DMA_S_Stop()用于停止Streaming模式DMA传输
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="DMA_Direction">DMA方向, DMA_C2H或者DMA_H2C</param>
/// <param name="dmaID">DMA通道，默认为0，DMA通道个数取决于固件开发人员XDMA中DMA通道数的配置</param>
/// <returns>成功：0；失败： 错误码</returns>
/// <created>Yasing,2017/10/19</created>
/// <changed>Yasing,2017/12/19</changed>
/// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_DMA_S_Stop(FirmDriveDevice hDev, DMA_DIR DMA_Direction, UINT32 dmaID);

/// ********************************************************************************
/// <summary>
/// XDMA的DMA接口分为Memory Map和Streaming两种方式,FirmDrive_DMA_S_ReadC2H()用于在Streaming模式下从FPGA读取DMA数据，驱动内部实现环形缓冲区
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="dmaID">DMA通道，默认为0，DMA通道个数取决于固件开发人员XDMA中DMA通道数的配置</param>
/// <param name="pUserBuf">用户内存</param>
/// <param name="nBytesToRead">单次指定读取数据大小，可以比config 时声明的DMA buffer size大</param>
/// <param name="nTimeout">延时时间，可根据当前实际传输速度设定，过小会导致无法在规定时间内读走所要求全部数据，发生数据错误</param>
/// <param name="pnActualBytesRead">当前读取结束后，实际读取到的数据量</param>
/// <param name="pnDataRemaining">当前读取结束前剩余可读数量</param>
/// <returns>成功：0； 错误：错误码</returns>
/// <created>Yasing,2017/10/31</created>
/// <changed>Yasing,2017/12/19</changed>
/// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_DMA_S_ReadC2H(FirmDriveDevice hDev, UINT32 dmaID, PVOID pUserBuf, UINT32 nBytesToRead, UINT32 nTimeout,
	UINT32 *pnActualBytesRead, UINT32 *pnDataRemaining);

/// ********************************************************************************
/// <summary>
/// 在Streaming模式下向FPGA写入数据，目前暂未实现环形缓冲区
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="dmaID">DMA通道，默认为0，DMA通道个数取决于固件开发人员XDMA中DMA通道数的配置</param>
/// <param name="pUserBuf">用户内存</param>
/// <param name="nBytesToWrite">单次指定读取数据大小，可以比config 时声明的DMA buffer size大</param>
/// <param name="nTimeout">延时时间，可根据DMA 最大速度设定，由于DMA速度很快，一般设置100ms足够使用，设置过大并没有意义</param>
/// <param name="nActualBytesWriten">当前读取结束后，实际读取到的数据量</param>
/// <param name="nBufAvailable">当前读取结束前最后一次剩余可读数量</param>
/// <returns>成功：0； 错误：错误码</returns>
/// <created>Yasing,2017/10/31</created>
/// <changed>Yasing,2017/12/19</changed>
/// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_DMA_S_WriteH2C(FirmDriveDevice hDev, UINT32 dmaID, PVOID pUserBuf, UINT32 nBytesToWrite,
	UINT32  nTimeout, UINT32* nActualBytesWriten, UINT32 *nBufAvailable);

// ********************************************************************************
/// <summary>
/// 在Memory map方式下从FPGA侧缓存指定地址处读取数据
/// </summary>
/// <param name="hDev">设备handle</param>
/// <param name="dmaID">DMA通道，默认为0，DMA通道个数取决于固件开发人员XDMA中DMA通道数的配置</param>
/// <param name="pUserBuf">用户内存</param>
/// <param name="offset">读取数据起始偏移地址</param>
/// <param name="length">请求读取数据长度</param>
/// <param name="pnActualBytesRead">实际读取数据量</param>
/// <returns>成功 0，失败 错误码</returns>
/// <created>Yasing,2017/11/28</created>
/// <changed>yasing,2018/8/9</changed>
// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_DMA_MM_ReadC2H(FirmDriveDevice hDev, UINT32 dmaID, PVOID pUserBuf, UINT32 offset, UINT32 length, UINT32 *pnActualBytesRead);

// ********************************************************************************
/// <summary>
///  在Memory map方式下向FPGA侧缓存指定地址处写入数据
/// </summary>
/// <param name="hDev">设备handle</param>
/// <param name="dmaID">DMA通道，默认为0，DMA通道个数取决于固件开发人员XDMA中DMA通道数的配置</param>
/// <param name="pUserBuf">用户内存</param>
/// <param name="Offset">写入地址偏移量</param>
/// <param name="length">请求写入数据长度</param>
/// <param name="pnActualBytesWriten">实际写入数据量</param>
/// <returns>成功 0，失败 错误码</returns>
/// <created>Yasing,2017/11/28</created>
/// <changed>yasing,2018/8/9</changed>
// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_DMA_MM_WriteH2C(FirmDriveDevice hDev, UINT32 dmaID, PVOID pUserBuf, UINT32 Offset, UINT32 length, UINT32* pnActualBytesWriten);

// ********************************************************************************
/// <summary>
/// 当XDMA运行在Streaming格式下，检查DMA状态
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="DMA_Direction">DMA_TYPE: DMA_C2H或者DMA_H2C</param>
/// <param name="dmaID">DMA通道，默认为0，DMA通道个数取决于固件开发人员XDMA中DMA通道数的配置</param>
/// <param name="pnDataRemaining">DMA_C2H 缓冲区剩余可读数据大小</param>
/// <param name="pnBufAvailable">DMA_H2C 剩余的可写入数据大小，即内部缓冲区的空余空间大小</param>
/// <param name="pnDataTransfered">DMA 已经传输完成(Read/Write)的数据大小</param>
/// <param name="pfOverflow">DMA缓冲区是否已经停止/DMA是否已经停止</param>
/// <returns>成功： 0； 错误： 错误码</returns>
/// <created>Yasing,2017/10/19</created>
/// <changed>yasing,2018/8/9</changed>
// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_DMA_S_CheckStatus(FirmDriveDevice hDev, DMA_DIR DMA_Direction, UINT32 dmaID, UINT32 *pnDataRemaining,
	UINT32 *pnBufAvailable, UINT64 *pnDataTransfered, BOOL *pfOverflow);

// ********************************************************************************
/// <summary>
/// 读取EEPROM（具体IP，通过注册表中的配置决定，未在INF中提供信息，不可以调用此函数）
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="startAddress">EEPROM的起始地址</param>
/// <param name="lengthInByte">读取的字节数，不建议单次读写超过256bytes</param>
/// <param name="pBuffer">读取数据保存的缓冲区地址</param>
/// <returns>成功： 0； 错误： 错误码</returns>
/// <created>fwang,2019/05/13</created>
/// <changed>fwang,2019/05/13</changed>
// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_EEPROM_Read(FirmDriveDevice hDev, int startAddress, int lengthInByte, UINT8 * pBuffer);

// ********************************************************************************
/// <summary>
/// 写入EEPROM（具体IP，通过注册表中的配置决定，未在INF中提供信息，不可以调用此函数）
/// </summary>
/// <param name="hDev">FirmDrive设备HANDLE</param>
/// <param name="startAddress">EEPROM的起始地址</param>
/// <param name="lengthInByte">写入的字节数，不建议单次读写超过256bytes</param>
/// <param name="pBuffer">写入数据的缓冲区地址</param>
/// <returns>成功： 0； 错误： 错误码</returns>
/// <created>fwang,2019/05/13</created>
/// <changed>fwang,2019/05/13</changed>
// ********************************************************************************
EXTERN_C DLL_API int FirmDrive_EEPROM_Write(FirmDriveDevice hDev, int startAddress, int lengthInByte, UINT8 * pBuffer);


//错误码定义，用于查找错误原因
#define ERRO_ADDRESS_OFFSET -5000
#define FAILED_OPEN_USER_DEV		ERRO_ADDRESS_OFFSET+0
#define FAILED_OPEN_CONTROL_DEV		ERRO_ADDRESS_OFFSET+1
#define INVALID_DEVICE_HANDLE		ERRO_ADDRESS_OFFSET+2
#define FAILED_OPEN_DMA				ERRO_ADDRESS_OFFSET+3
#define FAILED_READ_FROM_DMA		ERRO_ADDRESS_OFFSET+4
#define FAILED_WRITE_TO_DMA			ERRO_ADDRESS_OFFSET+5
#define DMA_CHANNEL_NOT_EXIST		ERRO_ADDRESS_OFFSET+6
#define PID_IS_ILLEAGAL				ERRO_ADDRESS_OFFSET+7
#define FAILED_ENUM_DEV				ERRO_ADDRESS_OFFSET+8
#define VID_IS_ILLEGAL				ERRO_ADDRESS_OFFSET+9
#define SLOT_NUM_IS_ILLEGAL			ERRO_ADDRESS_OFFSET+10
#define LENGTH_GRANULARTY			ERRO_ADDRESS_OFFSET+11
#define FAILED_ALLOCATE_MEMORRY		ERRO_ADDRESS_OFFSET+12
#define DMA_BUFEER_OVERFLOW			ERRO_ADDRESS_OFFSET+13
#define DMA_MODE_IS_WRONG			ERRO_ADDRESS_OFFSET+14
#define DMA_IS_NOT_RUNNING			ERRO_ADDRESS_OFFSET+15
#define REQUEST_MODE_IS_UNSUPPORTED	ERRO_ADDRESS_OFFSET+16		
#define CRITICAL_SECTION_UNALLOCATE	ERRO_ADDRESS_OFFSET+17
#define USERBUF_NOT_ALIGNED_CRITICAL_WARNING ERRO_ADDRESS_OFFSET+18
#define TRIAL_WAS_EXPIRED			ERRO_ADDRESS_OFFSET+19
#define FAILED_UPDATE_DEVICE_INFO   ERRO_ADDRESS_OFFSET+20
#define DATABASE_INIT_FAILED        ERRO_ADDRESS_OFFSET+21
#define LICENCE_TRIAL_EXPIRED		ERRO_ADDRESS_OFFSET+22
#define NO_AVALIABLE_DEVICES		ERRO_ADDRESS_OFFSET+23
#define Open_USB_DEVICE_FAILED      ERRO_ADDRESS_OFFSET+24
#define Not_Support_For_USB         ERRO_ADDRESS_OFFSET+25
#endif
