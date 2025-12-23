#include "ringBuffer.h"
#include <stdlib.h>
#include <string.h> //for memcpy
#include <stdint.h>
#include <iostream>
#include <iomanip>

#define ALIGNMENT 64

using std::string;

ringBuffer::ringBuffer() {
    vaild = false;
    bufBase = NULL;
    bufStart = NULL;
    bufSize = 0;
    bufEnd = NULL;
    pWrite = NULL;
    pRead = NULL;
    pLastWrite = NULL;
    vaild = false;
    snapSignal = 0;
    snapReadCount = 0;
}

ringBuffer::~ringBuffer() {
    if(vaild == true)
        release();
}

bool ringBuffer::isVaild() {
    return vaild;
}

int ringBuffer::create(const unsigned int& size) {

    //std::unique_lock<std::mutex> lock(semMutex);

    if(vaild==true || bufBase != NULL || size <= 0) {
        return -1;
    }
    else {
        // 64bit alignment
        bufBase = (char*)malloc((size+ALIGNMENT*2)&(~(uintptr_t)(ALIGNMENT-1)));
        if(bufBase == NULL) {
            return -1;
        }
        bufStart = (char*)(((uintptr_t)(bufBase)&(~(uintptr_t)(ALIGNMENT-1)))+ALIGNMENT);
        bufSize = size;
    }

    bufEnd = bufStart + size;
    pWrite = bufStart;
    pRead = NULL;
    pLastWrite = bufEnd;
    vaild = true;
    snapSignal = 0;
    snapReadCount = 0;
    snapRead = pRead;
    snapWrite = pWrite;
    return 0;
}

int ringBuffer::release() {

    //std::unique_lock<std::mutex> lock(semMutex);

    if(vaild==false || bufBase == NULL)
        return -1;
    else {
        if(isEmpty() != true)
            clear();
        free((void*)bufBase);
        bufBase = NULL;
        bufStart = NULL;
        bufSize = 0;
        bufEnd = NULL;
        pWrite = NULL;
        pRead = NULL;
        pLastWrite = NULL;
        vaild = false;
        snapSignal = 0;
        snapReadCount = 0;
        snapRead = pRead;
        snapWrite = pWrite;
    }

    return 0;
}

int ringBuffer::clear() {

    //std::unique_lock<std::mutex> lock(semMutex);
    //std::unique_lock<std::mutex> lock1(snapMutex);

    if(vaild==false || bufStart == NULL || snapReadCount != 0 || snapSignal != 0)
        return -1;
    else {
        pWrite = bufStart;
        pRead = NULL;
        pLastWrite = bufEnd;
        snapRead = pRead;
        snapWrite = pWrite;
    }

    return 0;
}

bool ringBuffer::isFull() {

    //std::unique_lock<std::mutex> lock0(semMutex);

    if(pWrite == NULL)
        return true;
    else
        return false;
}

bool ringBuffer::isEmpty() {

    //std::unique_lock<std::mutex> lock0(semMutex);

    if(pRead == NULL)
        return true;
    else
        return false;
}

unsigned int ringBuffer::nBytesUsed() {

    //std::unique_lock<std::mutex> lock(semMutex); // will interlock with getSnapStatus

    if(pWrite == NULL) {
       // printf("1: %ld, %ld, %ld\n", pLastWrite, bufStart, pLastWrite-bufStart);
        return (pLastWrite-bufStart);
    }
    if(pRead == NULL){std::cout<<"pRead is NULL " <<std::endl;}
       // return 0;
    if(pWrite > pRead) {
      // printf("2: %ld, %ld, %ld, %ld\n", pLastWrite, pRead, pWrite, pWrite-pRead);
        return (pWrite-pRead);
    }
    if(pWrite < pRead) {
       // printf("3: %ld, %ld, %ld, %ld, %ld\n", pLastWrite, bufStart, pRead, pWrite, pLastWrite-pRead+pWrite-bufStart);
        return (pLastWrite-pRead+pWrite-bufStart);
    }

    return 0;
}

