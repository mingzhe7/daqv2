/**
 * Filename: rawProducer.h
 * Desc: rawProducer 类的声明。
 * 这是一个被 DataDispatcher 调用的“被动工具”，不再管理自己的线程。
 */
#ifndef RAW_PRODUCER_H
#define RAW_PRODUCER_H

#include "baseProducer.h"
#include "configManager.h"
#include "cudaRing1D.h"
#include "librdkafka/rdkafkacpp.h" 
#include <string>
#include <vector>

// Forward declaration
namespace flatbuffers { class FlatBufferBuilder; }

class rawProducer : public BaseProducer {
public:
    rawProducer(cudaRing1D* pRing);
    virtual ~rawProducer();

    // ===================================================================
    // 实现 BaseProducer 的接口
    // ===================================================================
    int init() override;
    int release() override;
    int configure() override;
    int exit() override;

    int start() override;

    int stop() override;
    
    int conver() override { return 0; }

    int processDataBlock(void** pBar);

private:
    int sendMessage();
    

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

    flatbuffers::FlatBufferBuilder *builder;
};

#endif // RAW_PRODUCER_H