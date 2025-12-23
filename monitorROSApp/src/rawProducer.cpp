/**
 * Filename: rawProducer.cpp
 * Desc: rawProducer 的实现。

 */

// ========================================================================
// 1. C++ 标准库头文件
// ========================================================================
#include <iostream>
#include <vector>
#include <thread> // 仅为了 std::this_thread::sleep_for

// ========================================================================
// 2. 第三方库头文件
// ========================================================================
#include "librdkafka/rdkafkacpp.h"
#include <flatbuffers/flatbuffers.h> // <--- 包含完整的 flatbuffers 定义

// ========================================================================
// 3. 本项目头文件
// ========================================================================
#include "rawProducer.h"
#include "common.h"
#include "kafka_utils.h"
#include "RawData_generated.h" // <--- 包含生成的 flatbuffers 代码
#include "baseDataStructs.h" 

using namespace Data::Detector;
using namespace std;

// 构造函数
rawProducer::rawProducer(cudaRing1D* pRing) 
    : pCudaRing(pRing),
      key(0),
      producer(nullptr),
      conf(nullptr),
      builder(nullptr),
      m_kafkaEnabled(true)
{
    pConfig = config::configManager::getInstance();
}

// 析构函数
rawProducer::~rawProducer() {
    delete builder;
    delete producer;
    delete conf;
}

// 初始化资源
int rawProducer::init() {
    cout << "rawProducer::init()" << endl;
    // 因为包含了 flatbuffers/flatbuffers.h，所以 new 可以看到完整类型
    builder = new flatbuffers::FlatBufferBuilder(RAWBUFFER);
    return 0;
}

// 释放资源
int rawProducer::release() {
    cout << "rawProducer::release()" << endl;
    if (producer && producer->outq_len() > 0) {
        std::cerr << "% Flushing final raw messages..." << std::endl;
        producer->flush(5000);
        if (producer->outq_len() > 0) {
            std::cerr << "% " << producer->outq_len() << " message(s) were not delivered" << std::endl;
        }
    }
    delete builder;
    builder = nullptr;
    return 0;
}

// 配置 Kafka 连接
int rawProducer::configure() {
    cout << "rawProducer::configure()" << endl;

    // 从配置管理器获取 Kafka 服务器地址
    tmpString = "";
    pConfig->getParamString(0, "BrokerIP", tmpString);
    brokers = tmpString.empty() ? BROKERS : tmpString;

    // 从配置管理器获取 Kafka 主题名称
    tmpString = "";
    pConfig->getParamString(0, "RawTopic", tmpString);
    topic = tmpString.empty() ? RAWTOPIC : tmpString;
        
    cout << "rawProducer params -> Brokers: " << brokers << ", RawTopic: " << topic << endl;

    conf = RdKafka::Conf::create(RdKafka::Conf::CONF_GLOBAL);
    if(conf->set("bootstrap.servers", brokers, errstr) != RdKafka::Conf::CONF_OK) {
        std::cerr << "Kafka Conf Error: " << errstr << std::endl;
        return -1;
    }

    if(conf->set("dr_cb", &ex_dr_cb, errstr) != RdKafka::Conf::CONF_OK) {
        std::cerr << "Kafka Conf Error: " << errstr << std::endl;
        return -1;
    }
    
    if(conf->set("message.max.bytes", "10000000", errstr) != RdKafka::Conf::CONF_OK) {
        std::cerr << "Kafka Conf Error: " << errstr << std::endl;
        return -1;
    }

    producer = RdKafka::Producer::create(conf, errstr);
    if(!producer) {
        std::cerr << "Failed to create Kafka producer: " << errstr << std::endl;
        return -1;
    }

    return 0;
}

// 退出时清理
int rawProducer::exit() {
    cout << "rawProducer::exit()" << endl;
    delete producer;
    delete conf;
    producer = nullptr;
    conf = nullptr;
    return 0;
}

