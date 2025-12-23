#ifndef ringBuffer_h
#define ringBuffer_h 1

//#include <mutex>

class ringBuffer {

    public:
        ringBuffer();
        ~ringBuffer();

        bool isVaild();
        int create(const unsigned int& size);
        int release();
        int clear();
        bool isFull();
        bool isEmpty();
        unsigned int dmaApply(const bool& rw, const unsigned int& nBytes, ringBuffer& other);
        unsigned int dmaWrite(const void* addr, const unsigned int& nBytes);
        // dmaRead(void* addr, const unsigned int& nBytes);
        unsigned int setSnapStatus();
        unsigned int getSnapSize();
        unsigned int dmaSnapRead(void* addr, const unsigned int& nBias, const unsigned int& nBytes);
        unsigned int popSnap(const unsigned int& nBytes);
        void* checkWrite(const unsigned int& nBytes);
        unsigned int afterWrite(const unsigned int& nBytes);
        void* getSnapPtr(const unsigned int& nBias, unsigned int& nLength);
        unsigned int dmaRead(void* addr, const unsigned  int& nBytes, void* readPTR= nullptr,bool isafterRead=true);
        unsigned int afterRead(const unsigned int& nBytes);
        void* checkRead(unsigned int& nBytes, void* readPTR= nullptr);
        void show();
        
    private:
        unsigned int nBytesUsed();

        
        
        void* checkSnapRead(unsigned int& nBytes);
        
        
        int addSnapRead();
        int rmSnapRead();

        bool vaild;
        char *bufBase;	/*appied address*/
        char *bufEnd;	/* pointer to end of buffer */
        char *bufStart;		/* pointer to start of buffer ,the position %ALIGNMENT*/
        unsigned int bufSize;
        char *pWrite;       /* where to write next */
        char *pRead;    /* where to read next */
        char *pLastWrite;   /* where the data was written before the write pointer was skipped to the bottom */
        unsigned int nBufSize;
        //std::mutex semMutex;


        char *snapWrite;
        char *snapRead;
        char *snapLastWrite;
        //std::mutex snapMutex;
        unsigned int snapSize;
        unsigned int snapSignal;
        unsigned int snapReadCount;
};

#endif
