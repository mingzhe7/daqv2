/**
 *  Filename: asnyServer.c
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#include "asynMonitor.h"

#define P_TEMPERATURE_NAME	"DEVICE_TEMPERATURE"	/* asynOctet, o/w */

using namespace std;

asynMonitor::asynMonitor(const char *portName, const int& max) : asynServer(portName, max) {
}

asynMonitor::~asynMonitor() {
}