unsigned int ringBuffer::dmaApply(const bool& rw, const unsigned int& nBytes, ringBuffer& other) {

    //std::unique_lock<std::mutex> lock0(semMutex);
    //std::unique_lock<std::mutex> lock1(other.semMutex, std::try_to_lock);
    //if(!lock1.owns_lock())
        //return 0;

    if(nBytes==0)
        return 0;

    void *p0 = NULL;
    void *p1 = NULL;
    void *p2 = NULL;

    unsigned int readBytes = nBytes;
    unsigned theSnapSignal;
    if(rw == 0) {
        p0 = checkRead(readBytes);
        theSnapSignal = snapSignal;
        p1 = other.checkWrite(nBytes);
    }
    else {
        p0 = other.checkRead(readBytes);
        theSnapSignal = other.snapSignal;
        p1 = checkWrite(nBytes);
    }

    if((p0==NULL) || (p1==NULL) || (theSnapSignal!=0))
        return 0;

    if(readBytes == nBytes)
        memcpy(p1, p0, nBytes);
    else {
        memcpy(p1, p0, readBytes);
        p1 = (void*)((char*)p1+readBytes);
        if(rw == 0)
            p2 = (void*)bufStart;
        else
            p2 = (void*)(other.bufStart);

        memcpy(p1, p2, nBytes-readBytes);
    }

    unsigned int dmaSize0, dmaSize1;
    if(rw == 0) {
        dmaSize0 = afterRead(nBytes);
        dmaSize1 = other.afterWrite(nBytes);
    }
    else {
        dmaSize0 = other.afterRead(nBytes);
        dmaSize1 = afterWrite(nBytes);
    }

    if((dmaSize0 != nBytes) || (dmaSize1 != nBytes))
        return 0;

    return nBytes;
}

unsigned int ringBuffer::dmaWrite(const void* addr, const unsigned int& nBytes) {

    //std::unique_lock<std::mutex> lock(semMutex);
    
    if(nBytes==0)
        return 0;

    void *p = checkWrite(nBytes);
    if(p == NULL)
        return 0;

    memcpy(p, addr, nBytes);

    unsigned int dmaSize = afterWrite(nBytes);
    return dmaSize;
}
unsigned  int ringBuffer::dmaRead(void* addr, const unsigned  int& nBytes, void* readPTR,bool isafterRead) {

    //std::unique_lock<std::mutex> lock(semMutex);



    if(snapSignal!=0 || nBytes==0) // do not apply dmaRead with snap mode
        return 0;
    if(readPTR== nullptr) readPTR=pRead;
    unsigned int  readSize = nBytes;
    void *p = checkRead(readSize, readPTR);
    if(p == NULL)
        return 0;

    if(readSize == nBytes)
        
        memcpy(addr, p, nBytes);

    else {
        memcpy(addr, p, readSize);
        addr = (void*)((char*)addr+readSize);
        memcpy(addr, (void*)bufStart, nBytes-readSize);
    }
    // --- 打印读取的数据（调试用）---
    // std::cout << "[DMA Read] Bytes: " << nBytes << "\n";
    // unsigned char* data = reinterpret_cast<unsigned char*>(addr);
    // for (unsigned int i = 0; i < nBytes; ++i) {
    //     // 每行打印 16 字节
    //     if (i % 16 == 0) std::cout << "\n" << std::setw(4) << i << ": ";
        
    //     // 打印 16 进制值
    //     std::cout << std::hex << std::setw(2) << std::setfill('0') 
    //               << static_cast<int>(data[i]) << " ";
        
    //     // 打印 ASCII 字符（可打印范围）
    //     if (i % 16 == 15) {
    //         std::cout << " | ";
    //         for (unsigned int j = i - 15; j <= i; ++j) {
    //             char c = (data[j] >= 32 && data[j] <= 126) ? data[j] : '.';
    //             std::cout << c;
    //         }
    //     }
    // }
    // std::cout << std::dec << "\n\n"; // 恢复十进制输出
    // --- 打印结束 ---

    if(isafterRead==false) return readSize;
    unsigned  int dmaSize = afterRead(nBytes);
    return dmaSize;
}
// unsigned int ringBuffer::dmaRead(void* addr, const unsigned int& nBytes) {

//     //std::unique_lock<std::mutex> lock(semMutex);

//     if(snapSignal!=0 || nBytes==0) // do not apply dmaRead with snap mode
//         return 0;

//     unsigned int readSize = nBytes;
//     void *p = checkRead(readSize);
//     if(p == NULL)
//         return 0;

