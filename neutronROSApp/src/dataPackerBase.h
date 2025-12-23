#ifndef dataPackerBase_h
#define dataPackerBase_h 1

#include <thread>

#include "dataRing.h"
#include "ringPointer.h"
#include "configManager.h"
#include "cudaRing1D.h"

class dataPackerBase {

    public:
        typedef enum {RAWIDX_None=0, RAWIDX_Head, RAWIDX_Length, RAWIDX_Data, RAWIDX_End} rawIDX;

    public:
        dataPackerBase(std::vector<dataRing*> *pRS, cudaRing1D *R1);
        ~dataPackerBase();
        virtual int init();
        virtual int release();
        virtual int configure();
        virtual int exit();
        virtual int start();
        virtual int stop();

    protected:
        virtual void run();

    protected:
        std::vector<dataRing*> *pRings;
        cudaRing1D *pPointer;
        volatile bool runCtrl;
        std::thread *t0;

        config::configManager *pConfig;
};
#endif
