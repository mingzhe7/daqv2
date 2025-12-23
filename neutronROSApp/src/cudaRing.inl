/**
 *  Filename: neutronROSApp/src/cudaRing.inl
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#ifndef cudaRing_inl
#define cudaRing_inl 1

#include "cudaRing.hpp"
#include <cuda_runtime.h>
#include <stdint.h>

template<typename T> cudaRing<T>::cudaRing() {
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

template<typename T> cudaRing<T>::~cudaRing() {
    if(vaild == true)
        release();
}

template<typename T> bool cudaRing<T>::isVaild() {
    std::unique_lock<std::mutex> lock(ringMutex);
    return vaild;
}

template<typename T> int cudaRing<T>::init(const unsigned int& rSize, uint64_t& bSize, uint64_t&& aSize, uint64_t& mSize) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == true) {
        return -1;
    }

    if(rSize<=1 || bSize<1 || aSize<1 || mSize<1) {
        return -1;
    }

    cudaMallocManaged(&pData, rSize*sizeof(void*));
    cudaMallocManaged(&pAux, rSize*sizeof(int*));
    cudaMallocManaged(&pMark, rSize*sizeof(int*));
    if(pData==NULL || pAux==NULL || pMark==NULL) {
        return -1;
    }
    ringSize = rSize;

    barLength = bSize*sizeof(T);
    auxLength = aSize*sizeof(int);
    markLength = mSize*sizeof(int);
    barPitch = ((barLength>>8)+2)<<8; // pitch by 256 +2 for add align
    auxPitch = ((auxLength>>8)+2)<<8;
    markPitch = ((markLength>>8)+2)<<8;
    cudaMallocManaged(pData, rSize*barPitch);
    cudaMallocManaged(pAux, rSize*auxPitch);
    cudaMallocManaged(pMark, rSize*markPitch);
    if(pData[0]==NULL || pAux[0]==NULL || pMark[0]==NULL) {
        return -1;
    }
   // std::cout<<"barPitch: "<<barPitch<<std::endl;
    printf("barPitch: %u\n", barPitch);
    pData[0] = (void*)(((uintptr_t)pData[0]+255)&(~255)); 
    //std::cout<<"pData[0] address: "<<pData[0]<<std::endl;
    printf("pData[0] address: %p\n", pData[0]);
    pAux[0] = (int*)(((uintptr_t)pAux[0]+255)&(~255));
    pMark[0] = (int*)(((uintptr_t)pMark[0]+255)&(~255));// align to 256
    for(int i=1; i<rSize; i++) {
        pData[i] = (void*)(((uintptr_t)(pData[0])) + barPitch*i);
       // std::cout<<"pData["<<i<<"] address: "<<pData[i]<<std::endl;
        printf("pData[%d] address: %p\n", i, pData[i]);
        pAux[i] = (int*)(((uintptr_t)(pAux[0])) + auxPitch*i);
        pMark[i] = (int*)(((uintptr_t)(pMark[0])) + markPitch*i);
    }
    barSize = bSize;
    auxSize = aSize;
    markSize = mSize;

	pStart = pData;
    pEnd = pData + rSize;
    pWrite = pStart;
    pRead = NULL;

    usedSize = 0;
    vaild = true;
    return 0;
}

template<typename T> int cudaRing<T>::release() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    if(usedSize != 0) {
        pWrite = pStart;
        pRead = NULL;
        usedSize = 0;
    }

    cudaFree(pData[0]);
    cudaFree(pAux[0]);
    cudaFree(pMark[0]);
    barSize=barLength=barPitch=0;
    auxSize=auxLength=auxPitch=0;
    markSize=markLength=markPitch=0;

    cudaFree(pData);
    cudaFree(pAux);
    cudaFree(pMark);
    pWrite = NULL;
    pStart = NULL;
    pEnd = NULL;
    ringSize = 0;

    vaild = false;
    return 0;
}

template<typename T> int cudaRing<T>::clear() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    //pWrite = pStart; // pWrite stay on its place
    pRead = NULL;
    usedSize = 0;
    return 0;
}

template<typename T> unsigned int cudaRing<T>::getRingSize() {
    //std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
		return 0;
    }

    return ringSize;
}

template<typename T> unsigned int cudaRing<T>::getUsedSize() {
    std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
		return 0;
    }

    return usedSize;
}

template<typename T> unsigned int cudaRing<T>::getBarLength() {
    //std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return 0;
    }

    return barLength;
}

template<typename T> unsigned int cudaRing<T>::getBarSize() {
    //std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return 0;
    }

    return barSize;
}

template<typename T> void** cudaRing<T>::getReadBar(const unsigned int& bias) {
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

template<typename T> void** cudaRing<T>::getWriteBar() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return NULL;
    }

    return pWrite;
}

// when reading fails and return 0 size, do not call afterRead
template<typename T> int cudaRing<T>::afterRead() {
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
template<typename T> int cudaRing<T>::afterWrite() {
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

template<typename T> unsigned int cudaRing<T>::popRead(const unsigned int& popSize) {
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

template<typename T> int* cudaRing<T>::getAux(void** p0) {
	//std::unique_lock<std::mutex> lock(ringMutex);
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

template<typename T> unsigned int cudaRing<T>::getAuxLength() {
	//std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return 0;
    }

    return auxLength;
}

template<typename T> unsigned int cudaRing<T>::getAuxSize() {
	//std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return 0;
    }

    return auxSize;
}

template<typename T> int* cudaRing<T>::getMark(void** p0) {
	//std::unique_lock<std::mutex> lock(ringMutex);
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

template<typename T> unsigned int cudaRing<T>::getMarkLength() {
	//std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return 0;
    }

    return markLength;
}

template<typename T> unsigned int cudaRing<T>::getMarkSize() {
	//std::unique_lock<std::mutex> lock(ringMutex);
	if(vaild == false) {
        return 0;
    }

    return markSize;
}

template<typename T> void cudaRing<T>::wait() {
    ringSem.wait();
}

template<typename T> void cudaRing<T>::wait(const int& us) {
    ringSem.wait(us);
}

template<typename T> void cudaRing<T>::signal() {
    ringSem.signal();
}

#endif
