/**
 *  Filename: asnyServer.c
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#include <epicsTime.h>
#include <epicsThread.h>
#include <epicsString.h>
#include <epicsTimer.h>
#include <epicsMutex.h>
#include <iostream>
#include <stdio.h>
#include <unistd.h>

#include "asynServer.h"
#include "common.h"

#define P_CONTROL_NAME	"DEVICE_CONTROL"	/* asynOctet, o/w */
#define P_STATE_NAME   "DEVICE_STATE"    /* asynInt32, r/o */
#define P_CONFIG_NAME   "DEVICE_CONFIG"    /* asynOctet, o/w */
#define P_ACK_NAME   "DEVICE_ACK"    /* asynOctet, r/o */
#define P_ALIVE_NAME "DEVICE_ALIVE"    /* asynInt64, r/o */
//#define P_READOUT_NAME "DEVICE_READOUT"    /* asynInt32, r/o */
//#define P_EVENTMESSAGE_NAME "DEVICE_EVENTMESSAGE"    /* asynInt32, r/o */
//#define P_METAMESSAGE_NAME "DEVICE_METAMESSAGE"    /* asynInt32, r/o */
//#define P_RAWMESSAGE_NAME "DEVICE_RAWMESSAGE"    /* asynInt32, r/o */
//#define P_LOCALSAVE_NAME "DEVICE_LOCALSAVE"    /* asynInt32, r/o */
//#define P_ALARM_NAME   "DEVICE_ALARM"    /* asynOctet, r/o */
#define P_DUMMY_NAME   "DEVICE_DUMMY"    /* asynInt32, r/w */

using namespace std;

static const char *driverName="asynServer";

void aliveTask(void *drvPvt) {
    asynServer *pPvt = (asynServer *)drvPvt;
    pPvt->aliveTask();
}


asynServer::asynServer(const char *portName, const int& max) : asynPortDriver(portName, max, asynCommonMask|asynDrvUserMask|asynOptionMask|asynInt32Mask|asynUInt32DigitalMask|asynFloat64Mask|asynOctetMask|asynInt32ArrayMask|asynGenericPointerMask|asynEnumMask|asynInt64Mask, asynInt32Mask|asynUInt32DigitalMask|asynFloat64Mask|asynOctetMask|asynInt32ArrayMask|asynGenericPointerMask|asynEnumMask|asynInt64Mask, ASYN_CANBLOCK, 1, 0, 0) {
    const char *functionName = "asynServer";
}

asynServer::~asynServer() {
}

