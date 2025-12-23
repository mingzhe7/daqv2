/**
 *  Filename: neutronROSApp/src/cudaRing1D.h
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#ifndef cudaRing1D_h
#define cudaRing1D_h 1

#include "cudaRing.hpp"


extern template class cudaRing<char>;
typedef cudaRing<char> cudaRing1D;

#define CUDARing1D_RINGSIZE 200

#ifdef __cplusplus
extern "C" {
#endif
    cudaRing1D* createCUDARing1D(const unsigned int& rSize=CUDARing1D_RINGSIZE, const unsigned int& bSize=1, const unsigned int& aSize=1, const unsigned int& mSize=1);
#ifdef __cplusplus
}
#endif

#endif
