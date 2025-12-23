#include <iostream>

#include "ringPointer.h"

using namespace std;

ringPointer::ringPointer() {
    vaild = false;
	pData = NULL;
	pStart = NULL;
    pEnd = NULL;
    pWrite = NULL;
    pRead = NULL;
	ringSize = 0;
	usedSize = 0;
    barLength = 0;
    auxLength = 0;
    markLength = 0;
}

ringPointer::~ringPointer() {
    if(vaild == true)
        release();
}

bool ringPointer::isVaild() {
    std::unique_lock<std::mutex> lock(ringMutex);
    return vaild;
}

int ringPointer::init(const unsigned int& size) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == true) {
        return -1;
    }

    if(size <= 0) {
        return -1;
    }

    pData = new void* [size];
    pAux = new int* [size];
    pMark = new int* [size];
    if(pData==NULL || pAux==NULL || pMark==NULL) {
        return -1;
    }
    barLength = 0;
    auxLength = 0;
    markLength = 0;

    ringSize = size;
	pStart = pData;
    pEnd = pData + size;
    pWrite = pStart;
    pRead = NULL;

    usedSize = 0;
    vaild = true;
    return 0;
}

int ringPointer::release() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    if(usedSize != 0) {
        pWrite = pStart;
        pRead = NULL;
        usedSize = 0;
    }

    auxLength = 0;
    markLength = 0;
    delete [] pAux;
    delete [] pMark;
    barLength = 0;
    pWrite = NULL;
    delete [] pData;
    pStart = NULL;
    pEnd = NULL;
    ringSize = 0;
    vaild = false;
    return 0;
}

int ringPointer::setPointer(void** pArray) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    for(int i=0; i<ringSize; i++) {
        if(pArray[i] == NULL) {
            return -1;
        }
        pData[i] = pArray[i];
        //cout << "idx " << i << ", ptr " << hex << *(pData+i) << ", check " << pData[i] << dec << endl;
    }
    return 0;
}

int ringPointer::clear() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    pWrite = pStart;
    pRead = NULL;
    usedSize = 0;
    return 0;
}

int ringPointer::setBarLength(const unsigned int& length) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    barLength = length;
    return 0;
}

unsigned int ringPointer::getBarLength() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return 0;
    }

    return barLength;
}

unsigned int ringPointer::getRingSize() {
    std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
		return 0;
    }
   
	return ringSize;
}

unsigned int ringPointer::getUsedSize() {
    std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
		return 0;
    }

    return usedSize;
}

void** ringPointer::getReadPointer(const unsigned int& bias) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return NULL;
    }

    if(pRead==NULL || usedSize<=bias) {
        return NULL;
    }

    if(pWrite!=NULL && pRead<pWrite) {
        if((pRead+bias)<pWrite) {
            return pRead+bias;
        }
    }
    else { 
        if((pRead+bias)<pEnd) {
            return pRead+bias;
        }
        else {
            // usedSize>bias implies the result is always available
            return pStart+(bias-(pEnd-pRead));
        }
    }
    // this could not happen
    return NULL;
}

void** ringPointer::getWritePointer() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return NULL;
    }

    return pWrite;
}

// when reading fails and return 0 size, do not call afterRead
int ringPointer::afterRead() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    if(pRead==NULL) {
        return -1;
    }

    //cout << "afterRead1, r idx " << pRead-pStart << ", value " << hex << *pRead << dec << endl;
    //cout << "afterRead1, w idx " << pWrite-pStart << ", value " << hex << (pWrite==NULL ? 0 : (*pWrite)) << dec << endl;
    //cout << "afterRead1, start " << hex << *pStart << ", end " << *pEnd << dec << endl;
    usedSize--;
    // check pWrite status
    if(pWrite == NULL) {
        pWrite = pRead;
    }

    // move forward pRead
    pRead++;
    if(pRead == pEnd) {
        pRead = pStart;
    }

    // check pRead status
    if(pRead == pWrite) {
        pRead = NULL;
    }

    //cout << "afterRead2, w idx " << pWrite-pStart << ", value " << hex << (pWrite==NULL ? 0 : (*pWrite)) << dec << endl;
    //cout << "afterRead2, r idx " << pRead-pStart << ", value " << hex << (pRead==NULL ? 0 : (*pRead)) << dec << endl;
    return 0;
}