//     if(readSize == nBytes)
//         memcpy(addr, p, nBytes);
//     else {
//         memcpy(addr, p, readSize);
//         addr = (void*)((char*)addr+readSize);
//         memcpy(addr, (void*)bufStart, nBytes-readSize);
//     }

//     unsigned int dmaSize = afterRead(nBytes);
//     return dmaSize;
// }

unsigned int ringBuffer::setSnapStatus() {

    //std::unique_lock<std::mutex> lock0(semMutex);
    //std::unique_lock<std::mutex> lock1(snapMutex);

    if(vaild==false || snapSignal!=0){std::cout<<"snapSignal:"<<snapSignal<<std::endl; 
        
        return 0;
    }
    snapWrite = pWrite;
    snapLastWrite = pLastWrite;
    snapRead = pRead;
    snapSignal = 1;
    snapSize = nBytesUsed();
    snapReadCount = 0;
  //  printf("ring snapSize %d\n", snapSize);
    return snapSize;
}

unsigned int ringBuffer::getSnapSize() {
    return snapSize;
}


unsigned int ringBuffer::dmaSnapRead(void* addr, const unsigned int& nBias, const unsigned int& nBytes) {
    if(snapSignal!=1 || snapSize<(nBias+nBytes) || nBytes==0)
        return 0;

  //  printf("dmaSnapRead: pLastWrite %ld, pRead %ld, pWrite %ld\n", pLastWrite, pRead, pWrite);
    addSnapRead();
    unsigned int readSize = nBytes;
    unsigned int allSize = nBias+nBytes;
    unsigned int resSize;
    void *p = getSnapPtr(nBias, readSize);
    if(p==NULL) {
        rmSnapRead();
        return 0;
    }

    if(readSize < nBytes) {
        memcpy(addr, p, readSize);
        resSize = nBytes-readSize;
        p = getSnapPtr(nBias+readSize, resSize);
        if(p==NULL) {
            rmSnapRead();
            return readSize;
        }
        else {
            memcpy(addr+readSize, p, resSize);
        }
    }
    else {
        //if(readSize > nBytes) std::cout << "error snapRead with large readSize " << readSize << std::endl;
        memcpy(addr, p, nBytes);
    }

    rmSnapRead();
  //  printf("dmaSnapRead: pLastWrite %ld, pRead %ld, pWrite %ld\n", pLastWrite, pRead, pWrite);
    return nBytes;
}

int ringBuffer::addSnapRead() {

    //std::unique_lock<std::mutex> lock(snapMutex);

    if(snapSignal != 1)
        return -1;

    snapReadCount++;

    return 0;
}

int ringBuffer::rmSnapRead() {

    //std::unique_lock<std::mutex> lock(snapMutex);

    if(snapSignal != 1)
        return -1;

    snapReadCount--;

    return 0;
}

void* ringBuffer::getSnapPtr(const unsigned int& nBias, unsigned int& nLength) { // imply that snapSize is enough for nBias+nLength

    if(snapSignal != 1)
        return NULL;

    void* p0 = NULL;
    void* p1 = NULL;
    unsigned int virtualSize0 = nBias;
    unsigned int virtualSize1 = nBias + nLength;
    p0 = checkSnapRead(virtualSize1);
    if(p0 == NULL) {
        std::cout << "ringBuffer does not have enough snap capacity " << virtualSize1 << std::endl;
        nLength = 0;
        return p0;
    }

    if(virtualSize1 == (nBias+nLength))
        return (void*)((char*)p0+nBias);
    else {
        p1 = checkSnapRead(virtualSize0);
	//if(p1==NULL) std::cout << "error checkSnapRead with 0 nByte: " << nBias << ", " << virtualSize0 << std::endl;
        if(virtualSize0 < nBias) {
            //std::cout << "nBias > snapLastWrite:" << snapLastWrite-(char*)p1 << std::endl;
            return (void*)(bufStart+nBias-(snapLastWrite-(char*)p1));
        }
        else {
            if(snapLastWrite == ((char*)p1+nBias)) {
                //std::cout << "nBias = snapLastWrite" << std::endl;
                return (void*)(bufStart);
            }
            else {
                nLength = (snapLastWrite-(char*)p0)-nBias;
                //std::cout << "nBias < snapLastWrite: " << nLength << std::endl;
                return (void*)((char*)p0+nBias);
            }
        }
    }
}

