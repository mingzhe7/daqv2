#include "DMAClient.h"
#include <iostream>
#include <stdexcept> // 用于 std::invalid_argument
#include <chrono>    // 用于 std::chrono::milliseconds
#include <atomic>

// -----------------------------------------------------------------------------
// Diagnostics for dataRing backpressure/fullness without touching base classes.
// These counters are updated by:
//   - DMAClient (bytes_in / last_write)
//   - dataPacker (bytes_out / last_pop)
// -----------------------------------------------------------------------------
namespace {
constexpr size_t kDiagMaxRings = 16;

static inline uint64_t steadyNowNs() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}
} // namespace

// Defined here; referenced as extern from dataPacker.cpp.
std::atomic<uint64_t> monitor_daq_dataRing_bytes_in[kDiagMaxRings];
std::atomic<uint64_t> monitor_daq_dataRing_bytes_out[kDiagMaxRings];
std::atomic<uint64_t> monitor_daq_dataRing_last_write_ns[kDiagMaxRings];
std::atomic<uint64_t> monitor_daq_dataRing_last_pop_ns[kDiagMaxRings];
std::atomic<uint64_t> monitor_daq_dataRing_last_write_null_ns[kDiagMaxRings];

/**
 * @brief 构造函数，初始化指向数据环形缓冲区向量的指针。
 * @param pRings 指向 dataRing* 向量的指针。该指针不能为 null。
 */
DMAClient::DMAClient(std::vector<dataRing*>* pRings)
    : pRs(pRings), runCtrl(false), mmap_ch(0), m_handle(nullptr), pDma(nullptr),
      simulationEnabled(false), simPidCounter(0), simSidPerRing(),
      simRingsCompletedForPid(0), simPacketIntervalUs(0), simPacketSizeKB(32) {  // 默认无延迟，包大小32KB
    printf("Creating DMAClient...\n");
    if (!pRs) {
        throw std::invalid_argument("pRings cannot be null");
    }

    // 初始化每个 ring 的 SID 计数器
    simSidPerRing.assign(pRs->size(), 0);

    printf("DMAClient created successfully.\n");
}

/**
 * @brief 析构函数，确保在对象销毁时停止所有正在运行的线程。
 */
DMAClient::~DMAClient() {
    if (runCtrl) {
        stop();
    }
    if(pDma) {
        delete pDma;
        pDma = nullptr;
    }
}

void DMAClient::setSimulationEnabled(bool enabled) {
    simulationEnabled = enabled;
    if (simulationEnabled) {
        std::lock_guard<std::mutex> lock(simMutex);
        simPidCounter = 0;
        simRingsCompletedForPid = 0;
        if (pRs) {
            simSidPerRing.assign(pRs->size(), 0);
        } else {
            simSidPerRing.clear();
        }
    }
}

bool DMAClient::isSimulationEnabled() const { return simulationEnabled; }

void DMAClient::setSimulationPacketIntervalUs(uint64_t intervalUs) {
    simPacketIntervalUs.store(intervalUs, std::memory_order_relaxed);
}

void DMAClient::setSimulationPacketSizeKB(uint32_t sizeKB) {
    // 限制范围：最小1KB，最大256KB
    if (sizeKB < 1) sizeKB = 1;
    if (sizeKB > 256) sizeKB = 256;
    simPacketSizeKB.store(sizeKB, std::memory_order_relaxed);
    std::cout << "[DMAClient] Simulation packet size set to " << sizeKB << " KB" << std::endl;
}

uint32_t DMAClient::getSimulationPacketSizeKB() const {
    return simPacketSizeKB.load(std::memory_order_relaxed);
}

