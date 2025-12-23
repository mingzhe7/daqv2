#include <iostream>
#include <sstream>
#include <cmath>

#include "rosDevice.h"
#include "common.h"
#include "asynServer.h"



using namespace std;
typedef asynServer::commandPack commandPack;

const int size1[4] = {POOLSIZE, POOLSIZE, POOLSIZE, QUEUESIZE};

rosDevice::rosDevice(const string &n, const int* qs, const int &pl) : smBase(n) {
    pConfig = config::configManager::getInstance();

    poolNum = 4; // 0-raw, 1-event, 2-meta, 3-pulse
    pPointer = new ringPointer* [poolNum];
    for(int i=0; i<poolNum; i++) {
        pPointer[i] = new ringPointer();
    }

    poolSize = (qs != NULL) ? qs : size1;

    // 仅分配指针数组，不分配具体对象
    pRS = new BaseDataStruct* [poolSize[0]];
    pES = new BaseDataStruct* [poolSize[1]];
    pMS = new BaseDataStruct* [poolSize[2]];
    pPS = new BaseDataStruct* [poolSize[3]];

    // 初始化指针为nullptr
    for(int i=0; i<poolSize[0]; i++) pRS[i] = nullptr;
    for(int i=0; i<poolSize[1]; i++) pES[i] = nullptr;
    for(int i=0; i<poolSize[2]; i++) pMS[i] = nullptr;
    for(int i=0; i<poolSize[3]; i++) pPS[i] = nullptr;

    poolLength = ((pl==0) ? POOLLENGTH : abs(pl));
    isPS = (pl >= 0);

    // 将指针初始化为 nullptr
    pRbcp = nullptr;
    pPacker = nullptr;
    pBuilder = nullptr;
    pRawProducer = nullptr;
    pEventProducer = nullptr;
    pMetaProducer = nullptr;

    cout << "create rosDevice." << endl;
}

rosDevice::~rosDevice() {
    // 析构函数负责清理内存
    // release() 函数负责释放资源

    // 清理数据池中的对象
    for(int i=0; i<poolSize[0]; i++) { if(pRS[i]) delete pRS[i]; }
    for(int i=0; i<poolSize[1]; i++) { if(pES[i]) delete pES[i]; }
    for(int i=0; i<poolSize[2]; i++) { if(pMS[i]) delete pMS[i]; }
    for(int i=0; i<poolSize[3]; i++) { if(pPS[i]) delete pPS[i]; }
    
    // 清理指针数组
    delete [] pRS;
    delete [] pES;
    delete [] pMS;
    delete [] pPS;
    
    // 清理 ringPointer
    for(int i=0; i<poolNum; i++) {
        delete pPointer[i];
    }
    delete [] pPointer;
}

int rosDevice::init(void* ret, void* para[]) {
    cout << "rosDevice init" << endl;

    if(pConfig == NULL) {
        if(ROSDEBUG) cout << "configManager is NULL, reload configManager instance." << endl;
        pConfig = config::configManager::getInstance();
    }

    int** pAux;

    // --- Raw Pool Creation ---
    if (poolSize[0] > 0) {
        pAux = new int* [poolSize[0]];
        for(int i=0; i<poolSize[0]; i++) {
            pRS[i] = createRawStructObject();
            if(pRS[i] == nullptr) {
                if(ROSDEBUG) cout << "Raw pool creation skipped by subclass." << endl;
                break;
            }
            pAux[i] = new int [1];
        }
        if (pRS[0] != nullptr) {
            pPointer[0]->init(poolSize[0]);
            // 使用 reinterpret_cast 进行指针类型重解释
            pPointer[0]->setPointer(reinterpret_cast<void**>(pRS));
            pPointer[0]->setAux(pAux);
            if(ROSDEBUG) cout << "raw pool size " << pPointer[0]->getRingSize() << endl;
        }
    }

    // --- Event Pool Creation ---
    if (poolSize[1] > 0) {
        pAux = new int* [poolSize[1]];
        for(int i=0; i<poolSize[1]; i++) {
            pES[i] = createEventStructObject();
            if(pES[i] == nullptr) {
                if(ROSDEBUG) cout << "Event pool creation skipped by subclass." << endl;
                break;
            }
            pAux[i] = new int [1];
        }
        if (pES[0] != nullptr) {
            pPointer[1]->init(poolSize[1]);
            // 使用 reinterpret_cast 进行指针类型重解释
            pPointer[1]->setPointer(reinterpret_cast<void**>(pES));
            pPointer[1]->setAux(pAux);
            if(ROSDEBUG) cout << "event pool size " << pPointer[1]->getRingSize() << endl;
        }
    }

    // --- Meta Pool Creation ---
    if (poolSize[2] > 0) {
        pAux = new int* [poolSize[2]];
        for(int i=0; i<poolSize[2]; i++) {
            pMS[i] = createMetaStructObject();
            if(pMS[i] == nullptr) {
                if(ROSDEBUG) cout << "Meta pool creation skipped by subclass." << endl;
                break;
            }
            pAux[i] = new int [1];
        }
        if(pMS[0] != nullptr) {
            pPointer[2]->init(poolSize[2]);
            // 使用 reinterpret_cast 进行指针类型重解释
            pPointer[2]->setPointer(reinterpret_cast<void**>(pMS));
            pPointer[2]->setAux(pAux);
            if(ROSDEBUG) cout << "meta pool size " << pPointer[2]->getRingSize() << endl;
        }
    }

    // --- Pulse Pool Creation ---
    if(isPS && poolSize[3] > 0) {
        pAux = new int* [poolSize[3]];
        for(int i=0; i<poolSize[3]; i++) {
            pPS[i] = createPulseStructObject(poolLength);
            if(pPS[i] == nullptr) {
                if(ROSDEBUG) cout << "Pulse pool creation skipped by subclass." << endl;
                break;
            }
            pAux[i] = new int [1];
        }
        if(pPS[0] != nullptr) {
            pPointer[3]->init(poolSize[3]);
            // 使用 reinterpret_cast 进行指针类型重解释
            pPointer[3]->setPointer(reinterpret_cast<void**>(pPS));
            pPointer[3]->setBarLength(poolLength);
            pPointer[3]->setAux(pAux);
            if(ROSDEBUG) cout << "pulseRawData queue size " << pPointer[3]->getRingSize() << ", length " << poolLength << endl;
        }
    }

    stId=STID_INITIALIZED;
    return stId;
}

