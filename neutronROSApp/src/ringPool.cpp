#include "ringPool.h"
#include <string.h> //for memcpy
#include <stdint.h>
#include <stdlib.h>

#define ALIGNMENT 64

using namespace std;

ringPool::ringPool() {
    vaild = false;
	poolSize = 0;
    poolLength = 0;
    pBase = NULL;
    pStart = NULL;
    pEnd = NULL;
    pWrite = NULL;
    pRead = NULL;
    usedSize = 0;
}

ringPool::~ringPool() {
    if(vaild == true)
        release();
}

bool ringPool::isVaild() {
    return vaild;
}

int ringPool::create(const unsigned int &size, const unsigned int &length) {
    if(vaild == true) {
        return 0;
    }
    if(size <= 0 || length <= 0) {
        return 0;
    }

    // the malloc will handle alignment automatically, but still the poolLength perfers ALIGNMENT's multiples
    pBase= (char*) malloc((size+1)*length+ALIGNMENT);
    if(pBase==NULL)
        return 0;
    poolSize = size;
    poolLength = length;
    pStart = (char*)(((uintptr_t)(pBase)&(~(uintptr_t)(ALIGNMENT-1)))+ALIGNMENT);
    pEnd = pStart + size*length;
    pWrite = pStart;
    pRead = NULL;
    usedSize = 0;
    vaild = true;
    return 1;
}

int ringPool::release() {
    if(vaild == false) {
        return 0;
    }
    if(usedSize != 0) {
        clear();
    }

    pWrite = NULL;
    free((void*)pBase);
    pStart = NULL;
    pEnd = NULL;
    poolSize = 0;
    poolLength = 0;
    vaild = false;
    return 1;
}

int ringPool::clear() {
    //std::unique_lock<std::mutex> lock(ringMutex);
    pWrite = pStart;
    pRead = NULL;
    usedSize = 0;
    return 1;
}

bool ringPool::isFull() {
    //std::unique_lock<std::mutex> lock(ringMutex);
    return (usedSize==poolSize) ? true : false;
}

bool ringPool::isEmpty() {
    //std::unique_lock<std::mutex> lock(ringMutex);
    return (usedSize==0) ? true : false;
}

int ringPool::setPoolLength(const unsigned int &length) {
    unsigned int capacity = poolLength*(poolSize+1);
    if(length<ALIGNMENT*10 || (length*5)>capacity)
        return 0;

    poolLength = length;
    poolSize = (int)(capacity/poolLength)-1;
    pEnd = pStart + poolSize*poolLength;
}

unsigned int ringPool::getPoolSize() {
    //std::unique_lock<std::mutex> lock(ringMutex);
    return poolSize;
}

unsigned int ringPool::getPoolLength() {
    //std::unique_lock<std::mutex> lock(ringMutex);
    return poolLength;
}

unsigned int ringPool::getUsedSize() {
    //std::unique_lock<std::mutex> lock(ringMutex);
    return usedSize;
}

void* ringPool::getReadPtr(const unsigned int &bias) {
    //std::unique_lock<std::mutex> lock(ringMutex);
    if(pRead==NULL || usedSize<=bias)
        return NULL;

    if(pWrite!=NULL && pRead<pWrite) {
        if((pRead+(bias*poolLength))<pWrite) {
            return pRead+(bias*poolLength);
        }
    }
    else { 
        if((pRead+(bias*poolLength))<pEnd) {
            return pRead+(bias*poolLength);
        }
        else {
            return pStart+(bias*poolLength-(pEnd-pRead));
        }
    }
    // this could not happen
    return NULL;
}

void* ringPool::getWritePtr() {
//    std::unique_lock<std::mutex> lock(ringMutex);
    return pWrite;
}

unsigned int ringPool::read(void* addr, const unsigned int& nBytes) {
    //std::unique_lock<std::mutex> lock(ringMutex);
    unsigned int readSize = 0;
    if(pRead==NULL || nBytes==0) {
        return readSize; // reading 0 bytes should not modify the pRead
    }

    if(nBytes <= poolLength) {
        memcpy(addr, pRead, nBytes);
        readSize = nBytes;
    }
    else {
        memcpy(addr, pRead, poolLength);
        readSize = poolLength;
    }

    return readSize;
}

// when reading fails and return 0 size, do not call afterRead
int ringPool::afterRead() {
    if(pRead==NULL)
        return 0;

    usedSize--;
    // check pWrite status
    if(pWrite == NULL)
        pWrite = pRead;

    // move forward pRead
    pRead += poolLength;
    if(pRead == pEnd)
        pRead = pStart;

    // check pRead status
    if(pRead == pWrite)
        pRead = NULL;

    return 1;
}

unsigned int ringPool::write(const void* addr, const unsigned int& nBytes) {
    //std::unique_lock<std::mutex> lock(ringMutex);
    unsigned int writeSize = 0;
    if(pWrite==NULL || nBytes==0) {
        return writeSize; // writing 0 bytes should not modify the pWrite
    }

    if(nBytes <= poolLength) {
        memcpy(pWrite, addr, nBytes);
        writeSize = nBytes;
    }
    else {
        memcpy(pWrite, addr, poolLength);
        writeSize = poolLength;
    }

    return writeSize;
}

// when writing fails and return 0, do not call afterWrite
int ringPool::afterWrite() {
    //writeBias = 0;
    if(pWrite == NULL)
        return 0;

    usedSize++;
    // check pWrite status
    if(pRead == NULL)
        pRead = pWrite;

    // move forward pWrite
    pWrite += poolLength;
    if(pWrite == pEnd)
        pWrite = pStart;

    // check pRead status
    if(pWrite == pRead)
        pWrite = NULL;

    return 1;
}

unsigned int  ringPool::popRead(const unsigned int &popSize) {
    //std::unique_lock<std::mutex> lock(ringMutex);
    if(pRead==NULL || popSize==0) {
        return 0;
    }

    unsigned int popSize2 = popSize;
    if(usedSize<popSize)
        popSize2 = usedSize;
    usedSize = usedSize - popSize2;

    // check pWrite status
    if(pWrite == NULL)
        pWrite = pRead;

    // move forward pRead
    if(pRead+popSize2*poolLength < pEnd)
        pRead += popSize2*poolLength;
    else
        pRead = pStart+(popSize2*poolLength-(pEnd-pRead));

    // check pRead status
    if(pRead == pWrite)
        pRead = NULL;

    return popSize2;
}
