#include "dataRing.h"

#include <sys/msg.h>
#include <sys/ipc.h>
#include <sys/types.h>
#include <string.h>
#include <iostream>

using namespace std;

dataRing::dataRing() {
    ring = new ringBuffer();
}

dataRing::~dataRing() {
    ring->release();
    delete ring;
}

int dataRing::init(const unsigned int &size, const int &key) {
    std::unique_lock<std::mutex> lock(ringMutex);

    ringSize = size;
    if(ring->isVaild())
        ring->release();

    int res = ring->create(ringSize);
    totalSize = 0;

    if((ringKey=ftok(".", key)) == -1) {
        return -1;
    }
    if((ringMsgQue=msgget(ringKey, 0)) >= 0) {
        if((msgctl(ringMsgQue, IPC_RMID, NULL)) < 0) {
            return -1;
        }
    }
    if((ringMsgQue=msgget(ringKey, IPC_CREAT|IPC_EXCL|0666)) == -1) {
        return -1;
    }
    //std::cout << "ring " << key << "th with " << ringSize << " create: " << res << std::endl;
    return res;
}

int dataRing::release() {
    std::unique_lock<std::mutex> lock(ringMutex);
    int res = ring->release();
    ringSize = 0;
    totalSize = 0;
    return res;
}

int dataRing::getMsgQue() {
    return msgrcv(ringMsgQue, &ringMsg, sizeof(ringMsg), 0, 0);
}


int dataRing::clear() {
    std::unique_lock<std::mutex> lock(ringMutex);
    int res = ring->clear();
    if(res==1)
        totalSize = 0;

    return res;
}

unsigned int dataRing::getRingSize() {
    return ringSize;
}

unsigned int dataRing::getTotalSize() {
    return totalSize;
}

unsigned int dataRing::dataWrite(const void* addr, const unsigned int& nBytes, const int &sendMsg) {
    unsigned int sendSize;
    {
        std::unique_lock<std::mutex> lock(ringMutex);
        sendSize = ring->dmaWrite(addr, nBytes);
        totalSize += sendSize;
    }

    if(sendSize == 0)
        return 0;

    if(sendMsg == 1) {
        ringMsg.signal = 1;
        ringMsg.size = sendSize;
        ringMsg.count = 1;
        if(msgsnd(ringMsgQue, &ringMsg, sizeof(ringMsg)-sizeof(long), 0) < 0) {
            return 0;
        }
    }
    if(sendMsg == 2) {
        ringSem.signal();
    }

    return sendSize;
}

unsigned int dataRing::setSnap() {
    std::unique_lock<std::mutex> lock(ringMutex);
    return ring->setSnapStatus();
}

unsigned int dataRing::getSnapSize() {
    return ring->getSnapSize();
}

void* dataRing::getSnapPtr(const unsigned int& nBias, unsigned int& nBytes) {
   return ring->getSnapPtr(nBias, nBytes);
}

unsigned int dataRing::snapRead(void* addr, const unsigned int& nBias, const unsigned int& nBytes) {
    return ring->dmaSnapRead(addr, nBias, nBytes);
}
unsigned int dataRing::dmaRead(void* addr, const unsigned  int& nBytes, void* readPTR) {
    std::unique_lock<std::mutex> lock(ringMutex);
    return ring->dmaRead(addr, nBytes, readPTR);
}
unsigned int dataRing::dmaRead2(void* addr, const unsigned  int& nBytes, void* readPTR, bool isafterRead) {
    
    return ring->dmaRead(addr, nBytes, readPTR, isafterRead);
}
unsigned int dataRing::popSnap(const unsigned int& nBytes) {
    std::unique_lock<std::mutex> lock(ringMutex);
    unsigned int readSize = ring->popSnap(nBytes);
    totalSize -= readSize;
    return readSize;
}

void dataRing::wait() {
    ringSem.wait();
}

void dataRing::wait(const int &us) {
    ringSem.wait(us);
}

void dataRing::signal() {
    ringSem.signal();
}

void* dataRing::getWrite(const unsigned int& nBytes) {
    std::unique_lock<std::mutex> lock(ringMutex);
    void *ptr=ring->checkWrite(nBytes);
    return ptr;
}
unsigned int dataRing::afterWrite(const unsigned int& nBytes) {
    std::unique_lock<std::mutex> lock(ringMutex);
    unsigned int size = ring->afterWrite(nBytes);
    return size;
}