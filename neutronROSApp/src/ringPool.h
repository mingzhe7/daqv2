#ifndef ringPool_h
#define ringPool_h 1

class ringPool {
    public:
        ringPool();
        ~ringPool();

        bool isVaild();
        int create(const unsigned int &size, const unsigned int &length);
        int release();
        int clear();
        bool isFull();
        bool isEmpty();
        int setPoolLength(const unsigned int &length);
        unsigned int getPoolLength();
        unsigned int getPoolSize();
        unsigned int getUsedSize();
        // shoule not expose the ptr to user, it may probably cause memory problem
        void* getReadPtr(const unsigned int &bias=0);
        void* getWritePtr();
        unsigned int read(void* addr, const unsigned int& nBytes);
        int afterRead();
        unsigned int write(const void* addr, const unsigned int& nBytes);
        int afterWrite();
        unsigned int popRead(const unsigned int &popSize=1);

    private:
        char *pBase, *pStart, *pEnd, *pWrite, *pRead;
        bool vaild;
        unsigned int poolLength, poolSize, usedSize, writeBias;
        //std::mutex ringMutex;
};
#endif