int asynServer::init(rosDevice *pD) {

    pDev = pD;
    // init configManager
    pConfig = config::configManager::getInstance();
    pConfig->init(this);
    // add to paraStore in configManager 
    P_Control = pConfig->addParamString(P_CONTROL_NAME);
    P_State = pConfig->addParamInt32(P_STATE_NAME);
    P_Config = pConfig->addParamString(P_CONFIG_NAME);
    P_Ack = pConfig->addParamString(P_ACK_NAME);
    P_Alive = pConfig->addParamInt64(P_ALIVE_NAME);
    //P_Readout = pConfig->addParamInt32(P_READOUT_NAME);
    //P_EventMessage = pConfig->addParamInt32(P_EVENTMESSAGE_NAME);
    //P_MetaMessage = pConfig->addParamInt32(P_METAMESSAGE_NAME);
    //P_RawMessage = pConfig->addParamInt32(P_RAWMESSAGE_NAME);
    //P_LocalSave = pConfig->addParamInt32(P_LOCALSAVE_NAME);
    //P_Alarm = pConfig->addParamString(P_ALARM_NAME);
    P_Dummy = pConfig->addParamInt32(P_DUMMY_NAME);
    // set value instead of calling setXXXParam
    pConfig->setParamString(P_CONTROL_NAME, "RESET");
    pConfig->setParamInt32(P_STATE_NAME, 0);
    pConfig->setParamString(P_CONFIG_NAME, "");
    pConfig->setParamString(P_ACK_NAME, "");
    pConfig->setParamInt64(P_ALIVE_NAME, 0);
    //pConfig->setParamInt32(P_READOUT_NAME, 0);
    //pConfig->setParamInt32(P_EVENTMESSAGE_NAME, 0);
    //pConfig->setParamInt32(P_METAMESSAGE_NAME, 0);
    //pConfig->setParamInt32(P_RAWMESSAGE_NAME, 0);
    //pConfig->setParamInt32(P_LOCALSAVE_NAME, 0);
    //pConfig->setParamString(P_ALARM_NAME, "");
    pConfig->setParamInt32(P_DUMMY_NAME, 0);
    // add dummy into otfStore and rbStore
    pConfig->setOTF(0, P_DUMMY_NAME);
    pConfig->setRB(0, P_DUMMY_NAME);

    state = 0;
    
    /*
    eventControl = epicsEventCreate(epicsEventEmpty);
    eventConfig = epicsEventCreate(epicsEventEmpty);
    rbAction = new std::map<int, std::map<int, int>* >();
    rbAction->clear();
    for(int i=0; i<maxAddr; i++) {
        std::map<int, int>* tmpRB = new std::map<int, int>();
        rbAction->insert(pair<int, std::map<int, int>* >(i, tmpRB));
    }
    */

    cmdMap = new map<string, int>;
    cmdMap->clear();
    (*cmdMap)["INIT"] = 0;
    (*cmdMap)["CONF"] = 1;
    (*cmdMap)["START"] = 2;
    (*cmdMap)["STOP"] = 3;
    (*cmdMap)["EXIT"] = 4;
    (*cmdMap)["RELEASE"] = 5;
    (*cmdMap)["RESET"] = 6;
    (*cmdMap)["EXCEPT"] = 7;
    (*cmdMap)["ACK"] = 8;
    (*cmdMap)["COTF"] = 9;
    stateMap = new map<int, string>;
    stateMap->clear();
    (*stateMap)[0] = "WAITING";
    (*stateMap)[1] = "INITIALIZED";
    (*stateMap)[2] = "READY";
    (*stateMap)[3] = "RUNNING";
    (*stateMap)[4] = "ERROR";

    asynStatus status;
    status = (asynStatus)(epicsThreadCreate("asynServerAlive", epicsThreadPriorityMedium, epicsThreadGetStackSize(epicsThreadStackMedium), (EPICSTHREADFUNC)::aliveTask, this) == NULL);
    if(status) {
        printf("%s: epicsThreadCreate configTask failure\n", driverName);
        return -1;
    }
    
    cmdControl = "INIT";
    void *param[] = {NULL};
    pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
    int res = doAction(cmdControl, NULL, param);
    pConfig->setParamInt32(P_STATE_NAME, state);
    if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;

    return 0;
}

int asynServer::release() {
   asynStatus status;
   void *param[] = {NULL};
   int res;
   // do not use if-elseif, the action needs to step down
   if(state==3) {
        cmdControl = "STOP";
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
   }
   if(state==2) {
       cmdControl = "EXIT";
       pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
       res = doAction(cmdControl, NULL, param);
       pConfig->setParamInt32(P_STATE_NAME, state);
       if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
   }
   if(state==1) {
       cmdControl = "RELEASE";
       pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
       res = doAction(cmdControl, NULL, param);
       pConfig->setParamInt32(P_STATE_NAME, state);
       if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
   }
   if(state==4) {
       cmdControl = "ACK";
       pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
       res = doAction(cmdControl, NULL, param);
       pConfig->setParamInt32(P_STATE_NAME, state);
       if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
   }
   pConfig->release();
   //for(int i=0; i<maxAddr; i++) {
   //    (*rbAction)[i]->clear();
   //}
   //rbAction->clear();

   delete pDev;
   pDev = NULL;
   delete cmdMap;
   cmdMap = NULL;
   delete stateMap;
   stateMap = NULL;
   //delete rbAction;
   //rbAction = NULL;

   return 0;
}

bool asynServer::checkState(void *param[]) {
    if(state==0 || state==4)
        return false;
    else
        return true;
}