void* ringBuffer::checkWrite(const unsigned int& nBytes) {

    void *p = NULL;
    if(pWrite == NULL) {
        //std::cout << "ringBuffer::checkWrite, pWrite is NULL!" << std::endl;
        return p;
    }
    if(nBytes > bufSize) {
        //std::cout << "ringBuffer::checkWrite, empty content orspance not enough!" << std::endl;
        return p;
    }

    if(pRead == NULL) {
        p = (void*)pWrite;
        if((long)(bufEnd-pWrite) < (long)nBytes)
            p = (void*)bufStart;
    }
    else {
        if(pRead > pWrite) {
            if((long)(pRead-pWrite) >= (long)nBytes) {
                p = (void*)pWrite;
            }
        }
        else {
            if((long)(bufEnd-pWrite) >= (long)nBytes) {
                p = (void*)pWrite;
            }
            else {
                if((long)(pRead-bufStart) >= (long)nBytes) {
                    p = (void*)bufStart;
                }
            }
        }
    }
    return p;
}

unsigned int ringBuffer::afterWrite(const unsigned int& nBytes) { // must be adapted with checkWrite

    if(nBytes == 0)
        return 0;

    unsigned int writeSize = 0;

    if(pRead == NULL) {
        if((long)(bufEnd-pWrite) < (long)nBytes)
            pWrite = bufStart;

        pRead = pWrite;
        pWrite += nBytes;
        writeSize = nBytes;
        if(pWrite == bufEnd)
            pWrite = bufStart;
        if(pWrite == pRead)
            pWrite = NULL;
    }
    else {
        if(pRead > pWrite) {
            if((long)(pRead-pWrite) >= (long)nBytes) {
                pWrite += nBytes;
                writeSize = nBytes;
                if(pWrite == pRead)
                    pWrite = NULL;
            }
        }
        else {
            if((long)(bufEnd-pWrite) >= (long)nBytes) {
                pWrite += nBytes;
                writeSize = nBytes;
                if(pWrite == bufEnd)
                    pWrite = bufStart;
                if(pWrite == pRead)
                    pWrite = NULL;
            }
            else {
                if((long)(pRead-bufStart) >= (long)nBytes) {
                    pLastWrite = pWrite;
                    pWrite = bufStart;
                    pWrite += nBytes;
                    writeSize = nBytes;
                    if(pWrite == pRead)
                        pWrite = NULL;
                }
            }
        }
    }

    //if(pWrite == NULL)
    //std::cout << "ringBuffer full." << std::endl;

    return writeSize;
}

void* ringBuffer::checkRead(unsigned int& nBytes, void* readPTR) {

    if(pRead == NULL)
        return NULL;
    if(nBytes > bufSize)
        return NULL;
    if(readPTR== nullptr) readPTR=pRead;
    ;
    void* p = NULL;
    int size1;
    if(pWrite == NULL && pLastWrite>readPTR) {
        if((long)(pLastWrite-static_cast<char*>(readPTR)) >= (long)nBytes) {
            p = (void*)readPTR;
        }
        else {
            // the full ring must be readable
            size1 = (int)(pLastWrite-static_cast<char*>(readPTR));
            p = (void*)readPTR;
            nBytes = size1;
        }
    }
    else {
        if(pWrite>pRead && readPTR>=pRead && pWrite>readPTR) {
            if((long)(pWrite-static_cast<char*>(readPTR)) >= (long)nBytes) {
                p = (void*)readPTR;
            }
        }
        else if(pWrite<pRead && pLastWrite>readPTR) {
            if(readPTR>pRead && (long)(pLastWrite-static_cast<char*>(readPTR)+pWrite-bufStart)>=(long)nBytes) {
                if((long)(pLastWrite-static_cast<char*>(readPTR))>=(long)nBytes) {
                    p = (void*)readPTR;
                }
                else {
                    size1 = (int)(pLastWrite-static_cast<char*>(readPTR));
                    p = (void*)readPTR;
                    nBytes = size1;
                }
            }
            else if(readPTR<pWrite && (long)(pWrite-static_cast<char*>(readPTR))>=(long)nBytes) {
                p = (void*)readPTR;
            }
        }
    }
    return p;
}

