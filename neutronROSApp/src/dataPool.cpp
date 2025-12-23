#include "dataPool.h"

#include <sys/msg.h>
#include <sys/ipc.h>
#include <sys/types.h>
#include <string.h>
#include <iostream>

using namespace std;

dataPool::dataPool() {
    pool = new ringPool();
}

dataPool::~dataPool() {
    pool->release();
    delete pool;
}

int dataPool::init(const unsigned int &size, const unsigned int &length, const int &key) {
    std::unique_lock<std::mutex> lock(poolMutex);

    if(pool->isVaild())
        pool->release();

    poolSize = size;
    poolLength = length;

    int res = pool->create(poolSize, poolLength);
    totalSize = 0;

    if((poolKey=ftok(".", key)) == -1) {
        return -1;
    }
    if((poolMsgQue=msgget(poolKey, 0)) >= 0) {
        if((msgctl(poolMsgQue, IPC_RMID, NULL)) < 0) {
            return -1;
        }
    }
    if((poolMsgQue=msgget(poolKey, IPC_CREAT|IPC_EXCL|0666)) == -1) {
        return -1;
    }
    //std::cout << "pool " << key << "th with " << poolSize << " create: " << res << std::endl;
    return res;
}

int dataPool::release() {
    std::unique_lock<std::mutex> lock(poolMutex);
    int res = pool->release();
    poolSize = 0;
    poolLength = 0;
    totalSize = 0;
    return res;
}

int dataPool::getMsgQue() {
    return msgrcv(poolMsgQue, &poolMsg, sizeof(poolMsg), 0, 0);
}

int dataPool::clear() {
    std::unique_lock<std::mutex> lock(poolMutex);
    int res = pool->clear();
    if(res==1)
        totalSize = 0;

    return res;
}

unsigned int dataPool::getPoolLength() {
    return poolLength;
}

unsigned int dataPool::getPoolSize() {
    return poolSize;
}

unsigned int dataPool::getTotalSize() {
    return totalSize;
}

unsigned int dataPool::dataWrite(const void* addr, const unsigned int& nBytes, const int &sendMsg) {
    //std::unique_lock<std::mutex> lock(poolMutex);

    unsigned int sendSize = pool->write(addr, nBytes);
    if(sendSize != 0) {
        {
            std::unique_lock<std::mutex> lock(poolMutex);
            pool->afterWrite();
            totalSize++;
        }

        if(sendMsg == 1) {
            poolMsg.signal = 1;
            poolMsg.size = sendSize;
            poolMsg.count = 1;
            if(msgsnd(poolMsgQue, &poolMsg, sizeof(poolMsg)-sizeof(long), 0) < 0) {
                return 0;
            }
        }
        if(sendMsg == 2) {
            poolSem.signal();
        }
    }
    else {
        std::cout << "dataPool write fail, capacity is full!" << std::endl;
    }

    return sendSize;
}

unsigned int dataPool::dataRead(void* addr, const unsigned int& nBytes, const int &sendMsg) {
    //std::unique_lock<std::mutex> lock(poolMutex);

    unsigned int sendSize = pool->read(addr, nBytes);
    if(sendSize != 0) {
        {
            std::unique_lock<std::mutex> lock(poolMutex);
            pool->afterRead();
            totalSize--;
        }

        if(sendMsg == 1) {
            poolMsg.signal = 1;
            poolMsg.size = sendSize;
            poolMsg.count = 1;
            if(msgsnd(poolMsgQue, &poolMsg, sizeof(poolMsg)-sizeof(long), 0) < 0) {
                return 0;
            }
        }
        if(sendMsg == 2) {
            poolSem.signal();
        }
    }
    else {
        std::cout << "dataPool read fail, capacity is empty!" << std::endl;
    }

    return sendSize;
}

void* dataPool::getWritePtr() {
    std::unique_lock<std::mutex> lock(poolMutex);
    return pool->getWritePtr();
}

void* dataPool::getReadPtr(const unsigned int &bias) {
    // this mutex is needed for preventing pWrite change beteewn NULL and valid and ptr crash
    std::unique_lock<std::mutex> lock(poolMutex);
    return pool->getReadPtr(bias);
}

unsigned int dataPool::trivalWriteDone(const unsigned int& sendSize, const int &sendMsg) {
    std::unique_lock<std::mutex> lock(poolMutex);
    
    if(sendSize != 0) {
        {
            pool->afterWrite();
            totalSize++;
        }

        if(sendMsg == 1) {
            poolMsg.signal = 1;
            poolMsg.size = sendSize;
            poolMsg.count = 1;
            if(msgsnd(poolMsgQue, &poolMsg, sizeof(poolMsg)-sizeof(long), 0) < 0) {
                return 0;
            }
        }
        if(sendMsg == 2) {
            poolSem.signal();
        }
    }

    return sendSize;
}

unsigned int dataPool::popRead(const unsigned int &popSize) {
    std::unique_lock<std::mutex> lock(poolMutex);

    unsigned int tmpSize = pool->popRead(popSize);
    totalSize -= tmpSize;
    return tmpSize;
}

void dataPool::wait() {
    poolSem.wait();
}

void dataPool::wait(const int &us) {
    poolSem.wait(us);
}

void dataPool::signal() {
    poolSem.signal();
}
