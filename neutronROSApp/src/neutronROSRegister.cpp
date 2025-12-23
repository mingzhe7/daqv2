/**
 *  Filename: neutronROSApp/src/neutronROSRegister.cpp
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <epicsTypes.h>
#include <iocsh.h>
#include <errlog.h>
#include <epicsExport.h>

// 定义最大参数长度
#define MAX_PARAM_LENGTH 128
#define MAX_PARAMS 10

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
void init_IOC() {
    printf("Initializing IOC\n");
}

// conf 命令
void conf_IOC(const char *configSet) {
    printf("Configuring with configSet: %s\n", configSet);
    // 在这里添加配置逻辑
}

// start 命令
void start_IOC(const char *drawplot) {
    printf("Starting with drawplot: %s\n", drawplot);
    // 在这里添加绘图逻辑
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
    init_IOC();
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
	// 注册 init 命令
	static const iocshFuncDef initFunc = { "init", 0, NULL };
	iocshRegister(&initFunc, initCallFunc);

	// 注册 conf 命令
	static const iocshArg confArg0 = { "configSet", iocshArgString };
	static const iocshArg * const confArgs[] = {&confArg0};
	static const iocshFuncDef confFunc = { "conf", 1, confArgs };
	iocshRegister(&confFunc, confCallFunc);

	// 注册 start 命令
	static const iocshArg startArg0 = { "drawplot", iocshArgString };
	static const iocshArg * const startArgs[] = {&startArg0};
	static const iocshFuncDef startFunc = { "start", 1, startArgs };
	iocshRegister(&startFunc, startCallFunc);

	// 注册 stop 命令
	static const iocshFuncDef stopFunc = { "stop", 0, NULL };
	iocshRegister(&stopFunc, stopCallFunc);

	// 注册 exit 命令
	static const iocshFuncDef exitFunc = { "exit", 0, NULL };
	iocshRegister(&exitFunc, exitCallFunc);

	return 0;
}

static int done = registerCommands();