asynStatus asynServer::readOctet(asynUser *pasynUser, char *value, size_t maxChars, size_t *nActual, int *eomReason) {
    int function;
    const char *paramName;
    int addr;
    asynStatus status = asynSuccess;
    epicsTimeStamp timeStamp; getTimeStamp(&timeStamp);
    static const char *functionName = "readOctet";

    int opIdx = 1; // read
    int res;

    status = parseAsynUser(pasynUser, &function, &addr, &paramName);
    if(status!=asynSuccess) {
        return status;
    }

    if(pConfig->checkOTF(addr, paramName, opIdx)) {
        cmdPack.cmd = "COTF";
        cmdPack.devIdx = addr;
        cmdPack.paramIdx = function;
        cmdPack.paramName = paramName;
        //cmdPack.svalue = value;
        cmdPack.pvalue = (void*)&cmdPack.svalue;
        cmdPack.opIdx = opIdx;
        cmdPack.readback = true;

        cmdControl = "COTF";
        void *param[] = {(void*)&cmdPack};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }

    /* We just read the current value of the parameter from the parameter library.
     * Those values are updated whenever anything could cause them to change */
    status = (asynStatus)getStringParam(addr, function, (int)maxChars, value);
    /* Set the timestamp */
    pasynUser->timestamp = timeStamp;
    getParamAlarmStatus(addr, function, &pasynUser->alarmStatus);
    getParamAlarmSeverity(addr, function, &pasynUser->alarmSeverity);
    if(status) {
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize, "%s:%s: status=%d, function=%d, name=%s, value=%s", driverName, functionName, status, function, paramName, value);
    }
    else {
        asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s:%s: function=%d, name=%s, value=%s\n", driverName, functionName, function, paramName, value);
    }

    if(eomReason) {
        *eomReason = ASYN_EOM_END;
    }

    *nActual = strlen(value)+1;
    return status;
}

asynStatus asynServer::writeOctet(asynUser *pasynUser, const char *value, size_t nChars, size_t *nActual) {
    int addr;
    int function;
    const char *paramName;
    asynStatus status = asynSuccess;
    static const char *functionName = "writeOctet";

    int opIdx = 2; // write
    int res;

    status = parseAsynUser(pasynUser, &function, &addr, &paramName); 
    if(status!=asynSuccess) {
        return status;
    }

    // handle command
    if(function==P_Control) {
        cmdControl = value;
        void *param[] = {NULL};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }
    else if(function==P_Config) {
        cmdConfig = value;
        pConfig->setConfig(cmdConfig); // use it carefully
    }
    else if(pConfig->checkOTF(addr, paramName, opIdx)) {
        cmdPack.cmd = "COTF";
        cmdPack.devIdx = addr;
        cmdPack.paramIdx = function;
        cmdPack.paramName = paramName;
        cmdPack.svalue = value;
        cmdPack.pvalue = (void*)&cmdPack.svalue;
        cmdPack.opIdx = opIdx;
        // the read-back parameter must not pipe up with itself, the 2nd IO pack must wait until previous readback finish
        if(pConfig->checkRB(addr, paramName)) {
            cmdPack.readback = true;
            //if((*rbAction)[devIdx][function]==1) {
            //    pConfig->recieveRBMessage(devIdx, function);
            //}
            //(*rbAction)[devIdx][function]++;
        }
        // send the cmdPack last in case of IO pack finsh earlier then readback waiting
        cmdControl = "COTF";
        void *param[] = {(void*)&cmdPack};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }
    else {
        /* Set the parameter in the parameter library. */
        status = (asynStatus)setStringParam(addr, function, (char *)value);
        if(ROSDEBUG) cout << "asynServer writeOctet: paramIdx " << function << ", value " << value << endl;
        /* Do callbacks so higher layers see any changes */
        status = (asynStatus)callParamCallbacks(addr, addr);
        if(status) {
            epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize, "%s:%s: status=%d, function=%d, name=%s, value=%s", driverName, functionName, status, function, paramName, value);
        }
        else {        
            asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s:%s: function=%d, name=%s, value=%s\n", driverName, functionName, function, paramName, value);
        }
    }

    *nActual = nChars;
    return status;
}

