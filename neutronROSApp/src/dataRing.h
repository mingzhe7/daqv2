#ifndef dataRing_h
#define dataRing_h 1

#include <mutex>
#include "ringBuffer.h"
#include "semaphore.h"

class dataRing {
    public:
        dataRing();
        ~dataRing();

        struct dataMsg {
            long signal;
            unsigned int size;
            unsigned int count;
        };

#define DATARING_RINGSIZE 100000000
        int init(const unsigned int &size=DATARING_RINGSIZE, const int &key=0);
        int release();
        int getMsgQue();

        int clear();
        unsigned int getRingSize();
        unsigned int getTotalSize();
        unsigned int dataWrite(const void* addr, const unsigned int& nBytes, const int &sendMsg=2); // default sending message
        unsigned int snapRead(void* addr, const unsigned int& nBias, const unsigned int& nBytes);
        unsigned int setSnap();
        void* getSnapPtr(const unsigned int& nBias, unsigned int& nBytes);
        unsigned int getSnapSize();
        unsigned int popSnap(const unsigned int& nBytes);
        void wait();
        void wait(const int &us);
        void signal();
        unsigned int dmaRead(void* addr, const unsigned  int& nBytes, void* readPTR= nullptr);
        unsigned int dmaRead2(void* addr, const unsigned  int& nBytes, void* readPTR= nullptr, bool isafterRead=true);
        void* getWrite(const unsigned int& nBytes ); 
        unsigned int afterWrite(const unsigned int& nBytes); // after write, the ring will be updated
    private:
        /* data */
        ringBuffer* ring;
        unsigned int ringSize, totalSize;
        key_t ringKey;
        int ringMsgQue;
        dataMsg ringMsg;
        std::mutex ringMutex;
        sem::semaphore ringSem;
};
#endif