uint32_t DMAClient::generateSimulationPacket(int ringIndex, uint8_t *buffer,
                                             uint32_t maxBytes) {
    if (!buffer || maxBytes < 56) {
        return 0;
    }

    // 与 dataPacker 中保持一致的魔数定义
    const uint64_t TPX4_DATA_HEADER = 0xa0a0a0a0b0b0b0b0ULL;   // 普通数据段
    const uint64_t TPX4_LAST_HEADER = 0xc0c0c0c0d0d0d0d0ULL;  // 每个 T0 最后一个小包
    const uint64_t PACKET_END_MAGIC = 0xe0e0e0e0f0f0f0f0ULL;  // 包尾
    // 每个 T0(对应一个 PID) 在每个通道上拆成的包数
    // 简化模拟：每个 ring 每个 PID 只生成 4 个小包
    // SID 从 1 开始，最后一个包的 SID = 包总数
    const uint16_t PACKETS_PER_PID_PER_RING = 4;
    // 从配置获取包大小（KB），转换为64bit words数量
    // 包大小(KB) * 1024 / 8 = 64bit words数量
    // 需要减去头部56字节(7个64bit words)
    uint32_t packetSizeKB = simPacketSizeKB.load(std::memory_order_relaxed);
    const uint64_t DATA_WORDS_PER_PACKET = (packetSizeKB * 1024 / 8) - 7; // TPX4 data 中的 64bit 数量

    std::lock_guard<std::mutex> lock(simMutex);

    if (ringIndex < 0 || !pRs || static_cast<size_t>(ringIndex) >= pRs->size()) {
        return 0;
    }
    if (simSidPerRing.size() != pRs->size()) {
        simSidPerRing.assign(pRs->size(), 1); // 从 1 开始
    }

    uint16_t sid = simSidPerRing[ringIndex];
    if (sid > PACKETS_PER_PID_PER_RING) {
        // 避免越界，强制回到 1
        sid = 1;
        simSidPerRing[ringIndex] = 1;
    }

    bool isLastPacketForThisRing = (sid == PACKETS_PER_PID_PER_RING);

    uint64_t header = isLastPacketForThisRing ? TPX4_LAST_HEADER
                                              : TPX4_DATA_HEADER;

    // 使用 simPidCounter 作为 T0/PID 的基准
    uint64_t pid = simPidCounter;

    // 简单构造一个单调递增的 T0 / T0_sync，确保每个 PID 对应一个 T0
    uint64_t t0 = pid * 1000 + static_cast<uint64_t>(ringIndex);
    uint64_t t0_sync = t0 + 100;

    // 构造 PID+SID+FEB ID+TPX4 ID 的 64bit 字
    // 高 48 位: PID
    // 中间 9 位: SID (从 0 开始)
    // 低 5 位: FEB ID
    // 低 2 位: TPX4 ID
    uint64_t febId = static_cast<uint64_t>(ringIndex & 0x1F); // 简单使用 ringIndex
    uint64_t tpx4Id = 0;                                      // 固定为 0

    uint64_t pidSidFebWord = 0;
    pidSidFebWord |= (pid & ((1ULL << 48) - 1)) << 16;             // PID
    pidSidFebWord |= (static_cast<uint64_t>(sid) & 0x1FF) << 7;    // SID
    pidSidFebWord |= (febId & 0x1FULL) << 2;                       // FEB ID
    pidSidFebWord |= (tpx4Id & 0x3ULL);                            // TPX4 ID

    uint64_t sizeField = DATA_WORDS_PER_PACKET; // 多少个 64bit TPX4 数据

    uint32_t packetBytes = 56 +
                           static_cast<uint32_t>(DATA_WORDS_PER_PACKET * 8);
    if (packetBytes > maxBytes) {
        return 0;
    }

    uint8_t *ptr = buffer;

    auto write_u64 = [&ptr](uint64_t v) {
        *reinterpret_cast<uint64_t *>(ptr) = v;
        ptr += sizeof(uint64_t);
    };

    // 包头部分: head / T0 / T0_sync / PID+SID+FEB+TPX4ID / size
    write_u64(header);
    write_u64(t0);
    write_u64(t0_sync);
    write_u64(pidSidFebWord);
    write_u64(sizeField);

    // TPX4 data: 这里用简单的递增模式填充，占位即可
    for (uint64_t i = 0; i < DATA_WORDS_PER_PACKET; ++i) {
        uint64_t value = (pid << 32) | (static_cast<uint64_t>(sid) << 16) |
                         (static_cast<uint64_t>(ringIndex) & 0xFFFF);
        value ^= i; // 略微变化，避免所有字完全相同
        write_u64(value);
    }

    // 校验和：当前解析链路未使用，先写 0 占位
    write_u64(0);

    // 包尾魔数
    write_u64(PACKET_END_MAGIC);

    // 更新模拟状态
    simSidPerRing[ringIndex] = sid + 1;
    if (isLastPacketForThisRing) {
        // 该 ring 已完成当前 PID 的最后一个小包
        ++simRingsCompletedForPid;
        if (simRingsCompletedForPid >= pRs->size()) {
            // 所有 ring 都完成了当前 PID，对应一个 T0 结束
            simRingsCompletedForPid = 0;
            ++simPidCounter;
            std::fill(simSidPerRing.begin(), simSidPerRing.end(), 1); // 重置为 1
        }
    }

    return packetBytes;
}