asynStatus asynServer::readInt32(asynUser *pasynUser, epicsInt32 *value) {
    int function;
    const char *paramName;
    int addr;
    asynStatus status = asynSuccess;
    epicsTimeStamp timeStamp; getTimeStamp(&timeStamp);
    static const char *functionName = "readInt32";

    int opIdx = 1; // read
    int res;

    status = parseAsynUser(pasynUser, &function, &addr, &paramName);
    if(status!=asynSuccess) {
        return status;
    }

    if(pConfig->checkOTF(addr, paramName, opIdx)) {
        cmdPack.cmd = "COTF";
        cmdPack.devIdx = addr;
        cmdPack.paramIdx = function;
        cmdPack.paramName = paramName;
        //cmdPack.ivalue = value;
        cmdPack.pvalue = (void*)&cmdPack.ivalue;
        cmdPack.opIdx = opIdx;
        cmdPack.readback = true;

        cmdControl = "COTF";
        void *param[] = {(void*)&cmdPack};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }

    /* We just read the current value of the parameter from the parameter library.
     * Those values are updated whenever anything could cause them to change */
    status = (asynStatus) getIntegerParam(addr, function, value);
    /* Set the timestamp */
    pasynUser->timestamp = timeStamp;
    getParamAlarmStatus(addr, function, &pasynUser->alarmStatus);
    getParamAlarmSeverity(addr, function, &pasynUser->alarmSeverity);
    if(status) {
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize, "%s:%s: status=%d, function=%d, name=%s, value=%d", driverName, functionName, status, function, paramName, *value);
    }
    else{
        asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s:%s: function=%d, name=%s, value=%d\n", driverName, functionName, function, paramName, *value);
    }

    return status;
}

asynStatus asynServer::writeInt32(asynUser *pasynUser, epicsInt32 value) {
    int addr;
    int function;
    const char *paramName;
    asynStatus status = asynSuccess;
    const char* functionName = "writeInt32";

    int opIdx = 2; // write
    int res;

    status = parseAsynUser(pasynUser, &function, &addr, &paramName); 
    if(status!=asynSuccess) {
        return status;
    }

    if(pConfig->checkOTF(addr, paramName, opIdx)) {
        cmdPack.cmd = "COTF";
        cmdPack.devIdx = addr;
        cmdPack.paramIdx = function;
        cmdPack.paramName = paramName;
        cmdPack.ivalue = value;
        cmdPack.pvalue = (void*)&cmdPack.ivalue;
        cmdPack.opIdx = opIdx;
        // the read-back parameter must not pipe up with itself, the 2nd IO pack must wait until previous readback finish
        if(pConfig->checkRB(addr, paramName)) {
            cmdPack.readback = true;
            //if((*rbAction)[devIdx][function]==1) {
            //    pConfig->recieveRBMessage(devIdx, function);
            //}
            //(*rbAction)[devIdx][function]++;
        }
        // send the cmdPack last in case of IO pack finsh earlier then readback waiting
        cmdControl = "COTF";
        void *param[] = {(void*)&cmdPack};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }
    else {
        /* Set the parameter in the parameter library. */
        status = (asynStatus) setIntegerParam(function, value);
        if(ROSDEBUG) cout << "asynServer writeInt32: paramIdx " << function << ", value " << value << endl;
        /* Do callbacks so higher layers see any changes */
        status = (asynStatus) callParamCallbacks(addr, addr);
        if(status) {
            epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize, "%s:%s: status=%d, function=%d, name=%s, value=%d", driverName, functionName, status, function, paramName, value);
        }
        else {       
            asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s:%s: function=%d, name=%s, value=%d\n", driverName, functionName, function, paramName, value);
        }
    }

    return status;
}

