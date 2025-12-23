#ifndef ringPointer_h
#define ringPointer_h 1

#include <mutex>

#include "semaphore.h"

class ringPointer {
    public:
        ringPointer();
        virtual ~ringPointer();

    public:
        #define RINGPOINTER_RINGSIZE 100
        bool isVaild();
        virtual int init(const unsigned int& size=RINGPOINTER_RINGSIZE);
		virtual int release();

        int setPointer(void** pArray);
		int clear(); // must clear the element content first outside the class        
		
		int setBarLength(const unsigned int& length);
		unsigned int getBarLength();

        unsigned int getRingSize();
        unsigned int getUsedSize();

        // shoule not expose the ptr to user, it may probably cause memory problem
        void** getReadPointer(const unsigned int& bias=0);
        void** getWritePointer();
        int afterRead();
        int afterWrite();
        unsigned int popRead(const unsigned int& popSize);

        int setAux(int** pArray);
        int* getAux(void** p0);
        int setAuxLength(const unsigned int& length);
        unsigned int getAuxLength();
        int setMark(int** pArray);
        int* getMark(void** p0);
        int setMarkLength(const unsigned int& length);
        unsigned int getMarkLength();

        void wait();
        void wait(const int& us);
        void signal();

    private:
        int **pAux, **pMark; // Aux for data indication, Mark for single-write-multi-read
        void **pData, **pStart, **pEnd, **pWrite, **pRead;
        bool vaild;
        unsigned int ringSize, usedSize, barLength, auxLength, markLength;
        std::mutex ringMutex;
        sem::semaphore ringSem;
};

#endif
