#ifndef dataPool_h
#define dataPool_h 1

#include "semaphore.h"
#include "ringPool.h"

class dataPool {
    public:
        dataPool();
        ~dataPool();

        struct dataMsg {
            long signal;
            unsigned int size;
            unsigned int count;
        };

#define DATAPOOL_POOLSIZE 200
#define DATAPOOL_POOLLENGTH 2000000
        int init(const unsigned int &size=DATAPOOL_POOLSIZE, const unsigned int &length=DATAPOOL_POOLLENGTH, const int &key=100);
        int release();
        int getMsgQue();

        int clear();
        //int setPoolLength(const unsigned int &length);
        unsigned int getPoolLength();
        unsigned int getPoolSize();
        unsigned int getTotalSize();
        unsigned int trivalWriteDone(const unsigned int& sendSize, const int &sendMsg=2);
        unsigned int dataWrite(const void* addr, const unsigned int& nBytes, const int &sendMsg=2); // default sending message
        unsigned int dataRead(void* addr, const unsigned int& nBytes, const int &sendMsg=0);
        void* getWritePtr(); // take care for the usage
        void* getReadPtr(const unsigned int &bias=0);
        unsigned int popRead(const unsigned int &popSize=1);
        void wait();
        void wait(const int &us);
        void signal();
    
    private:
        /* data */
        ringPool* pool;
        unsigned int poolSize, poolLength, totalSize;// ringSize is the poolSize
        key_t poolKey;
        int poolMsgQue;
        dataMsg poolMsg;
        std::mutex poolMutex;
        sem::semaphore poolSem;
};
#endif