int rosDevice::release(void* ret, void* para[]) {
    cout << "rosDevice release" << endl;
    
    if (pRawProducer) pRawProducer->release();
    if (pEventProducer) pEventProducer->release();
    if (pMetaProducer) pMetaProducer->release();
    
    // 释放数据池资源
    if (pPointer[0]) pPointer[0]->release();
    if (pPointer[1]) pPointer[1]->release();
    if (pPointer[2]) pPointer[2]->release();
    if (pPointer[3]) pPointer[3]->release();
    
    stId=STID_WAITING;
    return stId;
}

int rosDevice::configure(void* ret, void* para[]) {
    cout << "rosDevice configure" << endl;
    
    tmpString = "";
    pConfig->getParamString(0, "TopicSet", tmpString);
    if(ROSDEBUG) cout << "rosDevice param TopicSet: " << tmpString << endl;
    if(tmpString != "")
        topicSelect = tmpString;
    else
        topicSelect = TOPICSET;

    stId=STID_READY;
    return stId;
}

int rosDevice::exit(void* ret, void* para[]) {
    cout << "rosDevice exit" << endl;

    if(topicSelect=="raw" || topicSelect=="both") {
        if (pPointer[0]) pPointer[0]->clear();
    }
    if(topicSelect=="event" || topicSelect=="both") {
        if (pPointer[1]) pPointer[1]->clear();
        if (pPointer[2]) pPointer[2]->clear();
        if(isPS && pPointer[3]) {
            pPointer[3]->clear();
        }
    }

    stId=STID_INITIALIZED;
    return stId;
}

int rosDevice::start(void* ret, void* para[]) {
    stId=STID_RUNNING;
    return stId;
}

int rosDevice::stop(void* ret, void* para[]) {
    stId=STID_READY;
    return stId;
}

int rosDevice::cotf(void* ret, void* param[]) {
    commandPack *pCMD = (commandPack*)param[0];
    int devIdx = pCMD->devIdx;
    int paramIdx = pCMD->paramIdx;
    string paramName = pCMD->paramName;
    int opIdx = pCMD->opIdx;
    bool readback = pCMD->readback;
    void* pvalue = pCMD->pvalue;
    if(ROSDEBUG) cout << "rosDevice cotf: " << devIdx << ", " << paramIdx << ", " << paramName << ", " << opIdx << endl;

    if (pRbcp) {
        pRbcp->cotf(ret, devIdx, paramIdx, paramName, opIdx, readback, pvalue);
    } else {
        if(ROSDEBUG) cout << "pRbcp is null, cotf command skipped." << endl;
    }

    return stId;
}

int rosDevice::reset(void* ret, void* para[]) {
    if(stId==STID_RUNNING) {
        stop();
    }
    stId=STID_WAITING;
    return stId;
}

int rosDevice::except(void* ret, void* para[]) {
    if(stId==STID_RUNNING) {
        stop();
    }
    stId=STID_ERROR;
    return stId;
}
