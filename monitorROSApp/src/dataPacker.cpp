#include "dataPacker.h"
#include <iomanip>
#include <chrono>
#include <thread>
#include <atomic> // 确保包含 <atomic>

// Diagnostics counters (defined in DMAClient.cpp; declared here as extern).
// Do NOT move these into base classes; they are for runtime diagnosis only.
namespace {
constexpr size_t kDiagMaxRings = 16;
static inline uint64_t steadyNowNs() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}
} // namespace

extern std::atomic<uint64_t> monitor_daq_dataRing_bytes_in[kDiagMaxRings];
extern std::atomic<uint64_t> monitor_daq_dataRing_bytes_out[kDiagMaxRings];
extern std::atomic<uint64_t> monitor_daq_dataRing_last_write_ns[kDiagMaxRings];
extern std::atomic<uint64_t> monitor_daq_dataRing_last_pop_ns[kDiagMaxRings];
extern std::atomic<uint64_t> monitor_daq_dataRing_last_write_null_ns[kDiagMaxRings];

// 构造函数，使用vector<dataRing*>
dataPacker::dataPacker(std::vector<dataRing*> *pRings, cudaRing1D *pR1)
    : dataPackerBase(pRings, pR1),
      isConfigured(false),
      packetSize(0),
      headerSize(32),  // bar 中的包头不含 magic word（8B），实际头=T0+T0_sync+PID_SID+size=32B
      footerSize(sizeof(uint64_t)),
      debugLevel(0),
      endSize(3*sizeof(uint64_t)), // bar 末尾=checksum(8B)+tail(8B)+溢出(8B)=24B
      runCtrl(false),has_end_marker_packet(false) { // 初始化 runCtrl
      // 初始化 return_queues，为每个 ring 初始化一个队列
      return_queues.reserve(pRings->size());
      for (size_t i = 0; i < pRings->size(); ++i) {
            return_queues.emplace_back(std::make_unique<ThreadSafeQueue<returnData>>());
    }
}

// 析构函数
dataPacker::~dataPacker() {
    // 确保在析构前停止所有线程
    if (runCtrl) {
        stop();
    }
    // 释放资源
    release();
}

// 初始化方法
int dataPacker::init() {
    if (!pRings || !pPointer) {
        std::cerr << "Error: pRings or pPointer is NULL" << std::endl;
        return -1;
    }
    
    if (pRings->empty()) {
        std::cerr << "Error: No rings available in pRings vector" << std::endl;
        return -1;
    }
    
    std::cout << "dataPacker initialized with " << pRings->size() << " rings" << std::endl;
    isConfigured = true;
    return 0;
}

// 释放资源方法
int dataPacker::release() {
    // 这里可以添加任何需要释放的资源
    std::cout << "dataPacker resources released" << std::endl;
    return 0;
}

// 配置方法
int dataPacker::configure() {
    // 在这里设置配置项
    isConfigured = true;
    std::cout << "dataPacker configured" << std::endl;
    return 0;
}

// 退出方法
int dataPacker::exit() {
    // 如果线程正在运行，先停止它
    if (runCtrl) {
        stop();
    }
    std::cout << "dataPacker exited" << std::endl;
    return 0;
}

// 启动方法
int dataPacker::start() {
    // if (!isConfigured) {
    //     std::cerr << "Error: dataPacker not configured" << std::endl;
    //     return -1;
    // }
    
    if (runCtrl) {
        std::cout << "dataPacker already running" << std::endl;
        return 1;
    }
    
    // 设置运行标志
    runCtrl = true;

    // 重置所有内部队列，清除上一轮 stop() 设置的 stopped_ 标记
    channel_queue.reset();
    packet_queue.reset();
    completed_group_queue.reset();
    for (auto& q : return_queues) {
        if (q) q->reset();
    }

    // 为每个dataRing启动一个独立的处理线程
    for (size_t i = 0; i < pRings->size(); ++i) {
        ringProcessingThreads.emplace_back(&dataPacker::runRingProcessing, this, i);
    }
    groupingThread = std::thread(&dataPacker::groupingThreadFunc, this);

    // 启动数据聚合线程
    dataAggregateThread = std::thread(&dataPacker::aggregateDataThreadFunc, this); //

    std::cout << "dataPacker started with " << ringProcessingThreads.size() << " ring processing threads" << std::endl;
    return 0;
}

