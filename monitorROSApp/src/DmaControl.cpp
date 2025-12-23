#include "DmaControl.h"
#include <iostream>

DmaControl::DmaControl()
    : m_devNum(0), m_handle(nullptr), m_isDeviceOpened(false) {
  // 初始化DMA模式配置
  m_dmaModeMmap.ChannelNum = 4;
  m_dmaModeMmap.DDRAddrOffset = 0;
  m_dmaModeMmap.DDRSize = 1024*1024*1024*2;
}

DmaControl::~DmaControl() {
  if (m_isDeviceOpened) {
    closeDevice();
  }
}

uint32_t DmaControl::scanDevices() {
  uint32_t err = xdmav2_dev_scan(&m_devNum);
  if (err != XDE_NO_ERROR) {
    std::cerr << "扫描设备失败，错误码=" << err << std::endl;
    return 0;
  }

  m_devInfoList.clear();
  for (int i = 0; i < m_devNum; ++i) {
    StructDevInfo dev_info;
    err = xdmav2_dev_info_read(i, &dev_info);
    if (err != XDE_NO_ERROR) {
      std::cerr << "获取设备" << i << "的识别信息失败，错误码=" << err
                << std::endl;
      continue;
    }
    m_devInfoList.emplace_back(dev_info);
  }

  return m_devNum;
}

std::vector<StructDevInfo> DmaControl::getDeviceInfo() const {
  return m_devInfoList;
}

bool DmaControl::openDevice(uint32_t devIndex) {
  if (devIndex >= m_devNum) {
    std::cerr << "无效的设备索引" << devIndex << std::endl;
    return false;
  }

  if (m_isDeviceOpened) {
    closeDevice();
  }

  uint32_t err = xdmav2_handle_open(devIndex, &m_handle);
  if (err != XDE_NO_ERROR) {
    std::cerr << "打开设备" << devIndex << "失败,错误码=" << err << std::endl;
    m_handle = nullptr;
    return false;
  }
  std::cout<<"open success"<< devIndex << "m_handle"<< m_handle<<std::endl;

  m_isDeviceOpened = true;
  return true;
}

bool DmaControl::configureDmaMode(uint32_t channelNum, uint64_t ddrSize,
                                  uint32_t ddrOffset) {
  if (!m_isDeviceOpened) {
    std::cerr << "设备未打开，无法配置DMA模式" << std::endl;
    return false;
  }

  m_dmaModeMmap.ChannelNum = channelNum;
  m_dmaModeMmap.DDRAddrOffset = ddrOffset;
  m_dmaModeMmap.DDRSize = ddrSize;

  uint32_t err =
      xdmav2_handle_dma_config(m_handle, DMA_MODE_MMAP_V1, &m_dmaModeMmap);
  if (err != XDE_NO_ERROR) {
    std::cerr << "设备模式配置失败,错误码=" << err << std::endl;
    return false;
  }
    std::cout<<"dma config finish"<<std::endl;
  return true;
}

bool DmaControl::writeRegister(uint32_t regAddr, uint32_t regValue) {
  if (!m_isDeviceOpened) {
    std::cerr << "设备未打开，无法写寄存器" << std::endl;
    return false;
  }

  uint32_t err = xdmav2_handle_reg_write(m_handle, regAddr, regValue);
  if (err != XDE_NO_ERROR) {
    std::cerr << "寄存器写入失败，地址=" << regAddr << ", 值=" << regValue
              << ", 错误码=" << err << std::endl;
    return false;
  }

  return true;
}

bool DmaControl::readRegister(uint32_t regAddr, uint32_t &regValue) {
  if (!m_isDeviceOpened) {
    std::cerr << "设备未打开，无法读寄存器" << std::endl;
    return false;
  }

  uint32_t err = xdmav2_handle_reg_read(m_handle, regAddr, &regValue);
  if (err != XDE_NO_ERROR) {
    std::cerr << "寄存器读取失败，地址=" << regAddr << ", 错误码=" << err
              << std::endl;
    return false;
  }

  return true;
}

pXdmaHandle_t DmaControl::getHandle() const { return m_handle; }

void DmaControl::closeDevice() {
  if (m_isDeviceOpened && m_handle != nullptr) {
    uint32_t err = xdmav2_handle_close(&m_handle);
    if (err != XDE_NO_ERROR) {
      std::cerr << "关闭设备失败,错误码=" << err << std::endl;
    } else {
      m_handle = nullptr;
      m_isDeviceOpened = false;
    }
  }
}

bool DmaControl::resetLogAC() {
  if (!m_isDeviceOpened) {
    return false;
  }

  // 复位参数
  bool success = true;
 // success&= writeRegister(7 << 2, 0);
  success &= writeRegister(0x50004, 0);
  success &= writeRegister(0x51004, 0);
  success &= writeRegister(0x52004, 0);
  success &= writeRegister(0x53004, 0);


  success &= writeRegister(0x50004, 1);
  success &= writeRegister(0x51004, 1);
  success &= writeRegister(0x52004, 1);
  success &= writeRegister(0x53004, 1);

  return success;
}
bool DmaControl::resetUserLogic() {
  if (!m_isDeviceOpened) {
    return false;
  }

  // 复位参数
  bool success = true;
 // success&= writeRegister(7 << 2, 0);
  success &= writeRegister(0x50000, 0);
  success &= writeRegister(0x51000, 0);
  success &= writeRegister(0x52000, 0);
  success &= writeRegister(0x53000, 0);

  success &= writeRegister(7 << 2, 1);
  success &= writeRegister(2 << 2, 1);

  success &= writeRegister(0x50000, 1);
  success &= writeRegister(0x51000, 1);
  success &= writeRegister(0x52000, 1);
  success &= writeRegister(0x53000, 1);

  success &= writeRegister(7 << 2, 0);
  success &= writeRegister(2 << 2, 0);

  success &= writeRegister(0x50000, 0);
  success &= writeRegister(0x51000, 0);
  success &= writeRegister(0x52000, 0);
  success &= writeRegister(0x53000, 0);

  return success;
}
