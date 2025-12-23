/**
 *  Filename: neutronROSApp/src/cudaRing1D.h
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#ifndef cudaRingPD_h
#define cudaRingPD_h 1

#include "cudaRing.hpp"
#include "ParsedData.h"
extern template class cudaRing<ParsedData>;
typedef cudaRing<ParsedData> cudaRingPD;

#define CUDARingPD_RINGSIZE 200

#ifdef __cplusplus
extern "C" {
#endif
    cudaRingPD* createCUDARingPD(const unsigned int& rSize=CUDARingPD_RINGSIZE, const unsigned int& bSize=1, const unsigned int& aSize=1, const unsigned int& mSize=1);
#ifdef __cplusplus
}
#endif

#endif