int rawProducer::start() {
    cout << "rawProducer is a passive tool in Model B, start() does nothing." << endl;
    return 0;
}

int rawProducer::stop() {
    return 0;
}

void rawProducer::setKafkaEnabled(bool enabled) {
    bool previous = m_kafkaEnabled.exchange(enabled);
    if (previous != enabled) {
        std::cout << "[rawProducer] Kafka output "
                  << (enabled ? "enabled" : "disabled") << std::endl;
    }
}

bool rawProducer::isKafkaEnabled() const {
    return m_kafkaEnabled.load();
}

int rawProducer::processDataBlock(void** pBar) {
    if (pBar == nullptr || *pBar == nullptr) {
        std::cerr << "rawProducer::processDataBlock Error: Received null pBar." << std::endl;
        return -1;
    }

    if (!m_kafkaEnabled.load(std::memory_order_relaxed)) {
        return 0;
    }

    int* pAux = pCudaRing->getAux(pBar);
    if (pAux == nullptr) {
        std::cerr << "rawProducer Error: Got a valid bar but Aux data is null." << std::endl;
        return -1;
    }

    int packetCount = pAux[0];
    char* dataBuffer = static_cast<char*>(*pBar);
    uint64_t currentOffset = 0;

    for (int i = 0; i < packetCount; ++i) {
        uint32_t packetSize = pAux[3 + i];
        char* currentPacketPtr = dataBuffer + currentOffset;

        uint64_t pid = 0;
        if (packetSize >= 40) {
            uint64_t pid_word = *reinterpret_cast<uint64_t*>(currentPacketPtr + 24);
            pid = pid_word >> 16;
        }

        const uint8_t* payloadPtr = reinterpret_cast<const uint8_t*>(currentPacketPtr);
        
        builder->Clear();
        auto fb_payload = builder->CreateVector(payloadPtr, packetSize);
        
        auto o_RawData = CreateRawData(*builder, pid, fb_payload, packetSize, 0, 0);
        builder->Finish(o_RawData);
        
        if (sendMessage() != 0) {
            std::cerr << "rawProducer::processDataBlock Error: Failed to send message for PID " << pid << std::endl;
        }
        currentOffset += packetSize;
    }
    return 0;
}

int rawProducer::sendMessage() {
    if (!producer) return -1;
retry: // goto 标签，用于在队列满时重试
    RdKafka::ErrorCode err = producer->produce(
        /* Topic name */
        this->topic,  // 使用成员变量 topic

        /* Any Partition: Kafka 会根据 key 的哈希值自动选择分区 */
        RdKafka::Topic::PARTITION_UA,

        /* Flags: 告诉 Kafka 库复制我们的消息数据 */
        RdKafka::Producer::RK_MSG_COPY,

        /* Value: 指向 Flatbuffer 数据的指针和数据长度 */
        builder->GetBufferPointer(),
        builder->GetSize(),

        /* Key: 指向消息键的指针和键的长度 */
        &key,
        sizeof(key),

        /* Timestamp (0 = use current time) */
        0,

        /* Message headers (if any) */
        NULL,
        
        /* Per-message opaque value passed to delivery report */
        NULL
    );

    if (err != RdKafka::ERR_NO_ERROR) {
        std::cerr << "% Failed to produce to topic " << topic << ": " << RdKafka::err2str(err) << std::endl;
        if (err == RdKafka::ERR__QUEUE_FULL) {
            // 如果内部队列满了，等待一段时间让消息发送出去，然后重试
            producer->poll(1000);
            goto retry;
        }
        return -1;
    }

    // poll(0) 是一个非阻塞调用，用于服务消息传递队列和回调
    producer->poll(0);
    return 0;
}
// /**
//  * Filename: rawProducer.cpp
//  * Desc:  rawProducer 的实现。
//  * 此类作为一个被动的“工具”，由 DataDispatcher 调用其 processDataBlock 方法。
//  */
// #include "rawProducer.h"      // 对应的头文件
// #include "common.h"           // 获取全局常量 (RAWBUFFER, BROKERS, RAWTOPIC)
// #include "kafka_utils.h"      // 获取全局 Kafka 回调实例 ex_dr_cb
// #include "RawData_generated.h"   // 获取 Flatbuffers 生成的代码
// #include "librdkafka/rdkafkacpp.h"                                   // 
// #include <vector>
// #include <iostream>
// #include <thread>             // std::this_thread::sleep_for

