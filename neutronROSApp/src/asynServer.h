/**
 *  Filename: asynServer.h
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#ifndef asynServer_h
#define asynServer_h 1

#include <asynPortDriver.h>
#include <epicsTypes.h>
#include <epicsEvent.h>
#include <string>
#include <list>
#include <map>
#include <mutex>

#include "rosDevice.h"

class configManager;

class asynServer : public asynPortDriver {
    public:
        struct commandPack {
            std::string cmd;
            int devIdx;
            int paramIdx;
            std::string paramName;
            int ivalue;
            uint32_t u32value;
            double fvalue;
            long lvalue;
            std::string svalue;
            void* pvalue; // ptr of value
            int opIdx;
            bool readback=false;
        };

    public:
        asynServer(const char* portName, const int& max);
        ~asynServer();

        virtual int init(rosDevice *pD);
        virtual int release();
        virtual bool checkState(void* param[]=NULL);

        virtual asynStatus readOctet(asynUser *pasynUser, char *value, size_t maxChars, size_t *nActual, int *eomReason);
        virtual asynStatus writeOctet(asynUser *pasynUser, const char *value, size_t maxChars, size_t *nActual);
        virtual asynStatus readInt32(asynUser *pasynUser, epicsInt32 *value);
        virtual asynStatus writeInt32(asynUser *pasynUser, epicsInt32 value);
        virtual asynStatus readInt64(asynUser *pasynUser, epicsInt64 *value);
        virtual asynStatus writeInt64(asynUser *pasynUser, epicsInt64 value);
        virtual asynStatus readFloat64(asynUser *pasynUser, epicsFloat64 *value);
        virtual asynStatus writeFloat64(asynUser *pasynUser, epicsFloat64 value);
        virtual asynStatus readUInt32Digital(asynUser *pasynUser, epicsUInt32 *value, epicsUInt32 mask);
        virtual asynStatus writeUInt32Digital(asynUser *pasynUser, epicsUInt32 value, epicsUInt32 mask);

        //virtual void controlTask()=0;
        //virtual void configTask()=0;
        void aliveTask();
        int doAction(const std::string &cmd, void *ret=NULL, void* param[]=NULL);

    protected:
        // index for general parameters of asynROS, actually not used
        int P_Control;
        int P_State;
        int P_Config;
        int P_Ack;
        int P_Alive;
        int P_Readout;
        int P_EventMessage;
        int P_MetaMessage;
        int P_RawMessage;
        int P_LocalSave;
        int P_Alarm;
        int P_Dummy;

        // redundency for general parameters
        std::string cmdControl;
        epicsInt32 state;
        std::string cmdConfig;
        std::string ackConfig;
        epicsInt64 alive;
        epicsInt32 readout;
        epicsInt32 eventMessage;
        epicsInt32 metaMessage;
        epicsInt32 rawMessage;
        epicsInt32 localSave;
        std::string alarm;
        epicsInt32 dummy;

        volatile bool runCtrl; // this is not the runCtrl in smBase
        epicsEventId eventControl;
        epicsEventId eventConfig;
        commandPack cmdPack;

        std::mutex actMutex;

        std::map<int, std::map<int, int>* > *rbAction;

        std::map<std::string, int>* cmdMap;
        std::map<int, std::string>* stateMap;
        config::configManager *pConfig;
        rosDevice *pDev;
};

#endif