asynStatus asynServer::readInt64(asynUser *pasynUser, epicsInt64 *value) {
	int function;
	const char *paramName;
    int addr;
    asynStatus status = asynSuccess;
    epicsTimeStamp timeStamp; getTimeStamp(&timeStamp);
    static const char *functionName = "readInt64";

	int opIdx = 1; // read
    int res;

    status = parseAsynUser(pasynUser, &function, &addr, &paramName);
    if(status!=asynSuccess) {
        return status;
    }

    if(pConfig->checkOTF(addr, paramName, opIdx)) {
        cmdPack.cmd = "COTF";
        cmdPack.devIdx = addr;
        cmdPack.paramIdx = function;
        cmdPack.paramName = paramName;
        //cmdPack.lvalue = value;
        cmdPack.pvalue = (void*)&cmdPack.lvalue;
        cmdPack.opIdx = opIdx;
        cmdPack.readback = true;

        cmdControl = "COTF";
        void *param[] = {(void*)&cmdPack};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }

    /* We just read the current value of the parameter from the parameter library.
     * Those values are updated whenever anything could cause them to change */
    status = (asynStatus) getInteger64Param(addr, function, value);
    /* Set the timestamp */
    pasynUser->timestamp = timeStamp;
    getParamAlarmStatus(addr, function, &pasynUser->alarmStatus);
    getParamAlarmSeverity(addr, function, &pasynUser->alarmSeverity);
    if(status) {
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize, "%s:%s: status=%d, function=%d, name=%s, value=%lld", driverName, functionName, status, function, paramName, *value);
    }
    else {
        asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s:%s: function=%d, name=%s, value=%lld\n", driverName, functionName, function, paramName, *value);
    }

    return status;
}

asynStatus asynServer::writeInt64(asynUser *pasynUser, epicsInt64 value) {
    int function ;
    const char *paramName;
    int addr;
    asynStatus status = asynSuccess;
    const char* functionName = "writeInt64";

    int opIdx = 2; // write
    int res;

    status = parseAsynUser(pasynUser, &function, &addr, &paramName);
    if(status!=asynSuccess) {
        return status;
    }

    if(pConfig->checkOTF(addr, paramName, opIdx)) {
        cmdPack.cmd = "COTF";
        cmdPack.devIdx = addr;
        cmdPack.paramIdx = function;
        cmdPack.paramName = paramName;
        cmdPack.lvalue = value;
        cmdPack.pvalue = (void*)&cmdPack.lvalue;
        cmdPack.opIdx = opIdx;
        // the read-back parameter must not pipe up with itself, the 2nd IO pack must wait until previous readback finish
        if(pConfig->checkRB(addr, paramName)) {
            cmdPack.readback = true;
            //if((*rbAction)[devIdx][function]==1) {
            //    pConfig->recieveRBMessage(devIdx, function);
            //}
            //(*rbAction)[devIdx][function]++;
        }
        // send the cmdPack last in case of IO pack finsh earlier then readback waiting
        cmdControl = "COTF";
        void *param[] = {(void*)&cmdPack};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }
    else {
        /* Set the parameter in the parameter library. */
        status = (asynStatus) setInteger64Param(addr, function, value);
        if(ROSDEBUG) cout << "asynServer writeInt64: paramIdx " << function << ", value " << value << endl;
        /* Do callbacks so higher layers see any changes */
        status = (asynStatus)callParamCallbacks(addr, addr);
        if(status) {
            epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize, "%s:%s: status=%d, function=%d, name=%s, value=%lld", driverName, functionName, status, function, paramName, value);
        }
        else {
            asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s:%s: function=%d, name=%s, value=%lld\n", driverName, functionName, function, paramName, value);
        }
    }

    return status;
}