unsigned int ringBuffer::afterRead(const unsigned int& nBytes) {

    if(nBytes == 0)
        return 0;
    unsigned int readSize=0, size1;

   // printf("afterRead: pLastWrite %ld, pRead %ld, pWrite %ld, nBytes %d\n", pLastWrite, pRead, pWrite, nBytes);
    // make sure the checkRead is called ahead and the readSize is capable, or the readSize will not agree with nBytes
    //readSize = nBytes;
    if(pWrite == NULL) {
        pWrite = pRead;
        if((long)(pLastWrite-pRead) >= (long)nBytes) {
            pRead += nBytes;
            readSize = nBytes;
            if(pRead == pLastWrite) {
                pLastWrite = bufEnd;
                pRead = bufStart;
                if(pRead == pWrite)
                    pRead = NULL;
            }
        }
        else {
            size1 = pLastWrite-pRead;
            pLastWrite = bufEnd;
            pRead = bufStart;
            pRead += (nBytes-size1);
            readSize = nBytes;
            if(pRead == pWrite)
                pRead = NULL;
        }
    }
    else {
        if(pWrite > pRead) {
            if((long)(pWrite-pRead) >= (long)nBytes) {
                pRead += nBytes;
                readSize = nBytes;
                if(pRead == pWrite)
                    pRead = NULL;
            }
        }
        else {
            if((long)(pLastWrite-pRead) >= (long)nBytes) {
                pRead += nBytes;
                readSize = nBytes;
                if(pRead == pLastWrite) {
                    pLastWrite = bufEnd;
                    pRead = bufStart;
                    if(pRead == pWrite)
                        pRead = NULL;
                }
            }
            else {
                if((long)(pLastWrite-pRead+pWrite-bufStart) >= (long)nBytes) {
                    size1 = pLastWrite-pRead;
                    pLastWrite = bufEnd;
                    pRead = bufStart;
                    pRead += (nBytes-size1);
                    readSize = nBytes;
                    if(pRead == pWrite)
                        pRead = NULL;
                }
            }
        }
    }
   // printf("afterRead: pLastWrite %ld, pRead %ld, pWrite %ld\n", pLastWrite, pRead, pWrite);
    return readSize;
}

// check under snap status if the nBytes data are presant, if not return NULL, if yes return vaild pointer with available readout size for onece memcpy
void* ringBuffer::checkSnapRead(unsigned int& nBytes) {

    if(snapSignal != 1)
        return NULL;

    if(snapRead == NULL)
        return NULL;
    // important! the snapSize make sure the read size is capable
    if(nBytes > snapSize) // || nBytes==0)
        return NULL;
    
   // printf("checkSnapRead %d\n", nBytes);
    // always return the snapRead ptr, but the readSize depend on capability of once read out
    void* p = (void*)snapRead;
    if(snapWrite == NULL) {
        if((long)(snapLastWrite-snapRead) < (long)nBytes) {
            nBytes = (int)(snapLastWrite-snapRead);
        }
    }
    else {
        if(snapWrite < snapRead) {
            if((long)(snapLastWrite-snapRead) < (long)nBytes) {
                nBytes = (int)(snapLastWrite-snapRead);
            }
        }
    }
  //  printf("checkSnapRead %d\n", nBytes);
    return p;
}

unsigned int ringBuffer::popSnap(const unsigned int& nBytes) {

    //std::unique_lock<std::mutex> lock0(semMutex);
    //std::unique_lock<std::mutex> lock1(snapMutex);

    if(snapSignal != 1 || snapReadCount != 0)
        return 0;

    snapSignal = 0;
    snapSize = 0;

    if(nBytes==0)
        return 0;

    unsigned int readSize = afterRead(nBytes);
    return readSize;
}
// unsigned  int ringBuffer::dmaRead(void* addr, const unsigned  int& nBytes, void* readPTR) {

//     //std::unique_lock<std::mutex> lock(semMutex);



//     if(snapSignal!=0 || nBytes==0) // do not apply dmaRead with snap mode
//         return 0;
//     if(readPTR== nullptr) readPTR=pRead;
//     unsigned int  readSize = nBytes;
//     void *p = checkRead(readSize, readPTR);
//     if(p == NULL)
//         return 0;

//     if(readSize == nBytes)
//         memcpy(addr, p, nBytes);
//     else {
//         memcpy(addr, p, readSize);
//         addr = (void*)((char*)addr+readSize);
//         memcpy(addr, (void*)bufStart, nBytes-readSize);
//     }

//     unsigned  int dmaSize = afterRead(nBytes);
//     return dmaSize;
// }
