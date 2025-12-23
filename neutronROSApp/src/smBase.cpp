#include "smBase.h"

using std::string;

smBase::smBase(const string& n) {
    name = n;
    
    for(int i=0; i<CMD_AMOUNT; i++) {
        for(int j=0; j<STATE_AMOUNT; j++) {
            actions[i][j] = &smBase::anyIMPO;
        }
    }

    /*ensure that EXIT is the last command before doing so*/
    for(int j=1; j<(STATE_AMOUNT-1); j++) {
        actions[CMID_RESET][j] = &smBase::reset;
    }

    for(int j=0; j<(STATE_AMOUNT-1); j++) {
        actions[CMID_EXCEPT][j] = &smBase::except;
    }

    actions[CMID_INIT][STID_WAITING] = &smBase::init;
    actions[CMID_CONF][STID_INITIALIZED] = &smBase::configure;
    actions[CMID_CONF][STID_READY] = &smBase::configure;
    actions[CMID_CONF][STID_RUNNING] = &smBase::configure;
    actions[CMID_START][STID_READY] = &smBase::start;
    actions[CMID_STOP][STID_RUNNING] = &smBase::stop;
    actions[CMID_EXIT][STID_READY] = &smBase::exit;
    actions[CMID_RELEASE][STID_INITIALIZED] = &smBase::release;
    actions[CMID_ACK][STID_ERROR] = &smBase::ackError;

    actions[CMID_COTF][STID_INITIALIZED] = &smBase::cotf;
    actions[CMID_COTF][STID_READY] = &smBase::cotf;
    actions[CMID_COTF][STID_RUNNING] = &smBase::cotf;

    stId = STID_WAITING;
}

smBase::~smBase() {
}

int smBase::doAction(command cmId, void* ret, void* param[]) {
    int res = (this->*actions[cmId][stId])(ret, param);
    return res;
}