/**
 * @brief 初始化 DmaControl 对象并获取 DMA 句柄。
 */
void DMAClient::InitDma() {
    pDma = new DmaControl();
    // 检查 pDma 是否成功创建
    if(!pDma) {
        std::cerr << "Error: Failed to create DmaControl object." << std::endl;
        return;
    }
}

/**
 * @brief 扫描并配置 DMA 设备。
 */
void DMAClient::configDma() {
    if(!pDma) {
        std::cerr << "Error: DmaControl not initialized. Call InitDma() first." << std::endl;
        return;
    }
    const uint64_t DDRSize = 1024ULL * 1024 * 1024 * 2; // 2GB
    pDma->scanDevices();
    
    // 检查是否有可用设备
    if (pDma->getDeviceInfo().empty()) {
        printf("未找到任何 XDMA 设备。\n");
        return;
    }

    int dev_index;
    printf("请输入要打开的设备的索引: ");
    std::cin >> dev_index;

    // 检查索引有效性
    if (dev_index < 0 || dev_index >= pDma->getDeviceInfo().size()) {
        printf("无效的设备索引: %d\n", dev_index);
        return;
    }
    pDma->openDevice(dev_index);
    pDma->resetUserLogic();
    pDma->configureDmaMode(DmaChannelNum, DDRSize, 0);
    pDma->resetLogAC();
    
    m_handle = pDma->getHandle();
    if(!m_handle) {
        std::cerr << "Error: Failed to get DMA handle." << std::endl;
    }
}

/**
 * @brief 启动数据写入过程。
 * 为向量中的每一个 dataRing 创建一个独立的写入线程。
 */
void DMAClient::start() {
    if (runCtrl) {
        std::cout << "DMAClient is already running." << std::endl;
        return;
    }
    
    // ================== 新增的核心安全检查 ==================
    if (!simulationEnabled && !m_handle) {
        std::cerr << "CRITICAL ERROR: m_handle is null. Did you forget to call InitDma() and configDma() before start()?" << std::endl;
        return;
    }
    
    if (!pRs || pRs->empty()) {
        std::cerr << "CRITICAL ERROR: Data rings vector is null or empty. Cannot start." << std::endl;
        return;
    }

    for (size_t i = 0; i < pRs->size(); ++i) {
        if (!(*pRs)[i]) {
            std::cerr << "CRITICAL ERROR: Pointer to dataRing at index " << i << " is null. Cannot start." << std::endl;
            return;
        }
    }
    // ========================================================
    
    runCtrl = true;
    std::cout << "Starting DMA write threads..." << std::endl;

    // 为每个数据环创建一个写入线程
    for (int i = 0; i < pRs->size(); ++i) {
       writeRings.push_back(std::thread(&DMAClient::writeRingFunc, this, i));
   }
    
    std::cout << writeRings.size() << " write threads started." << std::endl;
}

