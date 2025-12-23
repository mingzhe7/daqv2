/**
 * Filename: eventProducer.cpp
 * Desc: [最终版-模型B] eventProducer 的实现。
 */
// 1. C++ 标准库
#include <iostream>
#include <vector>
#include <string>
#include <map>

// 2. 第三方库
#include "librdkafka/rdkafkacpp.h"
#include <flatbuffers/flatbuffers.h>

// 3. 本项目头文件
#include "eventProducer.h"
#include "common.h"
#include "kafka_utils.h"
#include "EventData_generated.h"
#include "baseDataStructs.h"

using namespace Data::Detector;
using namespace std;

// [修正] 构造函数实现，匹配头文件
eventProducer::eventProducer(cudaRingPD* p) 
    : pCuR(p), key(0), producer(nullptr), conf(nullptr), builder(nullptr)
{
    pConfig = config::configManager::getInstance();
}

eventProducer::~eventProducer() {
    delete builder;
    delete producer;
    delete conf;
}

int eventProducer::init() {
    builder = new flatbuffers::FlatBufferBuilder(EVENTBUFFER);
    return 0;
}

int eventProducer::release() {
    if (producer && producer->outq_len() > 0) {
        std::cerr << "% Flushing final event messages..." << std::endl;
        producer->flush(2000);
    }
    delete builder;
    builder = nullptr;
    return 0;
}

int eventProducer::configure() {
    tmpString = "";
    pConfig->getParamString(0, "BrokerIP", tmpString);
    brokers = tmpString.empty() ? BROKERS : tmpString;

    tmpString = "";
    pConfig->getParamString(0, "EventTopic", tmpString);
    topic = tmpString.empty() ? EVENTTOPIC : tmpString;

    cout << "eventProducer params -> Brokers: " << brokers << ", EventTopic: " << topic << endl;

    conf = RdKafka::Conf::create(RdKafka::Conf::CONF_GLOBAL);
    if(conf->set("bootstrap.servers", brokers, errstr) != RdKafka::Conf::CONF_GLOBAL) { /* ... 错误处理 ... */ return -1; }

    // [修正] 使用全局回调
    if(conf->set("dr_cb", &ex_dr_cb, errstr) != RdKafka::Conf::CONF_GLOBAL) { /* ... 错误处理 ... */ return -1; }
    
    if(conf->set("message.max.bytes", "10000000", errstr) != RdKafka::Conf::CONF_GLOBAL) { /* ... 错误处理 ... */ return -1; }

    producer = RdKafka::Producer::create(conf, errstr);
    if(!producer) { /* ... 错误处理 ... */ return -1; }

    return 0;
}

int eventProducer::exit() {
    delete producer;
    delete conf;
    producer = nullptr;
    conf = nullptr;
    return 0;
}

int eventProducer::start() {
    cout << "eventProducer is a passive tool in Model B, start() does nothing." << endl;
    return 0;
}

int eventProducer::stop() {
    return 0;
}

// [核心] processEventDataBlock 是被 DataDispatcher 调用的新方法
int eventProducer::processEventDataBlock(void** pBar) {
    if (pBar == nullptr || *pBar == nullptr) return -1;

    int* pAux = pCuR->getAux(pBar);
    if (pAux == nullptr) return -1;

    int totalEventCount = pAux[0];
    if (totalEventCount <= 0) return 0;

    ParsedData* pParsedData = static_cast<ParsedData*>(*pBar);

    
    std::map<uint64_t, eventStruct*> eventGroups;
    for (int i = 0; i < totalEventCount; ++i) {
        const ParsedData& currentEvent = pParsedData[i];
        uint64_t currentPID = currentEvent.PID;

        if (eventGroups.find(currentPID) == eventGroups.end()) {
            eventGroups[currentPID] = new eventStruct();
            eventGroups[currentPID]->pID = currentPID;
        }
        eventGroups[currentPID]->pTOF->push_back(currentEvent.TOF);
        eventGroups[currentPID]->pPOS->push_back(currentEvent.POS);
    }

    for (auto const& [pid, pEvent] : eventGroups) {
        builder->Clear();
        auto o_EventData = CreateEventDataDirect(
            *builder, pEvent->pID, pEvent->pTOF, pEvent->pPOS, 
            pEvent->pTOF->size(), 1, "tpx4_detector"
        );
        builder->Finish(o_EventData);
        sendMessage();
        delete pEvent; // 防止内存泄漏
    }

    return 0;
}

int eventProducer::sendMessage() {
    // 您的 sendMessage 逻辑完全不变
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