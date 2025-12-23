#ifndef CMACONTROL_H
#define CMACONTROL_H

#include "xdma_api2.h"
#include <memory>
#include <vector>

/**
 * @brief DMA卡控制器类，封装DMA卡的初始化、配置、读写操作
 */
class DmaControl {
public:
  /**
   * @brief 构造函数
   */
  DmaControl();

  /**
   * @brief 析构函数，自动关闭已打开的设备
   */
  ~DmaControl();

  /**
   * @brief 扫描可用设备
   * @return 扫描到的设备数量
   */
  uint32_t scanDevices();

  /**
   * @brief 获取设备信息
   * @return 设备信息列表
   */
  std::vector<StructDevInfo> getDeviceInfo() const;

  /**
   * @brief 打开指定设备
   * @param devIndex 设备索引
   * @return 是否成功
   */
  bool openDevice(uint32_t devIndex);

  /**
   * @brief 配置DMA模式
   * @param channelNum 通道数量
   * @param ddrSize DDR大小(字节)
   * @param ddrOffset DDR偏移量
   * @return 是否成功
   */
  bool configureDmaMode(uint32_t channelNum, uint64_t ddrSize,
                        uint32_t ddrOffset = 0);

  /**
   * @brief 写寄存器
   * @param regAddr 寄存器地址
   * @param regValue 寄存器值
   * @return 是否成功
   */
  bool writeRegister(uint32_t regAddr, uint32_t regValue);

  /**
   * @brief 读寄存器
   * @param regAddr 寄存器地址
   * @param regValue [输出]寄存器值
   * @return 是否成功
   */
  bool readRegister(uint32_t regAddr, uint32_t &regValue);

  /**
   * @brief 获取DMA句柄
   * @return DMA句柄
   */
  pXdmaHandle_t getHandle() const;

  /**
   * @brief 关闭设备
   */
  void closeDevice();

  /**
   * @brief 复位设备逻辑
   * @return 是否成功
   */
  bool resetUserLogic();

  /**
   * @brief after configure resetUserLogic
   * @return 是否成功
   */
  bool resetLogAC();
private:
  uint32_t m_devNum;                        // 设备数量
  std::vector<StructDevInfo> m_devInfoList; // 设备信息列表
  pXdmaHandle_t m_handle;                   // DMA句柄
  bool m_isDeviceOpened;                    // 设备是否已打开
  StructDmaModeMmapV1 m_dmaModeMmap;        // DMA模式配置
};

#endif // CMACONTROL_H
