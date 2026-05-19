#ifndef DMACLIENT_H
#define DMACLIENT_H
#include "DmaControl.h"
#include "dataRing.h"
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>
class DMAClient {
public:
  DMAClient(std::vector<dataRing *> *pRings);
  ~DMAClient();
 // void InitRings(int &dataRingNums, int &ringSize);

  void setSimulationEnabled(bool enabled);
  bool isSimulationEnabled() const;

  void setSimulationPacketIntervalUs(uint64_t intervalUs);
  void setSimulationPacketSizeKB(uint32_t sizeKB);
  uint32_t getSimulationPacketSizeKB() const;

  void start();
  void stop();
  void InitDma();
  void configDma();
  void run();
  void writeRingFunc(int ringIndex);
  

private:
  std::vector<dataRing *> *pRs;
  int DmaChannelNum = 4;
  unsigned int read_size=1000000;
  std::atomic<bool> runCtrl;
  int mmap_ch;
  pXdmaHandle_t m_handle;
  DmaControl *pDma;
  std::vector<std::thread> writeRings;
  bool simulationEnabled;

  uint32_t generateSimulationPacket(int ringIndex, uint8_t *buffer, uint32_t maxBytes);
  // 每个 ring 独立维护 PID/SID 状态，避免全局锁竞争导致 PID 不同步
  std::vector<uint64_t> simPidPerRing;    // 每个 ring 的当前 PID
  std::vector<uint16_t> simSidPerRing;    // 每个 ring 的当前 SID
  // 保留旧字段兼容 setSimulationEnabled 中的重置逻辑
  uint64_t simPidCounter;
  uint32_t simRingsCompletedForPid;
  std::mutex simMutex;
  std::atomic<uint64_t> simPacketIntervalUs;
  std::atomic<uint32_t> simPacketSizeKB;  // 数据包大小，单位KB
};
#endif
