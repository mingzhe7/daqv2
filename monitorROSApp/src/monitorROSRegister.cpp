/**
 *  Filename: monitorROSRegister.cpp
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#include "asynMonitor.h"
#include "rosMonitor.h"

#include <iocsh.h>
#include <epicsExport.h>


#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <epicsTypes.h>
#include <iocsh.h>
#include <errlog.h>
#include <epicsExport.h>
#include <thread> 
// 定义最大参数长度
#define MAX_PARAM_LENGTH 128
#define MAX_PARAMS 10

static asynServer *pDriver;
static rosDevice *pDev;

// 添加函数以供外部访问 pDev 指针
extern "C" rosDevice* getRosDeviceInstance() {
    return pDev;
}

// 解析参数函数
void parseParameter(const char *param, char *key, char *value) {
    char *equalSign = const_cast<char *>(strchr(param, '='));
    if (equalSign) {
        *equalSign = '\0';
        strcpy(key, param);
        strcpy(value, equalSign + 1);
    } else {
        strcpy(key, const_cast<char *>(param));
        value[0] = '\0';
    }
}

// init 命令
void init_IOC(const char *configFile) {
    printf("Initializing IOC\n");
    std::string confgF;
    confgF = configFile;
    void* confg = &confgF;
    void** confgF_void = &confg;
    pDev->doAction(smBase::CMID_INIT,NULL, confgF_void);
}

// conf 命令
void conf_IOC(const char *configSet) {
    std::string confgF;
    confgF = configSet;
    void* confg = &confgF;
    void** confgF_void = &confg;
     pDev->doAction(smBase::CMID_CONF, NULL, confgF_void);
    // 在这里添加配置逻辑
}
// 启动界面（已禁用）
static inline void launchGui_func() {
    // GUI 已屏蔽，不再启动
}
// start 命令
void start_IOC(const char *startIOC) {
    printf("Starting with startIOC: %s\n", startIOC);
    // 在这里添加绘图逻辑
    std::string confgF;
    confgF = startIOC;
    void* confg = &confgF;
    void** confgF_void = &confg;
     pDev->doAction(smBase::CMID_START, NULL, confgF_void);
}

// stop 命令
void stop_IOC() {
    printf("Stopping the IOC\n");
    // 在这里添加停止逻辑
}

// exit 命令
void exit_IOC() {
    printf("Exiting the IOC\n");
    // 在这里添加退出逻辑
}

// 包装函数，用于适配 iocshCallFunc
static void initCallFunc(const iocshArgBuf *args) {
    init_IOC(args[0].sval);
}
static void guiCallFunc(const iocshArgBuf *args){
    launchGui_func();
}

static void confCallFunc(const iocshArgBuf *args) {
    conf_IOC(args[0].sval);
}


static void startCallFunc(const iocshArgBuf *args) {
    start_IOC(args[0].sval);
}

static void stopCallFunc(const iocshArgBuf *args) {
    stop_IOC();
}

static void exitCallFunc(const iocshArgBuf *args) {
    exit_IOC();
}

static int registerCommands() {
    // GUI 命令已屏蔽
	// 注册 init 命令
    static const iocshArg initArg0 = { "files", iocshArgString };
	static const iocshArg * const initArgs[] = {&initArg0};
	static const iocshFuncDef initFunc = { "init", 1, initArgs };
	iocshRegister(&initFunc, initCallFunc);

	// 注册 conf 命令
	static const iocshArg confArg0 = { "configSet", iocshArgString };
	static const iocshArg * const confArgs[] = {&confArg0};
	static const iocshFuncDef confFunc = { "conf", 1, confArgs };
	iocshRegister(&confFunc, confCallFunc);

	// 注册 start 命令
	static const iocshArg startArg0 = { "startIOC", iocshArgString };
	static const iocshArg * const startArgs[] = {&startArg0};
	static const iocshFuncDef startFunc = { "start", 1, startArgs };
	iocshRegister(&startFunc, startCallFunc);

	// 注册 stop 命令
	static const iocshFuncDef stopFunc = { "stop", 0, NULL };
	iocshRegister(&stopFunc, stopCallFunc);

	// 注册 exit 命令
	static const iocshFuncDef exitFunc = { "exit", 0, NULL };
	iocshRegister(&exitFunc, exitCallFunc);

    printf("register command done.\n");
	return 0;
}

static int done = registerCommands();

/** EPICS iocsh callable function to call constructor for the asynServer class.
 * \param[in] portName The name of the asyn port driver to be created.
 * \param[in] maxPoints The maximum  number of devices*/
int monitorROSConfigure(const char *portName, const int maxPoints, const char *cf) {
    // GUI 已屏蔽，不再自动启动
    pDriver = new asynMonitor(portName);
    printf("asynServer OK.\n");
    pDev = new rosMonitor(cf);
    printf("rosMonitor OK.\n");
    pDriver->init(pDev);
    printf("init OK.\n");
    // GUI 命令处理线程已屏蔽
    return(asynSuccess);
}

/* EPICS iocsh shell commands */
static const iocshArg initArg0 = {"monitorROSDriver", iocshArgString};
static const iocshArg initArg1 = {"1", iocshArgInt};
static const iocshArg initArg2 = {"config.json", iocshArgString};


static const iocshArg * const initArgs[] = {&initArg0, &initArg1, &initArg2};
static const iocshFuncDef RosFuncDef = {"monitorROSConfigure", 3, initArgs};
static void RosCallFunc(const iocshArgBuf *args) {
    monitorROSConfigure(args[0].sval, args[1].ival, args[2].sval);
}

void monitorROSRegister() {
    iocshRegister(&RosFuncDef, RosCallFunc);
}

extern "C" {
    epicsExportRegistrar(monitorROSRegister);
    //epicsExportRegistrar(registerCommands);
}


