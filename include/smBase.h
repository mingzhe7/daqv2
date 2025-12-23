#ifndef smBase_h
#define smBase_h 1

#include <string>

// for futher register operation
class regData {
    public:
        //regData() {};
        //virtual ~regData() {};
        virtual void setValueS(std::stringstream& ss) = 0;
        virtual void setValueP(const void* p) = 0;
        virtual void* getValueP() = 0;
        virtual std::string getValueS() = 0;
        virtual regData& ptr(const void* p) = 0;
};

class smBase {
    public:
        typedef enum {CMID_INIT=0, CMID_CONF, CMID_START, CMID_STOP, CMID_EXIT, CMID_RELEASE, CMID_RESET, CMID_EXCEPT, CMID_ACK, CMID_COTF, CMD_AMOUNT} command;
        typedef enum {STID_WAITING=0, STID_INITIALIZED, STID_READY, STID_RUNNING, STID_ERROR, STATE_AMOUNT} fState;
        typedef int(smBase::*pFunc)(void* ret, void* param[]);

    public:
        smBase(const std::string& n);
        virtual ~smBase();
        virtual int doAction(command cmId, void* ret=NULL, void* param[]=NULL);
        virtual int setConfig(std::string &cfg) {return stId;};

    protected:
        virtual int anyIMPO(void* ret=NULL, void* param[]=NULL) {return stId;};
        virtual int init(void* ret=NULL, void* param[]=NULL) {stId=STID_INITIALIZED;return stId;};
        virtual int configure(void* ret=NULL, void* param[]=NULL) {stId=STID_READY;return stId;};
        virtual int start(void* ret=NULL, void* param[]=NULL) {stId=STID_RUNNING;return stId;};
        virtual int stop(void* ret=NULL, void* param[]=NULL) {stId=STID_READY;return stId;};
        virtual int exit(void* ret=NULL, void* param[]=NULL) {stId=STID_INITIALIZED;return stId;};
        virtual int release(void* ret=NULL, void* param[]=NULL) {stId=STID_WAITING;return stId;};
        virtual int reset(void* ret=NULL, void* param[]=NULL) {stId=STID_WAITING;return stId;};
        virtual int except(void* ret=NULL, void* param[]=NULL) {stId=STID_ERROR;return stId;};
        virtual int ackError(void* ret=NULL, void* param[]=NULL) {stId=STID_WAITING;return stId;};
        virtual int cotf(void* ret=NULL, void* param[]=NULL) {return stId;};

    protected:
        pFunc actions[CMD_AMOUNT][STATE_AMOUNT];
        volatile fState stId;
        std::string name;
};

#endif
