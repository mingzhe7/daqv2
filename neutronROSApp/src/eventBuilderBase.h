/**
 *  Filename: eventBuilderBase.h
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#ifndef eventBuilderBase_h 
#define eventBuilderBase_h 1

#include <thread>

#include "ringPointer.h"
#include "configManager.h"

class eventBuilderBase {

    public:
        eventBuilderBase(ringPointer *pR0=NULL, ringPointer *pR1=NULL, ringPointer *pR2=NULL);
        virtual ~eventBuilderBase();
        virtual int init();
        virtual int release();
        virtual int configure();
        virtual int exit();
        virtual int start();
        virtual int stop();

    protected:
        virtual void run();

    protected:
        ringPointer *pRing0; // for eventStruct
        ringPointer *pRing1; // for metaStruct
        ringPointer *pRing2; // for pulseRawData

        volatile bool runCtrl;
        std::thread *t0;

        config::configManager *pConfig;
};
#endif