asynStatus asynServer::readFloat64(asynUser *pasynUser, epicsFloat64 *value) {
    int function;
    const char *paramName;
    int addr;
    asynStatus status = asynSuccess;
    epicsTimeStamp timeStamp; getTimeStamp(&timeStamp);
    static const char *functionName = "readFloat64";

    int opIdx = 1; // read
    int res;

    status = parseAsynUser(pasynUser, &function, &addr, &paramName);
    if(status!=asynSuccess) {
        return status;
    }

    if(pConfig->checkOTF(addr, paramName, opIdx)) {
        cmdPack.cmd = "COTF";
        cmdPack.devIdx = addr;
        cmdPack.paramIdx = function;
        cmdPack.paramName = paramName;
        //cmdPack.fvalue = value;
        cmdPack.pvalue = (void*)&cmdPack.fvalue;
        cmdPack.opIdx = opIdx;
        cmdPack.readback = true;

        cmdControl = "COTF";
        void *param[] = {(void*)&cmdPack};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }

    /* We just read the current value of the parameter from the parameter library.
     * Those values are updated whenever anything could cause them to change */
    status = (asynStatus) getDoubleParam(addr, function, value);
    /* Set the timestamp */
    pasynUser->timestamp = timeStamp;
    getParamAlarmStatus(addr, function, &pasynUser->alarmStatus);
    getParamAlarmSeverity(addr, function, &pasynUser->alarmSeverity);
    if(status==asynParamUndefined) {
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize, "%s:%s: status=%d, function=%d, name=%s, value is undefined", driverName, functionName, status, function, paramName );
    }
    else if(status) {
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize, "%s:%s: status=%d, function=%d, name=%s, value=%f", driverName, functionName, status, function, paramName, *value);
    }
    else {
        asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s:%s: function=%d, name=%s, value=%f\n", driverName, functionName, function, paramName, *value);
    }

    return status;
}

asynStatus asynServer::writeFloat64(asynUser *pasynUser, epicsFloat64 value) {
    int function;
    const char *paramName;
    asynStatus status = asynSuccess;
    int addr;
    static const char *functionName = "writeFloat64";

    int opIdx = 2; // write
    int res;

    status = parseAsynUser(pasynUser, &function, &addr, &paramName);
    if(status!=asynSuccess) {
        return status;
    }

    if(pConfig->checkOTF(addr, paramName, opIdx)) {
        cmdPack.cmd = "COTF";
        cmdPack.devIdx = addr;
        cmdPack.paramIdx = function;
        cmdPack.paramName = paramName;
        cmdPack.fvalue = value;
        cmdPack.pvalue = (void*)&cmdPack.fvalue;
        cmdPack.opIdx = opIdx;
        // the read-back parameter must not pipe up with itself, the 2nd IO pack must wait until previous readback finish
        if(pConfig->checkRB(addr, paramName)) {
            cmdPack.readback = true;
            //if((*rbAction)[devIdx][function]==1) {
            //    pConfig->recieveRBMessage(devIdx, function);
            //}
            //(*rbAction)[devIdx][function]++;
        }
        // send the cmdPack last in case of IO pack finsh earlier then readback waiting
        cmdControl = "COTF";
        void *param[] = {(void*)&cmdPack};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }
    else {
        /* Set the parameter and readback in the parameter library. */
        status = setDoubleParam(addr, function, value);
        if(ROSDEBUG) cout << "asynServer writeFloat64: paramIdx " << function << ", value " << value << endl;
        /* Do callbacks so higher layers see any changes */
        status = callParamCallbacks(addr, addr);
        if(status) {
            asynPrint(pasynUser, ASYN_TRACE_ERROR, "%s:%s: error, status=%d function=%d, name=%s, value=%f\n", driverName, functionName, status, function, paramName, value);
        }
        else {
            asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s:%s: function=%d, name=%s, value=%f\n", driverName, functionName, function, paramName, value);
        }
    }

    return status;
}

asynStatus asynServer::readUInt32Digital(asynUser *pasynUser, epicsUInt32 *value, epicsUInt32 mask) {
    int function;
    const char *paramName;
    int addr;
    asynStatus status = asynSuccess;
    epicsTimeStamp timeStamp; getTimeStamp(&timeStamp);
    static const char *functionName = "readUInt32Digital";

    int opIdx = 1; // read
    int res;

    status = parseAsynUser(pasynUser, &function, &addr, &paramName);
    if(status!=asynSuccess) {
        return status;
    }

    if(pConfig->checkOTF(addr, paramName, opIdx)) {
        cmdPack.cmd = "COTF";
        cmdPack.devIdx = addr;
        cmdPack.paramIdx = function;
        cmdPack.paramName = paramName;
        //cmdPack.u32value = value;
        cmdPack.pvalue = (void*)&cmdPack.u32value;
        cmdPack.opIdx = opIdx;
        cmdPack.readback = true;

        cmdControl = "COTF";
        void *param[] = {(void*)&cmdPack};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }

    /* We just read the current value of the parameter from the parameter library.
     * Those values are updated whenever anything could cause them to change */
    status = (asynStatus) getUIntDigitalParam(addr, function, value, mask);
    /* Set the timestamp */
    pasynUser->timestamp = timeStamp;
    getParamAlarmStatus(addr, function, &pasynUser->alarmStatus);
    getParamAlarmSeverity(addr, function, &pasynUser->alarmSeverity);
    if(status) {
        epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize, "%s:%s: status=%d, function=%d, name=%s, value=%u mask=%u", driverName, functionName, status, function, paramName, *value, mask);
    }
    else {
        asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s:%s: function=%d, name=%s, value=%u, mask=%u\n", driverName, functionName, function, paramName, *value, mask);
    }

    return status;
}

