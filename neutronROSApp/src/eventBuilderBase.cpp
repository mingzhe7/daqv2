#include <iostream>

#include "eventBuilderBase.h"

using namespace std;

eventBuilderBase::eventBuilderBase(ringPointer *pR0, ringPointer *pR1, ringPointer *pR2) {
    pRing0 = pR0; // for eventStruct
    pRing1 = pR1; // for metaStruct
    pRing2 = pR2; // for pulseRawData
    t0 = NULL;
    runCtrl = false;

    pConfig = config::configManager::getInstance();
}

eventBuilderBase::~eventBuilderBase() {
}

int eventBuilderBase::init() {
    return 0;
}

int eventBuilderBase::release() {
    return 0;
}

int eventBuilderBase::configure() {

    return 0;
}

int eventBuilderBase::exit() {
    return 0;
}

int eventBuilderBase::start() {
    runCtrl = true;
    t0 = new thread(&eventBuilderBase::run, this);
    cout << "eventBuilderBase start." << endl;
    return 0;
}

int eventBuilderBase::stop() {
    runCtrl = false;
    if(t0 != NULL) {
        t0->join();
        delete t0;
        t0 = NULL;
    }
    cout << "eventBuilderBase stop." << endl;
    return 0;
}

void eventBuilderBase::run() {
}
