#ifndef dataPacker_h
#define dataPacker_h 1
#include <atomic> // 添加此头文件

#include "dataPackerBase.h"
#include <iomanip> // 用于格式化输出
#include <iostream>
#include <vector>
#include <thread>   // 添加此头文件
#include <map>      // 添加此头文件 for std::map
#include <unordered_map> // 添加此头文件 for std::unordered_map
#include <mutex>    // 添加此头文件 for std::mutex
#include <chrono>   // 添加此头文件 for std::chrono
#include "ThreadSafeQueue.h"
#include "cudaRing1D.h"
#include "set"
#include <condition_variable>

class dataPacker : public dataPackerBase {
public:
    dataPacker(std::vector<dataRing*> *pRings, cudaRing1D *pR1);
    virtual ~dataPacker();
    
    // 重写基类的虚函数
    virtual int init() override;
    virtual int release() override;
    virtual int configure() override;
    virtual int exit() override;
    virtual int start() override;
    virtual int stop() override;

protected:
    // 移除基类的run方法（因为它现在会被拆分）
    // virtual void run() override; 
    
    // 为每个ring设计一个专门的run方法
    void runRingProcessing(size_t ringIndex); // 新增：处理单个环形缓冲区的方法
    
    // 用于解析TPX4头部的辅助方法
    struct PacketInfo {
        uint64_t head;
        char* ptr;
        uint64_t pid;
        uint16_t sid;
        uint32_t size;
        size_t ringIndex;
        size_t pushSize;  // 添加此字段以跟踪包来自哪个环形缓冲区
    };
    struct ChannelChunk {
    uint64_t pid;
    size_t ringIndex;
    std::vector<PacketInfo> packets; // 这个通道的所有数据包
};
        // struct T0Group {
    //     std::vector<PacketInfo> packets;
    //     uint16_t expected_count;
    //     bool has_end_marker;
    //     uint64_t last_update_time;
    //     uint64_t t0;
    //     uint64_t pid;
    // }; 
    struct T0Group {
        //std::vector<PacketInfo> packets;
        std::vector<std::vector<PacketInfo>> packet_chunks;
        uint64_t last_update_time;
        uint64_t pid;
        std::set<size_t> received_end_markers_from_ring;
        uint64_t total_expected_packets = 0;
    };
    //定义用于局部缓存的状态结构体
    struct LocalChannelGroupState {
        std::vector<PacketInfo> packets;
        bool end_marker_seen = false;
        uint16_t expected_packet_count = 0;
    };
    struct returnData{
        uint64_t size;
    }; 

    void parseTpx4Header(const uint8_t* header, uint64_t& pid, uint16_t& sid);
    void processPacket(const PacketInfo& packet); // 此处可以考虑重命名为 processRawPacket
    void processCompletePacket(const PacketInfo& packet, int bufferIndex); // 已经存在的函数
    void aggregateData(const T0Group& group);
    void aggregateDataThreadFunc();
    void processLocalPacket(const PacketInfo &packet, size_t ringIndex,
                                   std::map<uint64_t, LocalChannelGroupState> &local_groups);
    void submitChannelData(uint64_t pid, uint16_t sid,
                                  std::vector<PacketInfo> &&channel_packets);
    void groupingThreadFunc(); // 组装线程的运行函数
    void aggregateAndPackNextBar();
private:
    // 添加dataPacker类特有的成员变量
    bool isConfigured;
    int packetSize;
    int headerSize;
    int footerSize;
    int debugLevel; 
    int endSize;
    
    std::vector<std::thread> ringProcessingThreads; // 存储每个环形缓冲区处理线程的容器
    std::thread groupingThread; //组装线程
    std::thread dataAggregateThread;  // 聚合数据线程 
    
    std::map<uint64_t, T0Group> t0_groups; // 用于存储T0组

   // 新增：条件变量和互斥锁，用于group线程的等待和唤醒
    std::mutex group_mutex;
    std::condition_variable group_cv;
    std::atomic<bool> has_end_marker_packet{false}; // 标记是否有结束包
    
    // 定义用于存储T0组的队列
    ThreadSafeQueue<ChannelChunk> channel_queue; // 解析线程 -> 组装线程
    ThreadSafeQueue<PacketInfo> packet_queue;         // 解析线程 -> 组装线程
    ThreadSafeQueue<T0Group> completed_group_queue; // 组装线程 -> 聚合线程
    std::vector<std::unique_ptr<ThreadSafeQueue<returnData>>> return_queues;
    
    // runCtrl 标志现在需要确保所有线程都能正确访问和更新
    // 可以将其声明为 volatile 或使用原子操作 (std::atomic<bool>)
    std::atomic<bool> runCtrl; 

    uint64_t getCurrentTimestamp() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }
    
    // 判断T0组是否完整的辅助函数
    bool isT0GroupComplete(const T0Group& group) ;

    // 超时清理函数
    void cleanupTimeoutGroups(int bufferIndex) {

    }

    // 定义 END_MARKER
    const uint64_t END_MARKER = 0xc0c0c0c0d0d0d0d0ULL; // 与 TPX4_LASTROUND_HEADER 相同
     // 数据头尾的魔数定义
    const uint64_t TPX4_DATA_HEADER = 0xa0a0a0a0b0b0b0b0ULL; // 0xa0a0a0a0_b0b0b0b0
    const uint64_t TPX4_LASTROUND_HEADER = 0xc0c0c0c0d0d0d0d0ULL; // 0xc0c0c0c0_d0d0d0d0
    const uint64_t PACKET_END_MAGIC = 0xe0e0e0e0f0f0f0f0ULL; // 0xe0e0e0e0_f0f0f0f0 (修正为与文档一致)

};

#endif