asynStatus asynServer::writeUInt32Digital(asynUser *pasynUser, epicsUInt32 value, epicsUInt32 mask) {
    int function;
    const char *paramName;
    int addr;
    asynStatus status = asynSuccess;
    const char* functionName = "writeUInt32Digital";

    int opIdx = 2; // write
    int res;

    status = parseAsynUser(pasynUser, &function, &addr, &paramName);
    if(status!=asynSuccess) {
        return status;
    }

    if(pConfig->checkOTF(addr, paramName, opIdx)) {
        cmdPack.cmd = "COTF";
        cmdPack.devIdx = addr;
        cmdPack.paramIdx = function;
        cmdPack.paramName = paramName;
        cmdPack.u32value = value;
        cmdPack.pvalue = (void*)&cmdPack.u32value;
        cmdPack.opIdx = opIdx;
        // the read-back parameter must not pipe up with itself, the 2nd IO pack must wait until previous readback finish
        if(pConfig->checkRB(addr, paramName)) {
            cmdPack.readback = true;
            //if((*rbAction)[devIdx][function]==1) {
            //    pConfig->recieveRBMessage(devIdx, function);
            //}
            //(*rbAction)[devIdx][function]++;
        }
        // send the cmdPack last in case of IO pack finsh earlier then readback waiting
        cmdControl = "COTF";
        void *param[] = {(void*)&cmdPack};
        pConfig->setParamString(P_CONTROL_NAME, cmdControl.c_str());
        res = doAction(cmdControl, NULL, param);
        pConfig->setParamInt32(P_STATE_NAME, state);
        if(ROSDEBUG) cout << "controlTask doAction return " << res << ", state is " << (*stateMap)[state] << endl;
    }
    else {
        /* Set the parameter in the parameter library. */
        status = (asynStatus) setUIntDigitalParam(addr, function, value, mask);
        if(ROSDEBUG) cout << "asynServer writeUInt32: paramIdx " << function << ", value " << value << endl;
        /* Do callbacks so higher layers see any changes */
        status = (asynStatus)callParamCallbacks(addr, addr);

        if(status) {
            epicsSnprintf(pasynUser->errorMessage, pasynUser->errorMessageSize, "%s:%s: status=%d, function=%d, name=%s, value=%u, mask=%u", driverName, functionName, status, function, paramName, value, mask);
        }
        else {
            asynPrint(pasynUser, ASYN_TRACEIO_DRIVER, "%s:%s: function=%d, name=%s, value=%d, mask=%u\n", driverName, functionName, function, paramName, value, mask);
        }
    }

    return status;
}

int asynServer::doAction(const string &cmd, void *ret, void* param[]) {
    std::unique_lock<std::mutex> lock(actMutex);
    if(cmd=="COTF") {
        // check state authority
        if(!checkState()) {
            return -1;
        }
    }
    state = pDev->doAction(smBase::command((*cmdMap)[cmd]), ret, param);

    //readback will sendRBMessage on its readback thread
    //if(cmd=="COTF" && pConfig->checkReadBack(addr, paramName)) {
    //    pConfig->sendRBMessage(addr, function, paramName);
    //    callParamCallbacks(0, 0);
    //}

    return 0;
}

void asynServer::aliveTask() {
    alive = 0;
    while(runCtrl) {
        usleep(ALIVEINTERVAL);
        alive++;
        pConfig->setParamInt64("DEVICE_ALIVE", alive);
    }
}
