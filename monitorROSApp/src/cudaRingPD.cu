/**
 *  Filename: neutronROSApp/src/cudaRing.cpp
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#include "cudaRingPD.h"

template class cudaRing<ParsedData>;

cudaRingPD* createCUDARingPD(const unsigned int& rSize, const unsigned int& bSize, const unsigned int& aSize, const unsigned int& mSize) {
    cudaRingPD* pRing = new cudaRingPD;
    // 使用 cudaMemAttachHost 模式，确保 CPU 可以安全访问
    // 当 GPU 需要访问时，通过 attachBarToStream() 绑定到特定流
    int res = pRing->init(rSize, bSize, aSize, mSize, cudaMemAttachHost);
    if(res == 0) {
        return pRing;
    }
    else {
        return NULL;
    }
}
