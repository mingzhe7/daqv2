#include "DMAClient.h"
#include <iostream>
#include <stdexcept> // 用于 std::invalid_argument
#include <chrono>    // 用于 std::chrono::milliseconds
#include <atomic>
#include <cmath>     // 用于 sin()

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
      simPidPerRing(), simRingsCompletedForPid(0),
      simPacketIntervalUs(1000), simPacketSizeKB(32) {  // 1ms 间隔，32KB 包
    printf("Creating DMAClient...\n");
    if (!pRs) {
        throw std::invalid_argument("pRings cannot be null");
    }

    // 初始化每个 ring 的独立 PID/SID 计数器
    simSidPerRing.assign(pRs->size(), 0);
    simPidPerRing.assign(pRs->size(), 0);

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
            simPidPerRing.assign(pRs->size(), 0);
        } else {
            simSidPerRing.clear();
            simPidPerRing.clear();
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

// ============================================================================
// TPX4 反向编码：从目标 (Col, Row, ToT, ToA) 构造 parse64bit 可正确解析的 64 位数据
// ============================================================================

/**
 * @brief 简单快速伪随机数生成器 (xorshift32)
 *
 * 用于在模拟中生成确定性随机坐标，避免使用 rand() 的锁和不可复现性。
 */
static uint32_t xorshift32(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

/**
 * @brief 将目标像素坐标 (Col, Row) 和物理量 (ToT, ToA) 反向编码为 TPX4 64位数据
 *
 * 这是 eventBuilder_kernel_warp_opt.cu 中 parse64bit() 的严格逆运算。
 * 编码后的 64 位数据经过 GPU 事件构建内核解析后，
 * 能够还原出完全一致的 Col/Row/ToT/ToA 值。
 *
 * 坐标转换逻辑（parse64bit 正向）：
 *   if (Top==0): Eoc=EoC, Sp=SPGroup, Pix=Pixel
 *   if (Top==1): Eoc=223-EoC, Sp=15-SPGroup, Pix=31-Pixel
 *   Col = 2*Eoc + (Pix%8)/4
 *   Row = Pix%4 + (Pix/8)*4 + Sp*16 + Top*256
 *
 * 反向推导：
 *   Top      = (Row >= 256) ? 1 : 0
 *   effRow   = Row % 256
 *   Eoc_eff  = Col / 2
 *   Sp_eff   = effRow / 16
 *   pixContrib = effRow % 16
 *   highPart = pixContrib / 4      （对应 Pix/8）
 *   lowPart  = pixContrib % 4      （对应 Pix%4）
 *   colParity = Col % 2            （对应 (Pix%8)/4）
 *   Pix_eff  = highPart*8 + lowPart + colParity*4
 *
 *   if (Top==0): EoC=Eoc_eff, SPGroup=Sp_eff, Pixel=Pix_eff
 *   if (Top==1): EoC=223-Eoc_eff, SPGroup=15-Sp_eff, Pixel=31-Pix_eff
 *
 * @param col  目标列坐标 [0, 447]
 * @param row  目标行坐标 [0, 511]
 * @param tot  脉冲宽度 [0, 2047] (11 位)
 * @param toa  到达时间 [0, 65535] (16 位)
 * @return 编码后的 TPX4 64 位数据字
 */
static uint64_t encodeTPX4Word(int col, int row, uint16_t tot, uint16_t toa) {
    int top = (row >= 256) ? 1 : 0;
    int effRow = row % 256;

    int eoc_eff  = col / 2;
    int sp_eff   = effRow / 16;
    int pixContrib = effRow % 16;
    int highPart = pixContrib / 4;
    int lowPart  = pixContrib % 4;
    int colParity = col % 2;
    int pix_eff  = highPart * 8 + lowPart + colParity * 4;

    int eoc, spgroup, pixel;
    if (top == 0) {
        eoc     = eoc_eff;
        spgroup = sp_eff;
        pixel   = pix_eff;
    } else {
        eoc     = 223 - eoc_eff;
        spgroup = 15  - sp_eff;
        pixel   = 31  - pix_eff;
    }

    uint64_t data = 0;
    data |= (static_cast<uint64_t>(top)     & 0x1)    << 63;
    data |= (static_cast<uint64_t>(eoc)     & 0xFF)   << 55;
    data |= (static_cast<uint64_t>(spgroup) & 0xF)    << 51;
    // SPixel 置 0，不影响 Col/Row 计算
    data |= (static_cast<uint64_t>(pixel)   & 0x1F)   << 46;
    data |= (static_cast<uint64_t>(toa)     & 0xFFFF) << 30;
    // ufToA_start, ufToA_stop, fToA_rise, fToA_fall 置 0
    data |= (static_cast<uint64_t>(tot)     & 0x7FF)  << 1;
    // Pileup = 0

    return data;
}

// ============================================================================
// 条纹模式数据生成
// ============================================================================

/**
 * @brief 生成水平条纹模式的模拟数据包
 *
 * 条纹规则（以单芯片 512×448 为例）：
 *   - 条纹宽度 STRIPE_WIDTH = 32 行
 *   - 偶数条纹（0, 2, 4...）：密集区域，每个数据字随机落在该条纹行内
 *   - 奇数条纹（1, 3, 5...）：空白区域，不生成命中
 *   - Col 在 [0, CHIP_COLS) 内均匀分布
 *   - ToT 随条纹 Row 呈正弦调制，产生亮度渐变效果
 *   - ToA 设为固定值，保证 TOF 计算可预测
 *
 * 最终热力图效果：清晰的水平亮/暗交替条纹带，
 * 亮带内部有从上到下的正弦亮度渐变。
 */
uint32_t DMAClient::generateSimulationPacket(int ringIndex, uint8_t *buffer,
                                             uint32_t maxBytes) {
    if (!buffer || maxBytes < 56) {
        return 0;
    }

    const uint64_t TPX4_DATA_HEADER = 0xa0a0a0a0b0b0b0b0ULL;
    const uint64_t TPX4_LAST_HEADER = 0xc0c0c0c0d0d0d0d0ULL;
    const uint64_t PACKET_END_MAGIC = 0xe0e0e0e0f0f0f0f0ULL;
    const uint16_t PACKETS_PER_PID_PER_RING = 4;

    uint32_t packetSizeKB = simPacketSizeKB.load(std::memory_order_relaxed);
    const uint64_t DATA_WORDS_PER_PACKET = (packetSizeKB * 1024 / 8) - 7;

    // 条纹参数
    const int CHIP_ROWS = 512;
    const int CHIP_COLS = 448;   // EoC 0~223 → Col 0~447
    const int STRIPE_WIDTH = 32; // 每条纹宽 32 行
    const int NUM_STRIPES = CHIP_ROWS / STRIPE_WIDTH; // 16 条

    // 每个 ring 独立管理 PID/SID，无需全局锁，避免 PID 不同步
    if (ringIndex < 0 || !pRs || static_cast<size_t>(ringIndex) >= pRs->size()) {
        return 0;
    }
    if (simPidPerRing.size() != pRs->size()) {
        simPidPerRing.assign(pRs->size(), 0);
        simSidPerRing.assign(pRs->size(), 1);
    }

    uint16_t sid = simSidPerRing[ringIndex];
    if (sid > PACKETS_PER_PID_PER_RING) {
        sid = 1;
        simSidPerRing[ringIndex] = 1;
    }

    bool isLastPacketForThisRing = (sid == PACKETS_PER_PID_PER_RING);
    uint64_t header = isLastPacketForThisRing ? TPX4_LAST_HEADER
                                              : TPX4_DATA_HEADER;

    uint64_t pid = simPidPerRing[ringIndex];
    uint64_t t0 = pid * 1000 + static_cast<uint64_t>(ringIndex);
    uint64_t t0_sync = t0 + 100;

    uint64_t febId  = static_cast<uint64_t>(ringIndex & 0x1F);

    // 一个 DMA 通道对应一个 TPX4 芯片，与真实硬件一致
    uint64_t tpx4Id = static_cast<uint64_t>(ringIndex % 4);

    uint64_t pidSidFebWord = 0;
    pidSidFebWord |= (pid & ((1ULL << 48) - 1)) << 16;
    pidSidFebWord |= (static_cast<uint64_t>(sid) & 0x1FF) << 7;
    pidSidFebWord |= (febId & 0x1FULL) << 2;
    pidSidFebWord |= (tpx4Id & 0x3ULL);

    uint64_t sizeField = DATA_WORDS_PER_PACKET;

    uint32_t packetBytes = 56 + static_cast<uint32_t>(DATA_WORDS_PER_PACKET * 8);
    if (packetBytes > maxBytes) {
        return 0;
    }

    uint8_t *ptr = buffer;
    auto write_u64 = [&ptr](uint64_t v) {
        *reinterpret_cast<uint64_t *>(ptr) = v;
        ptr += sizeof(uint64_t);
    };

    // 包头
    write_u64(header);
    write_u64(t0);
    write_u64(t0_sync);
    write_u64(pidSidFebWord);
    write_u64(sizeField);

    // 用 pid + ringIndex + sid + tpx4Id 作为 PRNG 种子
    uint32_t rng = static_cast<uint32_t>(pid * 7919 + ringIndex * 104729 + sid * 31 + tpx4Id * 65537);
    if (rng == 0) rng = 1;

    // ToA 固定值，方便 TOF 验证
    const uint16_t fixedToA = 5000;

    // 生成条纹模式的 TPX4 数据字
    // 每个数据字的 Col/Row 都是芯片内局部坐标 [0,448) × [0,512)
    // 聚合 kernel 会根据包头的 TPX4_ID 自动加上芯片偏移拼成全局图像
    for (uint64_t i = 0; i < DATA_WORDS_PER_PACKET; ++i) {
        uint32_t r1 = xorshift32(rng);
        uint32_t r2 = xorshift32(rng);

        // 选择一个偶数条纹索引 (0, 2, 4, ..., 14)
        int stripeIdx = (r1 % (NUM_STRIPES / 2)) * 2;
        int stripeBase = stripeIdx * STRIPE_WIDTH;

        // 行：在条纹内均匀分布
        int row = stripeBase + static_cast<int>(r2 % STRIPE_WIDTH);

        // 列：均匀分布
        uint32_t r3 = xorshift32(rng);
        int col = static_cast<int>(r3 % CHIP_COLS);

        // ToT：正弦调制，让条纹有亮度渐变
        double phase = M_PI * static_cast<double>(row - stripeBase) / STRIPE_WIDTH;
        uint16_t tot = static_cast<uint16_t>(200 + 1800 * std::sin(phase));

        write_u64(encodeTPX4Word(col, row, tot, fixedToA));
    }

    // 校验和（未使用）
    write_u64(0);
    // 包尾
    write_u64(PACKET_END_MAGIC);

    // 更新该 ring 的模拟状态（独立于其他 ring）
    simSidPerRing[ringIndex] = sid + 1;
    if (isLastPacketForThisRing) {
        // 该 ring 完成了当前 PID 的所有包，推进到下一个 PID
        ++simPidPerRing[ringIndex];
        simSidPerRing[ringIndex] = 1;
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
