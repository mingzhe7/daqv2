/**
 *  Filename: asynMonitor.h
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#ifndef asynMonitor_h
#define asynMonitor_h 1

#include "asynServer.h"

class asynMonitor : public asynServer {
    public:
        asynMonitor(const char* portName, const int& max=1);
        ~asynMonitor();

        //void configTask();

    protected:
        int P_Temperature;
        epicsInt32 temperature;
};

#endif
