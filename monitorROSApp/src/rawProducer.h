/**
 * Filename: rawProducer.h
 * Desc: [修改版] 直接包含所有依赖的头文件。
 */
#ifndef RAW_PRODUCER_H
#define RAW_PRODUCER_H

#include "baseProducer.h"
#include <string>
#include <vector>
#include <cstdint>
#include <atomic>
#include <flatbuffers/flatbuffers.h> 
#include "librdkafka/rdkafkacpp.h"
#include "configManager.h"
#include "cudaRing1D.h" 


class rawProducer : public BaseProducer {
public:
    rawProducer(cudaRing1D* pRing);
    virtual ~rawProducer();

    // --- 实现 BaseProducer 的接口 ---
    int init() override;
    int release() override;
    int configure() override;
    int exit() override;
    int start() override;
    int stop() override;
    int conver() override { return 0; }

    // --- 核心处理接口，供 DataDispatcher 调用 ---
    int processDataBlock(void** pBar);

    // --- 运行时控制 ---
    void setKafkaEnabled(bool enabled);
    bool isKafkaEnabled() const;

private:
    int sendMessage();

    // --- 成员变量 ---
    cudaRing1D* pCudaRing;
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

    std::atomic<bool> m_kafkaEnabled;
};

#endif // RAW_PRODUCER_H