// // 假设 rawStruct 的定义在一个可访问的头文件中
// #include "baseDataStructs.h" 

// using namespace Data::Detector;
// using namespace std;

// // 构造函数
// rawProducer::rawProducer(cudaRing1D* pRing) 
//     : pCudaRing(pRing), key(0), producer(nullptr), conf(nullptr), builder(nullptr) 
// {
//     pConfig = config::configManager::getInstance();
// }

// // 析构函数
// rawProducer::~rawProducer() {
//     // 实际的资源清理在 release() 和 exit() 中完成，以符合状态机模型的生命周期
// }

// // 初始化资源 (由 rosMonitor::init 调用)
// int rawProducer::init() {
//     cout << "rawProducer::init()" << endl;
//     builder = new flatbuffers::FlatBufferBuilder(RAWBUFFER);
//     return 0;
// }

// // 释放资源 (在程序结束或状态切换时调用)
// int rawProducer::release() {
//     cout << "rawProducer::release()" << endl;
//     // 在释放资源前，确保所有缓冲在 Kafka 内部队列的消息都已发送出去
//     if (producer && producer->outq_len() > 0) {
//         std::cerr << "% Flushing final raw messages..." << std::endl;
//         producer->flush(5000 /* 等待最多5秒 */);
//         if (producer->outq_len() > 0) {
//             std::cerr << "% " << producer->outq_len() << " message(s) were not delivered" << std::endl;
//         }
//     }
//     delete builder;
//     builder = nullptr;
//     return 0;
// }

// // 配置 Kafka 连接 (由 rosMonitor::init 或 configure 调用)
// int rawProducer::configure() {
//     cout << "rawProducer::configure()" << endl;

//     // 从配置管理器获取 Kafka 服务器地址
//     tmpString = "";
//     pConfig->getParamString(0, "BrokerIP", tmpString);
//     if(tmpString != "")
//         brokers = tmpString;
//     else
//         brokers = BROKERS; // 使用 common.h 中的默认值

//     // 从配置管理器获取 Kafka 主题名称
//     tmpString = "";
//     pConfig->getParamString(0, "RawTopic", tmpString);
//     if(tmpString != "")
//         topic = tmpString;
//     else
//         topic = RAWTOPIC; // 使用 common.h 中的默认值
        
//     cout << "rawProducer params -> Brokers: " << brokers << ", RawTopic: " << topic << endl;

//     // 创建 Kafka 配置对象
//     conf = RdKafka::Conf::create(RdKafka::Conf::CONF_GLOBAL);
//     if(conf->set("bootstrap.servers", brokers, errstr) != RdKafka::Conf::CONF_OK) {
//         std::cerr << "Kafka Conf Error: " << errstr << std::endl;
//         return -1;
//     }

//     // 设置消息送达回调 (使用 kafka_utils.h 中定义的全局回调实例)
//     if(conf->set("dr_cb", &ex_dr_cb, errstr) != RdKafka::Conf::CONF_OK) {
//         std::cerr << "Kafka Conf Error: " << errstr << std::endl;
//         return -1;
//     }
    
//     // 设置 Kafka 消息最大尺寸
//     if(conf->set("message.max.bytes", "10000000", errstr) != RdKafka::Conf::CONF_OK) {
//         std::cerr << "Kafka Conf Error: " << errstr << std::endl;
//         return -1;
//     }

//     // 创建 Producer 实例
//     producer = RdKafka::Producer::create(conf, errstr);
//     if(!producer) {
//         std::cerr << "Failed to create Kafka producer: " << errstr << std::endl;
//         return -1;
//     }

