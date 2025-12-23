#include <iostream>

#include "rbcpConfigBase.h"

using namespace std;

rbcpConfigBase::rbcpConfigBase() {
    pConfig = config::configManager::getInstance();
    dummy = 0;
}

rbcpConfigBase::~rbcpConfigBase() {
}

int rbcpConfigBase::init() {
    return 0;
}

int rbcpConfigBase::release() {
    return 0;
}

int rbcpConfigBase::configure() {
    return 0;
}

int rbcpConfigBase::exit() {
    return 0;
}

int rbcpConfigBase::start() {
    return 0;
}

int rbcpConfigBase::stop() {
    return 0;
}

int rbcpConfigBase::cotf(void* ret, const int& devIdx, const int& paramIdx, const std::string& paramName, const int& opIdx, const bool& readback, void* pvalue) {
    if(devIdx==0 && paramName=="DEVICE_DUMMY" && opIdx==1) {
        dummy++;
        //*(int*)pvalue = tmpDummy;
        pConfig->setParamInt32(0, paramName, dummy);
    }
    if(devIdx==0 && paramName=="DEVICE_DUMMY" && opIdx==2) {
        pConfig->setParamInt32(0, paramName, *(int*)pvalue, 0);
        dummy = *(int*)pvalue;
    }

    return 0;
}
