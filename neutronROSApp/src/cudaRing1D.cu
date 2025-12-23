/**
 *  Filename: neutronROSApp/src/cudaRing.cpp
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#include "cudaRing1D.h"

template class cudaRing<char>;

cudaRing1D* createCUDARing1D(const unsigned int& rSize, const unsigned int& bSize, const unsigned int& aSize, const unsigned int& mSize) {
    cudaRing1D* pRing = new cudaRing1D;
    int res = pRing->init(rSize, bSize, aSize, mSize,cudaMemAttachHost);
    if(res == 0) {
        return pRing;
    }
    else {
        return NULL;
    }
}
