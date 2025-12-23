/**
 * Filename: eventProducer.h
 * Desc: [修改版] 直接包含所有依赖的头文件。
 */
#ifndef EVENT_PRODUCER_H
#define EVENT_PRODUCER_H

#include "baseProducer.h"
#include <string>
#include <vector>
#include <cstdint>
#include <flatbuffers/flatbuffers.h>
#include "librdkafka/rdkafkacpp.h"

#include "cudaRingPD.h"
#include "configManager.h"
#include "eventStruct.h"

class eventProducer : public BaseProducer {
public:
    eventProducer(cudaRingPD* p);
    virtual ~eventProducer();

    // --- 实现 BaseProducer 接口 ---
    int init() override;
    int release() override;
    int configure() override;
    int exit() override;
    int start() override;
    int stop() override;
    int conver() override { return 0; }

    int processEventDataBlock(void** pBar);

private:
    int sendMessage();

    // --- 成员变量 ---
    cudaRingPD* pCuR;
    long long key;
    config::configManager* pConfig;
    
    // Kafka-related members
    RdKafka::Producer *producer;
    RdKafka::Conf *conf;
    std::string brokers;
    std::string topic;
    std::string errstr;
    std::string tmpString;

    // Flatbuffers builder
    flatbuffers::FlatBufferBuilder *builder;
};

#endif // EVENT_PRODUCER_H