// when writing fails and return 0, do not call afterWrite
int ringPointer::afterWrite() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    if(pWrite == NULL) {
        return -1;
    }

    //cout << "afterWrite1, w idx " << pWrite-pStart << ", value " << hex << *pWrite << dec << endl;
    //cout << "afterWrite1, r idx " << pRead-pStart << ", value " << hex << (pRead==NULL ? 0 : (*pRead)) << dec << endl;
    //cout << "afterWrite1, start " << hex << *pStart << ", end " << *pEnd << dec << endl;
    usedSize++;
    // check pWrite status
    if(pRead == NULL) {
        pRead = pWrite;
    }

    // move forward pWrite
    pWrite++;
    if(pWrite == pEnd) {
        pWrite = pStart;
    }

    // check pRead status
    if(pWrite == pRead) {
        pWrite = NULL;
    }

    //cout << "afterWrite2, w idx " << pWrite-pStart << ", value " << hex << (pWrite==NULL ? 0 : (*pWrite)) << dec << endl;
    //cout << "afterWrite2, r idx " << pRead-pStart << ", value " << hex << (pRead==NULL ? 0 : (*pRead)) << dec << endl;
    return 0;
}

unsigned int ringPointer::popRead(const unsigned int& popSize) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return 0;
    }

    if(pRead==NULL || popSize==0) {
        return 0;
    }

    unsigned int popSize2 = popSize;
    if(usedSize<popSize) {
        popSize2 = usedSize;
    }
    usedSize = usedSize - popSize2;

    // check pWrite status
    if(pWrite == NULL) {
        pWrite = pRead;
    }

    // move forward pRead
    if(pRead+popSize2 < pEnd) {
        pRead += popSize2;
    }
    else {
        pRead = pStart+(popSize2-(pEnd-pRead));
    }

    // check pRead status
    if(pRead == pWrite) {
        pRead = NULL;
    }

    return popSize2;
}

int ringPointer::setAux(int** pArray) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    for(int i=0; i<ringSize; i++) {
        if(pArray[i] == NULL) {
            return -1;
        }
        pAux[i] = pArray[i];
        //cout << "idx " << i << ", ptr " << hex << *(pAux+i) << ", check " << pAux[i] << dec << endl;
    }
    return 0;
}

int* ringPointer::getAux(void** p0) {
	std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return NULL;
    }

    if(p0 != NULL) {
        if((p0-pStart)>=0 && (p0-pStart)<(pEnd-pStart)) {
            return pAux[p0-pStart];
        }
    }
    return NULL;
}

int ringPointer::setAuxLength(const unsigned int& length) {
	std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return -1;
    }

    auxLength = length;
    return 0;
}

unsigned int ringPointer::getAuxLength() {
	std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return 0;
    }

    return auxLength;
}

int ringPointer::setMark(int** pArray) {
	std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return -1;
    }

    for(int i=0; i<ringSize; i++) {
        if(pArray[i] == NULL) {
            return -1;
        }
        pMark[i] = pArray[i];
        //cout << "idx " << i << ", ptr " << hex << *(pMark+i) << ", check " << pMark[i] << dec << endl;
    }
    return 0;
}

int* ringPointer::getMark(void** p0) {
	std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return NULL;
    }

    if(p0 != NULL) {
        if((p0-pStart)>=0 && (p0-pStart)<(pEnd-pStart)) {
            return pMark[p0-pStart];
        }
    }
    return NULL;
}

int ringPointer::setMarkLength(const unsigned int& length) {
	std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return -1;
    }
    markLength = length;
    return 0;
}

unsigned int ringPointer::getMarkLength() {
	std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return 0;
    }

    return markLength;
}

void ringPointer::wait() {
    ringSem.wait();
}

void ringPointer::wait(const int& us) {
    ringSem.wait(us);
}

void ringPointer::signal() {
    ringSem.signal();
}
