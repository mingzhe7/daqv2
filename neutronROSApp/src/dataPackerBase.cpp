#include <iostream>

#include "dataPackerBase.h"

using namespace std;

dataPackerBase::dataPackerBase(std::vector<dataRing*> *pRS, cudaRing1D *pR1) {
    pRings = pRS;
    pPointer = pR1;
    t0 = NULL;
    runCtrl = false;

    pConfig = config::configManager::getInstance();
}

dataPackerBase::~dataPackerBase() {
}

int dataPackerBase::init() {
    return 0;
}

int dataPackerBase::release() {
    return 0;
}

int dataPackerBase::configure() {
    return 0;
}

int dataPackerBase::exit() {
    return 0;
}

int dataPackerBase::start() {
    runCtrl = true;
    t0 = new thread(&dataPackerBase::run, this);
    cout << "dataPackerBase start." << endl;
    return 0;
}

int dataPackerBase::stop() {
    runCtrl = false;
    if(t0 != NULL) {
        t0->join();
        delete t0;
        t0 = NULL;
    }
    cout << "dataPackerBase stop." << endl;
    return 0;
}

void dataPackerBase::run() {
}