//     return 0;
// }

// // 退出时清理 (在程序完全退出前调用)
// int rawProducer::exit() {
//     cout << "rawProducer::exit()" << endl;
//     delete producer;
//     delete conf;
//     producer = nullptr;
//     conf = nullptr;
//     return 0;
// }

// int rawProducer::start() {
//     // 此类是一个被动工具，其执行由 DataDispatcher 驱动，不启动自己的线程。
//     // 此方法保留是为了满足 BaseProducer 接口的要求。
//     cout << "rawProducer is a passive tool in Model B, start() does nothing." << endl;
//     return 0;
// }

// int rawProducer::stop() {
//     // 线程由 DataDispatcher 管理，这里无需操作。
//     return 0;
// }

// int rawProducer::processDataBlock(void** pBar) {
//     if (pBar == nullptr || *pBar == nullptr) {
//         std::cerr << "rawProducer::processDataBlock Error: Received null pBar." << std::endl;
//         return -1;
//     }

//     // 1. 获取与 Bar 关联的辅助数据 (Aux)
//     int* pAux = pCudaRing->getAux(pBar);
//     if (pAux == nullptr) {
//         std::cerr << "rawProducer Error: Got a valid bar but Aux data is null." << std::endl;
//         return -1;
//     }

//     // 2. 解析 Aux 数据，获取包数量
//     int packetCount = pAux[0];
//     char* dataBuffer = static_cast<char*>(*pBar);
//     uint64_t currentOffset = 0;

//     // 3. 循环处理 Bar 中的每一个数据包
//     for (int i = 0; i < packetCount; ++i) {
//         // 从 Aux 数据中获取当前包的大小
//         uint32_t packetSize = pAux[3 + i];
//         char* currentPacketPtr = dataBuffer + currentOffset;

//         // 从包头中提取 PID (假设包头结构与 dataPacker 写入时一致)
//         uint64_t pid = 0;
//         if (packetSize >= 40) {
//             uint64_t pid_word = *reinterpret_cast<uint64_t*>(currentPacketPtr + 24);
//             pid = pid_word >> 16; // 取高48位
//         }

//         // 准备发送的原始数据（整个包）
//         const uint8_t* payloadPtr = reinterpret_cast<const uint8_t*>(currentPacketPtr);
        
//         // 创建并发送 Flatbuffer 消息
//         builder->Clear();
//         auto fb_payload = builder->CreateVector(payloadPtr, packetSize);
//         auto o_RawData = CreateRawData(*builder, pid, fb_payload, packetSize, 0, nullptr);
//         builder->Finish(o_RawData);
        
//         if (sendMessage() != 0) {
//             std::cerr << "rawProducer::processDataBlock Error: Failed to send message for PID " << pid << std::endl;
//         }

//         // 更新偏移量，指向下一个包的起始位置
//         currentOffset += packetSize;
//     }

//     return 0;
// }

// // 发送消息到 Kafka 的内部辅助函数
// int rawProducer::sendMessage() {
//     if (!producer) return -1;

// retry:
//     RdKafka::ErrorCode err =
//         producer->produce(topic, RdKafka::Topic::PARTITION_UA,
//                         RdKafka::Producer::RK_MSG_COPY,
//                         builder->GetBufferPointer(), builder->GetSize(),
//                         &key, sizeof(key), 0, NULL, NULL);

//     if (err != RdKafka::ERR_NO_ERROR) {
//         std::cerr << "% Failed to produce to topic " << topic << ": " << RdKafka::err2str(err) << std::endl;
//         if (err == RdKafka::ERR__QUEUE_FULL) {
//             // 如果内部队列满了，等待一段时间让消息发送出去，然后重试
//             producer->poll(1000);
//             goto retry;
//         }
//         return -1;
//     }

//     // poll(0) 是必须的，它会触发消息的发送和回调的执行
//     producer->poll(0);
//     return 0;
// }
