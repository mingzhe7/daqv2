#include "eventStruct.h"
#include <vector>
#include <string>
#include <iostream>
#include <cstring> // For std::memcmp
eventStruct::eventStruct() {
    pTOF = new std::vector<uint32_t>(MAXEVENTLENGTH);
    pPOS = new std::vector<uint32_t>(MAXEVENTLENGTH);
}

eventStruct::~eventStruct() {
    delete pTOF;
    delete pPOS;
}

int eventStruct::clear() {
    pTOF->clear();
    pPOS->clear();
    return 0;
}