/**
 * @brief 线程函数，负责从一个 DMA 通道读取数据并写入对应的环形缓冲区。
 * @param ringIndex 当前线程负责的环形缓冲区的索引，同时也作为 DMA 通道号。
 */
void DMAClient::writeRingFunc(int ringIndex) {
    const int dma_channel = ringIndex;
    dataRing* pRing = (*pRs)[dma_channel];

    if (!pRing) {
        std::cerr << "Error: Ring at index " << dma_channel << " is null. Thread is exiting." << std::endl;
        return;
    }
    uint64_t total_bytes_in_interval = 0; // 用于在一个统计周期内累积字节数
    auto last_stat_time = std::chrono::steady_clock::now(); // 上次统计时间的记录点
    const auto stat_interval = std::chrono::seconds(1); // 定义统计间隔为1秒
    uint64_t consecutive_write_null = 0;
    uint64_t last_diag_print_ns = 0;
    bool printed_first_null_diag = false;

    while (runCtrl) {
        try {
            void* pWrite = pRing->getWrite(read_size);
           // std::cout<<"start try write"<<std::endl; 
            if (!pWrite) {
                consecutive_write_null++;
                if (static_cast<size_t>(dma_channel) < kDiagMaxRings) {
                    monitor_daq_dataRing_last_write_null_ns[dma_channel].store(steadyNowNs(), std::memory_order_relaxed);
                }

                // Diagnostics:
                // - Print immediately on the first NULL (so you always see at least one line).
                // - Then throttle to at most once per second per ring.
                uint64_t now_ns = steadyNowNs();
                if (!printed_first_null_diag || (now_ns - last_diag_print_ns >= 1'000'000'000ULL)) {
                    printed_first_null_diag = true;
                    last_diag_print_ns = now_ns;
                    uint64_t bytes_in = 0, bytes_out = 0, last_pop_ns = 0, last_write_ns = 0;
                    if (static_cast<size_t>(dma_channel) < kDiagMaxRings) {
                        bytes_in = monitor_daq_dataRing_bytes_in[dma_channel].load(std::memory_order_relaxed);
                        bytes_out = monitor_daq_dataRing_bytes_out[dma_channel].load(std::memory_order_relaxed);
                        last_pop_ns = monitor_daq_dataRing_last_pop_ns[dma_channel].load(std::memory_order_relaxed);
                        last_write_ns = monitor_daq_dataRing_last_write_ns[dma_channel].load(std::memory_order_relaxed);
                    }
                    uint64_t pending = (bytes_in >= bytes_out) ? (bytes_in - bytes_out) : 0;
                    unsigned int ring_cap = pRing->getRingSize();
                    double util = ring_cap ? (100.0 * (double)pending / (double)ring_cap) : 0.0;
                    double since_pop_s = last_pop_ns ? (double)(now_ns - last_pop_ns) / 1e9 : -1.0;
                    double since_write_s = last_write_ns ? (double)(now_ns - last_write_ns) / 1e9 : -1.0;

                    // Use stderr to avoid interleaving with the high-frequency "pWrite is null" stdout spam.
                    fprintf(stderr,
                            "[DMAClient][DIAG] Ring[%d] getWrite(%u) NULL, consecutive=%lu, est_pending=%luB (%.1f%% of %uB), since_last_pop=%.3fs, since_last_write=%.3fs\n",
                            dma_channel, read_size,
                            (unsigned long)consecutive_write_null,
                            (unsigned long)pending, util, ring_cap,
                            since_pop_s, since_write_s);
                    fflush(stderr);
                }
                std::this_thread::sleep_for(std::chrono::microseconds(100));
                std::cout << "pWrite is null" << std::endl;
                continue; 
            }
            consecutive_write_null = 0;

            if (simulationEnabled) {
                // 在模拟模式下，按照 TPX4 数据格式写入一个模拟数据包
                uint32_t written = generateSimulationPacket(
                    dma_channel,
                    reinterpret_cast<uint8_t *>(pWrite),
                    read_size);
                if (written > 0) {
                    pRing->afterWrite(written);
                    total_bytes_in_interval += written;
                    if (static_cast<size_t>(dma_channel) < kDiagMaxRings) {
                        monitor_daq_dataRing_bytes_in[dma_channel].fetch_add(written, std::memory_order_relaxed);
                        monitor_daq_dataRing_last_write_ns[dma_channel].store(steadyNowNs(), std::memory_order_relaxed);
                    }
                } else {
                    // 如果生成失败，稍作等待避免忙等
                    std::this_thread::sleep_for(
                        std::chrono::milliseconds(1));
                }

                uint64_t intervalUs = simPacketIntervalUs.load(std::memory_order_relaxed);
                if (intervalUs > 0) {
                    std::this_thread::sleep_for(
                        std::chrono::microseconds(intervalUs));
                }
            } else {
                uint32_t actual_read_count = 0;
                int err = xdmav2_handle_dma_read(m_handle, dma_channel,
                                           reinterpret_cast<uint8_t*>(pWrite),
                                           0,read_size, &actual_read_count);
                if (err != 0) {
                     std::cerr << "Ring[" << dma_channel << "] DMA read error: " << err << std::endl;
                     std::this_thread::sleep_for(std::chrono::milliseconds(1));
                     continue;
                }
                if (actual_read_count != 0) {
                    pRing->afterWrite(actual_read_count);
                    total_bytes_in_interval += actual_read_count;
                    if (static_cast<size_t>(dma_channel) < kDiagMaxRings) {
                        monitor_daq_dataRing_bytes_in[dma_channel].fetch_add(actual_read_count, std::memory_order_relaxed);
                        monitor_daq_dataRing_last_write_ns[dma_channel].store(steadyNowNs(), std::memory_order_relaxed);
                    }
                    
                    //std::cerr<<"buffer "<<dma_channel<<"i: "<<"actual_read_count:"<<actual_read_count<<std::endl;        
                }
            }

            // ================== 定期计算并报告速度 ==================
            auto now = std::chrono::steady_clock::now();
            auto elapsed = now - last_stat_time;
            // 检查自上次报告以来是否已过去足够长的时间
            if (elapsed >= stat_interval) {
                // 将时间差转换为浮点数表示的秒
                std::chrono::duration<double> elapsed_seconds = elapsed;
                // 计算速度 (MB/s)
                double speed_mbps = (total_bytes_in_interval / (1024.0 * 1024.0)) / elapsed_seconds.count();

                // 使用 printf 保持与原代码风格一致，并刷新输出确保立即显示
                printf("Ring[%d] 写入速度: %.2f MB/s (%s)\n", dma_channel, speed_mbps,
                       simulationEnabled ? "SIM" : "DMA");
                fflush(stdout);

                // 为下一个统计间隔重置计数器和计时器
                total_bytes_in_interval = 0;
                last_stat_time = now;
            }
            // ==========================================================

        } catch (const std::exception &e) {
            std::cerr << "Ring[" << dma_channel << "] write thread exception: " << e.what() << std::endl;
            runCtrl = false;
        } catch (...) {
            std::cerr << "Ring[" << dma_channel << "] write thread caught an unknown exception." << std::endl;
            runCtrl = false;
        }
    }
    std::cout << "Thread for ring " << dma_channel << " finished." << std::endl;
}


/**
 * @brief 停止所有数据写入线程。
 */
void DMAClient::stop() {
    if (!runCtrl) {
        // std::cout << "DMAClient is not running." << std::endl;
        return;
    }
    
    std::cout << "Stopping DMA write threads..." << std::endl;
    runCtrl = false;
    
    for (auto& thread : writeRings) {
        if (thread.joinable()) {
            thread.join();
        }
    }
    
    writeRings.clear();
    std::cout << "All DMA write threads stopped." << std::endl;
}