// 停止方法
int dataPacker::stop() {
    if (!runCtrl) {
        std::cout << "dataPacker already stopped" << std::endl;
        return 1;
    }
    
    // 清除运行标志
    runCtrl = false;
    has_end_marker_packet.store(true);
    group_cv.notify_all();
    // 等待所有环形缓冲区处理线程结束
    for (auto& t : ringProcessingThreads) {
        if (t.joinable()) {
            t.join();
        }
    }
    ringProcessingThreads.clear(); // 清空线程容器
    // 等待组装线程结束
    if (groupingThread.joinable()) {
        groupingThread.join();
    }

    // 等待数据聚合线程结束
    if (dataAggregateThread.joinable()) {
        dataAggregateThread.join();
    }
    
    std::cout << "dataPacker stopped" << std::endl;
    return 0;
}

//处理单个环形缓冲区的运行方法
void dataPacker::runRingProcessing(size_t ringIndex) {
    // 定义常量
    const unsigned int HEADER_SIZE = 40; // 头部信息，包含head(8B)+T0(8B)+T0_sync(8B)+PID(8B，48位有效)+SID+FEB ID+TPX4 ID+size(8B)
    
   
    // 线程局部存储，用于缓存数据包
    std::map<uint64_t, LocalChannelGroupState> local_channel_groups;
    // 定义解析状态
    enum ParseState {
        SEEKING_HEADER, // 寻找包头
        VERIFY_TAIL     // 验证包尾
    };

    dataRing* currentRing = (*pRings)[ringIndex];
    if (!currentRing) {
        std::cerr << "Error: Ring at index " << ringIndex << " is NULL." << std::endl;
        return;
    }
    
    ParseState state = SEEKING_HEADER;
    uint32_t packetSize = 0;
    uint64_t pid = 0;
    uint16_t sid = 0;
    uint32_t expect_nByte = HEADER_SIZE; // 初始期望读取的字节数
    uint8_t headerBuffer[HEADER_SIZE]; // 用于存储头部40字节数据
    void *packet_ptr = nullptr;
    bool isFirstInvalid = true;
    int  lastSnap = 0; // 初始化 lastSnap
    size_t pushSize = 0;
    
    // 环形缓冲区指针管理
    uint64_t ringSnap = 0, readSnap = 0;
    
    while (runCtrl) { // 使用原子变量 runCtrl 控制线程运行
        try {
            // 创建快照
            ringSnap = currentRing->setSnap();

            if (ringSnap <= readSnap) {
                // 没有新数据
              //std::cout<<"no new data"<<std::endl;
                currentRing->popSnap(0); // 放弃当前快照
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }

            

            //    std::cout<<"+++++++++start deal data+++++++++" <<std::endl;
            // 初始化解析状态
            bool isPackingReady = true;


            while (isPackingReady && runCtrl) {
                // 检查是否有足够的数据可读
                bool ready = (ringSnap >= (readSnap + expect_nByte)) ? true : false;

                if (!ready) {
                    isPackingReady = false;
                    continue;
                }

                //std::cout<<"Ring["<<ringIndex<<"] ready to read data"<<"readSnap:"<<readSnap<<std::endl;

                // 根据当前状态处理数据
                switch (state) {
                case SEEKING_HEADER: {
                    // 读取40字节的头部信息
                    size_t readSize = currentRing->snapRead(headerBuffer, readSnap, HEADER_SIZE);
                    if (readSize < HEADER_SIZE) {
                        isPackingReady = false;
                        break;
                    }

                    // 检查包头魔数（前8字节）
                    uint64_t header = *reinterpret_cast<uint64_t *>(headerBuffer);

                    // 临时调试：打印前10个包的header
                    static uint64_t packet_count[4] = {0};
                    if (++packet_count[ringIndex] <= 10) {
                        std::cout << "Ring[" << ringIndex << "] packet #" << packet_count[ringIndex]
                                  << " header: 0x" << std::hex << header << std::dec << std::endl;
                    }

                    if (header == TPX4_DATA_HEADER || header == TPX4_LASTROUND_HEADER) {
                        uint ptr_offset = 8;
                        packet_ptr = currentRing->getSnapPtr(readSnap, ptr_offset);
                        
                        // 解析PID和SID
                        parseTpx4Header(headerBuffer, pid, sid);
                        
                        // 从headerBuffer中的第5个8字节(索引32-39)中提取size字段
                        uint64_t sizeField = *reinterpret_cast<uint64_t *>(headerBuffer + 32);
                        // uint16_t tpx4_data_size = sizeField; // 低16位有效

                        // 计算整个包的大小 = 头部 + TPX4数据 + 校验和 + 包尾
                        packetSize = 56 + sizeField * 8; // 注意这里 sizeField 已经是 uint64_t
                        
                        state = VERIFY_TAIL; // 下一步检查包尾
                        expect_nByte = packetSize-HEADER_SIZE; // 期望读取的字节数为包大小减去头部大小
                        readSnap += HEADER_SIZE; // 更新读取位置
                        pushSize += HEADER_SIZE; // 更新推送大小
                        // if (ringIndex == 0) {
                        //     std::cout << "Ring[" << ringIndex << "] found valid header at offset "
                        //               << readSnap - HEADER_SIZE
                        //               <<"packet_ptr: " << std::hex<<packet_ptr
                        //               << ", PID: " << std::dec << pid
                        //               <<",ringSnap: " << ringSnap
                        //               << ", SID: " << std::dec << sid
                        //               << ", packet size: " << packetSize
                        //               << ", readSnap: " << readSnap << std::endl;
                        // }

                    } else {
                        readSnap += 8; // 跳过8字节，继续寻找包头
                        pushSize += 8; // 更新推送大小
                        expect_nByte = HEADER_SIZE;
                        state = SEEKING_HEADER;
                        
                        if (isFirstInvalid&&ringIndex == 0) {
                            isFirstInvalid = false;
                            // 记录无效包信息
                            //if (debugLevel > 0) {
                                std::cout << "////////Ring[" << ringIndex << "] 无效包头，继续寻找下一个包头" << std::endl;
                                std::cout << "Ring[" << ringIndex << "] Invalid header: 0x" 
                                          << std::hex << std::setw(16)
                                          << std::setfill('0') << header << std::dec << std::endl;
                        //    }
                        }
                    }
                    break;
                }

                case VERIFY_TAIL: {
                    // 读取并验证包尾
                    uint64_t tailMagic;
                    size_t tailReadSize = currentRing->snapRead(
                        &tailMagic, readSnap  + expect_nByte-sizeof(uint64_t), //readSnap + packetSize - sizeof(uint64_t) -HEADER_SIZE
                        sizeof(uint64_t));

                    // 临时调试：打印前10个包的tail验证
                    static uint64_t tail_count[4] = {0};
                    if (++tail_count[ringIndex] <= 10) {
                        std::cout << "Ring[" << ringIndex << "] packet #" << tail_count[ringIndex]
                                  << " tail: 0x" << std::hex << tailMagic
                                  << ", expected: 0x" << PACKET_END_MAGIC << std::dec << std::endl;
                    }
                    // if(ringIndex == 0) {
                    //     std::cout<<"Ring["<<ringIndex<<"] ready to read tail data"<<"readSnap:"<<readSnap<<std::endl;
                    // }
                    // if(ringIndex==0){
                    //     std::cout<<"tailReadSize: "<<tailReadSize<<std::endl;
                    //     std::cout<<"readSnap  + expect_nByte-sizeof(uint64_t)"<<readSnap  + expect_nByte-sizeof(uint64_t)<<std::endl;
                    //     std::cout<<"readSnap: "<<readSnap<<std::endl;
                    //     std::cout<<"ringSnap: "<<ringSnap<<std::endl;
                    //     uint ptr_offset = 8;
                    //     void *ringSnapptr = nullptr;
                    //      ringSnapptr= currentRing->getSnapPtr(0, ptr_offset);
                    //     std::cout<<"ringSnap ptr: "<<std::hex<<ringSnapptr<<std::dec<<std::endl;

                    // }

                    if (tailReadSize < sizeof(uint64_t)) {
                        isPackingReady = false;
                        state=VERIFY_TAIL;
                        //expect_nByte = sizeof(uint64_t);
                        break;
                    }
                    //uint64_t tailMagicptr = *reinterpret_cast<uint64_t*>(packet_ptr + expect_nByte - sizeof(uint64_t));
                    //std::cout<<"tailMagic: "<<std::hex<<tailMagic<<std::dec<<std::endl;
                    //std::cout<<"tailMagicptr: "<<std::hex<<tailMagicptr<<std::dec<<std::endl;
                    if (tailMagic == PACKET_END_MAGIC) {
                        pushSize += packetSize-HEADER_SIZE;
                        readSnap += packetSize-HEADER_SIZE;
                        isFirstInvalid = true;

                        // 临时调试：打印前10个成功验证的包
                        static uint64_t success_count[4] = {0};
                        if (++success_count[ringIndex] <= 10) {
                            std::cout << "Ring[" << ringIndex << "] SUCCESS packet #" << success_count[ringIndex]
                                      << " PID=" << pid << " SID=" << sid << " size=" << packetSize << std::endl;
                        }

                        // 包尾验证成功，处理完整包
                        PacketInfo packet;
                        packet.head = *reinterpret_cast<uint64_t *>(headerBuffer);
                        packet.ptr = static_cast<char *>(packet_ptr);
                        packet.pid = pid;
                        packet.sid = sid;
                        packet.size = packetSize;
                        packet.ringIndex = ringIndex;
                        packet.pushSize = pushSize; 
                        //  if ( packetSize==40&& ringIndex == 0) { // 只在特定条件下打印，避免日志刷屏
                        //     std::cout << "\n////////Ring[" << ringIndex << "] 包尾验证失败，开始转储数据包内容..." << std::endl;
                        //     std::cout << "-------- Packet Dump (PID: " << pid << ", Expected Size: " << packetSize << ") --------" << std::endl;
                            
                        //     // packet_ptr 指向的是包头魔数(8字节)之后的位置。
                        //     // 为了打印完整的包，我们需要从 packet_ptr - 8 的位置开始。
                        //     uint8_t* packet_start_ptr = reinterpret_cast<uint8_t*>(packet_ptr);
                            
                        //     // 以十六进制形式打印整个包的数据
                        //     for (int i = 0; i < packetSize; ++i) {
                        //         // 设置宽度为2，不足则用0填充，例如打印 "0A" 而不是 "A"
                        //         std::cout << std::hex << std::setw(2) << std::setfill('0')
                        //                   << static_cast<int>(packet_start_ptr[i]) << " ";
                                
                        //         // 每打印16个字节就换行，方便阅读
                        //         if ((i + 1) % 16 == 0) {
                        //             std::cout << std::endl;
                        //         }
                        //     }
                            
                        //     // 打印结束后恢复流的默认设置（十进制）并换行
                        //     std::cout << std::dec << std::endl;
                        //     std::cout << "-------------------- End of Packet Dump --------------------" << std::endl;
                        // }

                        //std::cout<<"write in fifo"<< "pid: "<<packet.pid<<", sid: "<<packet.sid<<", size: "<<packet.size<<std::endl;
                        //processLocalPacket(packet, ringIndex, local_channel_groups);
                        packet_queue.push(packet);
                        pushSize = 0; // 重置推送大小
                        if (packet.head == TPX4_LASTROUND_HEADER) {
                          has_end_marker_packet.store(true);
                          // 唤醒 group 线程
                          group_cv.notify_all();

                          // 临时调试：始终输出
                          static uint64_t end_marker_count[4] = {0};
                          if (++end_marker_count[ringIndex] <= 10) {
                            std::cout << "Ring[" << ringIndex << "] END_MARKER packet #"
                                      << end_marker_count[ringIndex]
                                      << " detected! PID=" << pid << " SID=" << sid << std::endl;
                          }
                        }
                        // 处理完整的数据包 (将其放入 T0 组逻辑)
                       // processCompletePacket(packet, ringIndex);
                      //  std::cout<<"=====================find complete packet================"<<std::endl;
                        // // 更新readSnap指向下一个包
                        // if(ringIndex==0){
                        //  std::cerr << "Ring[" << ringIndex << "]valid packet tail at offset "
                        //             <<"Pid: " << std::dec << pid
                        //             <<"packet_ptr: " << std::hex<<packet_ptr
                        //             <<"Sid: " << std::dec << sid
                        //             <<",ringSnap: " << ringSnap
                        //             << " at offset "
                        //             << (readSnap + packetSize - sizeof(uint64_t))
                        //             << ", expected 0x" << std::hex << PACKET_END_MAGIC
                        //             << std::dec<<"packetSize: " << packetSize
                        //             << " readSnap: " << readSnap << std::endl;

                        // }

                        
                    } else {
                        // if(ringIndex==0){
                        // uint8_t* packet_start_ptr = reinterpret_cast<uint8_t*>(packet_ptr);
                        // uint8_t* tail_ptr = packet_start_ptr + packetSize - sizeof(uint64_t);
                        // uint64_t packet_tail_value = *reinterpret_cast<uint64_t*>(tail_ptr);
                        // std::cout << "通过指针运算直接拿到包尾数字: 0x" << std::hex << packet_tail_value << std::dec << std::endl;

                        // if (isFirstInvalid && ringIndex == 0) { // 只在特定条件下打印，避免日志刷屏
                        //     std::cout << "\n////////Ring[" << ringIndex << "] 包尾验证失败，开始转储数据包内容..." << std::endl;
                        //     std::cout << "-------- Packet Dump (PID: " << pid << ", Expected Size: " << packetSize << ") --------" << std::endl;
                            
                        //     // packet_ptr 指向的是包头魔数(8字节)之后的位置。
                        //     // 为了打印完整的包，我们需要从 packet_ptr - 8 的位置开始。
                        //     uint8_t* packet_start_ptr = reinterpret_cast<uint8_t*>(packet_ptr);
                            
                        //     // 以十六进制形式打印整个包的数据
                        //     for (int i = 0; i < packetSize; ++i) {
                        //         // 设置宽度为2，不足则用0填充，例如打印 "0A" 而不是 "A"
                        //         std::cout << std::hex << std::setw(2) << std::setfill('0')
                        //                   << static_cast<int>(packet_start_ptr[i]) << " ";
                                
                        //         // 每打印16个字节就换行，方便阅读
                        //         if ((i + 1) % 16 == 0) {
                        //             std::cout << std::endl;
                        //         }
                        //     }
                            
                        //     // 打印结束后恢复流的默认设置（十进制）并换行
                        //     std::cout << std::dec << std::endl;
                        //     std::cout << "-------------------- End of Packet Dump --------------------" << std::endl;
                        // }}
                        // 包尾验证失败
                       // readSnap += 8; // 前进8字节继续查找
                       readSnap = readSnap - HEADER_SIZE + 8; 
                       pushSize = pushSize - HEADER_SIZE + 8; // 更新推送大小
                      
                        if (isFirstInvalid&&ringIndex==0 ) {
                            isFirstInvalid = false;
                            if(ringIndex==0){
                            std::cout << "////////Ring[" << ringIndex << "] 包尾验证失败，继续寻找下一个包头" << std::endl;
                            std::cout << "Ring[" << ringIndex << "] Invalid packet tail at offset "
                                    << (readSnap + packetSize - sizeof(uint64_t))
                                    << "Pid: " << std::dec << pid
                                    <<"packet_ptr: " << std::hex<<packet_ptr
                
                                    <<"Sid: " << std::dec << sid
                                    <<",ringSnap: " << ringSnap
                                    << ", expected 0x" << std::hex << PACKET_END_MAGIC
                                    << std::dec<<"packetSize: " << packetSize
                                    << " readSnap: " << readSnap << " but got 0x"<< std::hex 
                                    << tailMagic << std::dec << std::endl;}
                        }
                    }

                    // 返回寻找下一个包头
                    state = SEEKING_HEADER;
                    expect_nByte = HEADER_SIZE;
                    break;
                }
                }
            }



            // 更新环形缓冲区的读取位置

            // 处理返回数据队列中的所有条目
            uint64_t totalReturnSize = 0;
            returnData retData;
            bool hasReturnData = false;
            // 循环读取队列中的所有数据
            while (return_queues[ringIndex]->pop(retData)) {
                totalReturnSize += retData.size;
                // if(retData.size>totalReturnSize){
                //     totalReturnSize = retData.size;
                // }
                hasReturnData = true;
                
                if (debugLevel > 0) {
                    //std::cout << "Ring[" << ringIndex << "] 返回数据项: " << retData.size << std::endl;
                }
            }
            if (hasReturnData) {
                // 处理返回数据的总和
                currentRing->popSnap(totalReturnSize);
                if (ringIndex >= 0 && static_cast<size_t>(ringIndex) < kDiagMaxRings && totalReturnSize > 0) {
                    monitor_daq_dataRing_bytes_out[ringIndex].fetch_add(totalReturnSize, std::memory_order_relaxed);
                    monitor_daq_dataRing_last_pop_ns[ringIndex].store(steadyNowNs(), std::memory_order_relaxed);
                }
                // std::cout<<"Ring[" << ringIndex << "] 返回数据总大小: " << totalReturnSize 
                //          << " readSnap: " << readSnap << std::endl;

                readSnap = readSnap - totalReturnSize;
                
                if(ringIndex == 0){
                     std::cout << "Ring[" << ringIndex << "] 更新: " << "readSnap: "<< readSnap<<" totalReturn: "<< totalReturnSize << std::endl;
                }

               // std::cout << "Ring[" << ringIndex << "] 返回数据总大小: " << totalReturnSize << "readSnap: "<< readSnap<<std::endl;
            } else {
                currentRing->popSnap(0);
                //std::cout << "Ring[" << ringIndex << "] 没有返回数据，继续等待新数据..." << "reaSnap"<<readSnap<<std::endl;
            }
// 更新 lastSnap 为当前快照
            
            // 避免过度消耗CPU
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } catch (const std::exception &e) {
            std::cerr << "Ring[" << ringIndex << "] 数据解析线程错误: " << e.what() << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        } catch (...) {
            std::cerr << "Ring[" << ringIndex << "] 数据解析线程未知异常" << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    std::cout << "Ring processing thread for ring " << ringIndex << " stopped." << std::endl;
}

void dataPacker::parseTpx4Header(const uint8_t headerBuffer[], uint64_t &pid, uint16_t &sid) {
    // 使用引用参数，不需要检查指针是否为空
    // 如果headerBuffer为空，应该在调用函数前检查

    // 解析PID (从第24字节开始)
    pid = (*reinterpret_cast<const uint64_t *>(headerBuffer + 24)) / 65536; // 48位有效
    
    // 解析SID
    sid = (*reinterpret_cast<const uint64_t *>(headerBuffer + 24)) % 65536 / 128;
}


void dataPacker::groupingThreadFunc() {
    std::map<uint64_t, T0Group> t0_groups;
    std::map<uint64_t, std::map<size_t, LocalChannelGroupState>> local_channel_states;

    while (runCtrl) {
        // 等待结束标记包的到来的逻辑保持不变
        {
            std::unique_lock<std::mutex> lock(group_mutex);
            group_cv.wait(lock, [this] { 
                return !runCtrl || has_end_marker_packet.load(); 
            });
            
            if (!runCtrl) {
                break;
            }
            
            has_end_marker_packet = false;
        }
        
        
        PacketInfo packet;
        // 直接从队列中取出并处理
        static uint64_t total_pop_count = 0;
        while (packet_queue.try_pop(packet)) {
            if (++total_pop_count <= 20) {
                std::cout << "[GroupingThread] Pop #" << total_pop_count
                          << " PID=" << packet.pid << " SID=" << packet.sid
                          << " Ring=" << packet.ringIndex << std::endl;
            }

            uint64_t current_pid = packet.pid;
            size_t ring_idx = packet.ringIndex;
            uint16_t sid = packet.sid;
            bool is_end_marker = (packet.head == TPX4_LASTROUND_HEADER);

            auto& state = local_channel_states[current_pid][ring_idx];
            state.packets.emplace_back(std::move(packet)); // 先移动

            if (is_end_marker) {
                auto& current_pkt_ref = state.packets.back(); // 获取刚刚插入的包的引用
                state.end_marker_seen = true;
                state.expected_packet_count = sid;

                // 极少日志输出 - 只在前2次或每1000次输出
                static uint64_t end_marker_count = 0;
                if (++end_marker_count <= 2 || end_marker_count % 1000 == 0) {
                    std::cout << "[GroupingThread] END_MARKER #" << end_marker_count
                              << ": Ring[" << ring_idx << "] PID[" << current_pid
                              << "] SID=" << sid << std::endl;
                }
            }

            // 检查完整性条件（关闭日志）
            if (state.end_marker_seen) {
                size_t pkt_size = state.packets.size();
                size_t mod_result = pkt_size % 512;
                bool is_complete = (mod_result == state.expected_packet_count);
            }

            if (state.end_marker_seen && (state.packets.size() % 512 == state.expected_packet_count)) {
                // 极少日志输出 - 只在前2次或每1000次输出
                static uint64_t complete_count = 0;
                if (++complete_count <= 2 || complete_count % 1000 == 0) {
                    std::cout << "[GroupingThread] ✓ Ring完整 #" << complete_count
                              << ": Ring[" << ring_idx << "] PID[" << current_pid << "]" << std::endl;
                }

                // 单个通道数据完整，准备提交到全局 T0Group
                auto& group = t0_groups[current_pid];
                group.pid = current_pid;
                group.last_update_time = getCurrentTimestamp();

                // 注意这里是移动 state.packets，而不是 state
                group.packet_chunks.emplace_back(std::move(state.packets));

                if (group.received_end_markers_from_ring.find(ring_idx) == group.received_end_markers_from_ring.end()) {
                    group.received_end_markers_from_ring.insert(ring_idx);
                }

                // 不再每次都输出
                // std::cout << "[GroupingThread] PID[" << current_pid << "] 已收到 "
                //           << group.received_end_markers_from_ring.size() << "/"
                //           << pRings->size() << " 个 ring 的结束标记" << std::endl;

                if (isT0GroupComplete(group)) {
                    static uint64_t t0_complete_count = 0;
                    if (++t0_complete_count <= 2 || t0_complete_count % 1000 == 0) {
                        std::cout << "[GroupingThread] ★ T0完整 #" << t0_complete_count
                                  << ": PID[" << current_pid << "] 推送到聚合队列" << std::endl;
                    }
                    completed_group_queue.push(std::move(group));
                    t0_groups.erase(current_pid);
                }

                // 清理已处理的局部状态
                local_channel_states[current_pid].erase(ring_idx);
                if(local_channel_states[current_pid].empty()){
                    local_channel_states.erase(current_pid);
                }
            } else if (state.end_marker_seen && state.packets.size() % 512 != state.expected_packet_count && ring_idx==0) {
                // 单个通道数据完整，准备提交到全局 T0Group
                auto& group = t0_groups[current_pid];
                group.pid = current_pid;
                group.last_update_time = getCurrentTimestamp();

                // 注意这里是移动 state.packets，而不是 state
                group.packet_chunks.emplace_back(std::move(state.packets));

                if (group.received_end_markers_from_ring.find(ring_idx) == group.received_end_markers_from_ring.end()) {
                    group.received_end_markers_from_ring.insert(ring_idx);
                }

                if (isT0GroupComplete(group)) {
                    if (debugLevel > 0) {
                        std::cout << "GroupingThread: PID [" << current_pid 
                                  << "] 数据完整，推送到聚合队列" << std::endl;
                    }
                    completed_group_queue.push(std::move(group));
                    t0_groups.erase(current_pid);
                }
                
                // 清理已处理的局部状态
                local_channel_states[current_pid].erase(ring_idx);
                if(local_channel_states[current_pid].empty()){
                    local_channel_states.erase(current_pid);
                }
            } else if (state.end_marker_seen && state.packets.size() % 512 != state.expected_packet_count && ring_idx==0) {
                // 警告处理逻辑不变
                if (debugLevel > 0) {
                    std::cerr << "Warning: PID [" << current_pid 
                              << "] 包数量不匹配. 期望: " 
                              << state.expected_packet_count << ", 实际: " 
                              << state.packets.size() % 512 << std::endl;
                }
            }
        }
    }
    
    std::cout << "Grouping thread stopped." << std::endl;
}




bool dataPacker::isT0GroupComplete(const T0Group &group) {
    // 唯一的完成条件就是：收到了来自每一个 ring 的结束信号。
    return group.received_end_markers_from_ring.size() == pRings->size();
}



void dataPacker::aggregateDataThreadFunc() {
    std::cout << "[AggregateThread] STARTED, entering main loop..." << std::endl;
    std::cout.flush();

    // 只要程序在运行，或者队列中还有未处理的数据，就继续循环
    while (runCtrl || !completed_group_queue.empty()) {
        try {
            aggregateAndPackNextBar();
        } catch (const std::exception &e) {
            std::cerr << "数据聚合线程捕获到异常: " << e.what() << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        } catch (...) {
            std::cerr << "数据聚合线程捕获到未知异常。" << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    std::cout << "Data aggregation thread stopped." << std::endl;
}



void dataPacker::aggregateAndPackNextBar() {
    static uint64_t attempt_count = 0;
    static uint64_t success_count = 0;

    T0Group current_group;

    // 从队列中获取一个 group，如果队列为空则等待
    if (!completed_group_queue.wait_and_pop(current_group, std::chrono::milliseconds(10))) {
        if (++attempt_count <= 20 || attempt_count % 1000 == 0) {
            std::cout << "[AggregateThread] wait_and_pop timeout #" << attempt_count << std::endl;
        }
        return; //
    }

    if (++success_count <= 20 || success_count % 50 == 0) {
        std::cout << "[AggregateThread] Successfully got T0Group #" << success_count
                  << ", PID=" << current_group.pid << std::endl;
    }

    // 已拿到一个待处理的group，现在为它获取一个缓冲区

    void** writeBar = pPointer->getWriteBar();

    while (writeBar == nullptr && runCtrl) {
        std::cerr << "聚合器正在等待空闲缓冲区..." << std::endl;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        writeBar = pPointer->getWriteBar();
    }
    

    if (writeBar == nullptr) {
        // 无法获取缓冲区并且程序正在关闭。
        // 使用 push_front 将 group 放回队列头部，保证顺序，防止数据丢失。
        completed_group_queue.push_front(std::move(current_group));
        if (debugLevel > 0) {
            std::cout << "聚合线程正在关闭，将待处理的group放回队列头部，PID: " << current_group.pid << std::endl;
        }
        return;
    }

    // --- 准备缓冲区 ---
    char* writeBuffer = static_cast<char*>(*writeBar);
    int* auxPtr = pPointer->getAux(writeBar);
    unsigned int usedSize= pPointer->getUsedSize();
    unsigned int ringSize = pPointer->getRingSize();
    const uint64_t BAR_LENGTH = pPointer->getBarLength();
    const uint64_t AUX_CAPACITY = pPointer->getAuxSize();

    uint64_t bytesWrittenToBar = 0;
    int packetCountInBar = 0;
    size_t t0_count_in_bar = 0;  // T0 数量计数器
    const size_t MAX_T0_PER_BAR = 100;  // T0 数量上限
    std::vector<returnData> returnDataPerRing(pRings->size());
    if(usedSize>ringSize){
    std::cerr << "Error: usedSize > ringSize, usedSize: " << usedSize
                << ", ringSize: " << ringSize << std::endl;
    return;
    }

    // --- 打包循环 ---
    while (true) {
        uint64_t groupTotalSize = 0;
        size_t groupPacketCount = 0;
        for (const auto& chunk : current_group.packet_chunks) {
            for (const auto& packet : chunk) {
                groupTotalSize += packet.size;
                groupPacketCount++;
            }
        }

        
        // 检查空间是否足够
        if (bytesWrittenToBar + groupTotalSize > BAR_LENGTH || (3 + packetCountInBar + groupPacketCount) > AUX_CAPACITY) {
            // 空间不足，使用 push_front 将当前 group 放回队列头部
            completed_group_queue.push_front(std::move(current_group));
            break; // 结束当前 bar 的打包
        }


        // 空间足够，打包它
        for (const auto& chunk : current_group.packet_chunks) {

                for (const auto& packet : chunk) {
                pRings->at(packet.ringIndex)->dmaRead2(writeBuffer + bytesWrittenToBar, packet.size, packet.ptr, false);
               // std::cout<<"Ring["<<packet.ringIndex<<"] writeBuffer: "<<std::hex<<writeBuffer + bytesWrittenToBar<<std::dec<<std::endl;
                // std::cout<<"Ring["<<packet.ringIndex<<"] packet.size: "<<packet.size<<std::endl;
                // std::cout<<"Ring["<<packet.ringIndex<<"] packet.pid: "<<packet.pid<<std::endl;
                //std::cout<<"Ring["<<packet.ringIndex<<"] packet.ptr: "<<std::hex<<packet.ptr<<std::dec<<std::endl;
                auxPtr[3 + packetCountInBar] = packet.size;
                //std::cout<<"auxPtr[3 + packetCountInBar]: "<<auxPtr[3 + packetCountInBar]<<"packetCountInBar: "<<packetCountInBar<<"auxPtr"<<std::hex<<auxPtr<<std::endl;
                bytesWrittenToBar += packet.size;

                packetCountInBar++;

                returnDataPerRing[packet.ringIndex].size += packet.pushSize;
            }
        }

        t0_count_in_bar++;  // 增加 T0 计数

        // 条件 3：检查 T0 数量是否达到上限
        if (t0_count_in_bar >= MAX_T0_PER_BAR) {
            // 尝试快速获取下一个 group（不等待），如果有就放回队列
            if (completed_group_queue.wait_and_pop(current_group, std::chrono::milliseconds(0))) {
                completed_group_queue.push_front(std::move(current_group));
            }

            static uint64_t limit_trigger_count = 0;
            if (++limit_trigger_count <= 10 || limit_trigger_count % 50 == 0) {
                std::cout << "[AggregateThread] T0数量上限触发 #" << limit_trigger_count
                          << ", T0数=" << t0_count_in_bar << std::endl;
            }
            break; // T0 数量达到上限，结束批处理
        }

        // 条件 2：尝试获取下一个 group 继续打包（10ms 超时）
        if (!completed_group_queue.wait_and_pop(current_group, std::chrono::milliseconds(10))) {
        // 等待后队列仍为空，则认为此次数据爆发已结束
        break; // 结束当前 bar 的打包
    }
    }

    // --- 提交和收尾的逻辑不变 ---
    auxPtr[0] = packetCountInBar;
    auxPtr[1] = headerSize;
    auxPtr[2] = endSize;
    pPointer->afterWrite();

    for (size_t i = 0; i < returnDataPerRing.size(); ++i) {
        if (returnDataPerRing[i].size > 0) {
            return_queues[i]->push(returnDataPerRing[i]);
        }
    }

    static uint64_t pack_count = 0;
    if (++pack_count <= 20 || pack_count % 50 == 0) {
        std::cout << "[AggregateThread] 打包完成 #" << pack_count
                  << ", T0数=" << t0_count_in_bar
                  << ", 包数=" << packetCountInBar
                  << ", 大小=" << bytesWrittenToBar << " bytes" << std::endl;
    }
}
