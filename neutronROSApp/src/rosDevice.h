#ifndef rosDevice_h
#define rosDevice_h 1

#include <string>

#include "smBase.h"
#include "ringPointer.h"
#include "configManager.h"
#include "baseDataStructs.h" // 仅依赖抽象数据结构
#include "baseProducer.h"    // 依赖抽象 Producer
#include "rbcpConfigBase.h"
#include "dataPackerBase.h"
#include "eventBuilderBase.h"

class rosDevice : public smBase {
public:
    rosDevice(const std::string& n="rosDevice", const int* qs=NULL, const int &pl=0);
    virtual ~rosDevice();

protected:
    // 状态机接口 (子类可以重写)
    virtual int init(void* ret=NULL, void* para[]=NULL);
    virtual int release(void* ret=NULL, void* para[]=NULL);
    virtual int configure(void* ret=NULL, void* para[]=NULL);
    virtual int exit(void* ret=NULL, void* para[]=NULL);
    virtual int start(void* ret=NULL, void* para[]=NULL);
    virtual int stop(void* ret=NULL, void* para[]=NULL);
    virtual int cotf(void* ret=NULL, void* param[]=NULL);
    virtual int reset(void* ret=NULL, void* para[]=NULL);
    virtual int except(void* ret=NULL, void* para[]=NULL);

    // =================================================================
    // 工厂方法 (Factory Method) 定义
    // =================================================================
    // 基类提供默认实现(返回nullptr)。子类按需重写以创建具体对象实例。
    virtual BaseDataStruct* createRawStructObject() { return nullptr; }
    virtual BaseDataStruct* createEventStructObject() { return nullptr; }
    virtual BaseDataStruct* createMetaStructObject() { return nullptr; }
    virtual BaseDataStruct* createPulseStructObject(int length) { return nullptr; }

protected:
    // 抽象组件指针 (由子类在构造函数或init中创建具体实例并赋值)
    rbcpConfigBase *pRbcp;
    dataPackerBase *pPacker;
    eventBuilderBase *pBuilder;
    BaseProducer *pRawProducer;
    BaseProducer *pEventProducer;
    BaseProducer *pMetaProducer;

    // 数据池管理
    int poolNum, poolLength;
    const int *poolSize;
    ringPointer **pPointer;
    BaseDataStruct **pRS; // rawStruct, pPointer[0]
    BaseDataStruct **pES; // eventStruct, pPointer[1]
    BaseDataStruct **pMS; // metaStruct, pPointer[2]
    BaseDataStruct **pPS; // pulseRawData, pPointer[3]

    bool isPS;

    // 配置与临时变量
    config::configManager* pConfig;
    std::string tmpString;
    int tmpInt;
    double tmpFloat;
    std::string topicSelect;
};
#endif