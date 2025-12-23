/**
 * Filename: neutronROSApp/src/cudaRing.hpp
 * Desc: A thread-safe, stream-aware ring buffer for CUDA unified memory.
 * Author: Haiyun Teng, haiyun.teng@gmail.com
 * Company: CSNS
 */
#ifndef cudaRing_hpp
#define cudaRing_hpp 1

#include<mutex>
#include "semaphore.h"
#include <cuda_runtime.h>
#include <stdio.h>
#include <cstdint> // For uintptr_t and uint64_t
#include <unordered_map>
#include <vector>

// Helper function to get a descriptive string for cudaMemAttachFlags
inline const char* get_attach_mode_string(unsigned int mode) {
    switch (mode) {
        case cudaMemAttachGlobal:
            return "全局/共享 (Global)";
        case cudaMemAttachHost:
            return "主机关联 (Host)";
        case cudaMemAttachSingle:
            return "单流/独占 (Single)";
        default:
            return "未知";
    }
}


template<typename T> class cudaRing {
    public:
        cudaRing();
        virtual ~cudaRing();

    public:
        #define CUDARING_RINGSIZE 100
        struct BarStreamInfo {
        cudaStream_t stream;
        bool is_bound;
        int gpu_device_id;
        BarStreamInfo() : stream(nullptr), is_bound(false), gpu_device_id(0) {}
    };

        bool isVaild();
        // Changed bSize, aSize, mSize to const references to correctly accept default values
        virtual int init(const unsigned int& rSize=CUDARING_RINGSIZE, const uint64_t& bSize=1, const uint64_t& aSize=1, const uint64_t& mSize=1,unsigned int mode=cudaMemAttachGlobal);
        virtual int release();

        virtual int clear(); // must clear the element content first outside the class

        unsigned int getRingSize();
        unsigned int getUsedSize();

        // Changed return types to uint64_t
        uint64_t getBarLength(); // length in bytes
        uint64_t getBarSize();   // size in elements of type T

        // Should not expose the ptr to user, it may probably cause memory problem
        void** getReadBar(const unsigned int& bias);
        void** getWriteBar(const unsigned int& bias = 0);
        int afterRead();
        int afterWrite();
        unsigned int popRead(const unsigned int& popSize);

        int* getAux(void** p0);
        // Changed return types to uint64_t
        uint64_t getAuxLength();
        uint64_t getAuxSize();
        int* getMark(void** p0);
        // Changed return types to uint64_t
        uint64_t getMarkLength();
        uint64_t getMarkSize();

        void wait();
        void wait(const int& us);
        void signal();
        

        int attachBarToStream(void** bar_ptr, cudaStream_t stream, unsigned int mode = cudaMemAttachSingle);


        int attachBarToHost(void** bar_ptr, cudaStream_t stream);


        int detachBarFromStream(void** bar_ptr);


        cudaStream_t getBarBoundStream(void** bar_ptr);

    private:

        int **pAux, **pMark; // Aux for data indication, Mark for single-write-multi-read
        void **pData, **pStart, **pEnd, **pWrite, **pRead;
        bool vaild;
        // Corrected syntax error here
        unsigned int ringSize, usedSize;
        uint64_t  barSize, auxSize, markSize, barLength, auxLength, markLength, barPitch, auxPitch, markPitch;
        std::mutex ringMutex;
        sem::semaphore ringSem;
        std::vector<BarStreamInfo> bar_stream_info;  // Stream binding info for each bar
        std::unordered_map<void**, cudaStream_t> active_bindings;  // Tracking for active bindings
};

template<typename T>
int cudaRing<T>::attachBarToStream(void** bar_ptr, cudaStream_t stream, unsigned int mode) {
    std::unique_lock<std::mutex> lock(ringMutex);

    if (!vaild || !bar_ptr) {
        return -1;
    }

    // Calculate bar index
    ptrdiff_t bar_index = bar_ptr - pStart;
    if (bar_index < 0 || bar_index >= (ptrdiff_t)ringSize) {
        return -1;
    }

    // Attach main data
    cudaError_t err = cudaStreamAttachMemAsync(stream, pData[bar_index], barPitch, mode);
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to attach bar data to stream: %s\n", cudaGetErrorString(err));
        return -1;
    }

    // Attach auxiliary data
    err = cudaStreamAttachMemAsync(stream, pAux[bar_index], auxPitch, mode);
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to attach bar aux data to stream: %s\n", cudaGetErrorString(err));
        return -1;
    }

    // Attach mark data
    err = cudaStreamAttachMemAsync(stream, pMark[bar_index], markPitch, mode);
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to attach bar mark data to stream: %s\n", cudaGetErrorString(err));
        return -1;
    }

    // Update binding information
    this->bar_stream_info[bar_index].stream = stream;
    this->bar_stream_info[bar_index].is_bound = true;
    this->active_bindings[bar_ptr] = stream;

    printf("Bar[%td] has been attached to stream %p with mode: %s\n", bar_index, (void*)stream,
           get_attach_mode_string(mode));
    return 0;
}

template<typename T>
int cudaRing<T>::attachBarToHost(void** bar_ptr, cudaStream_t stream) {
    // This is a convenience function that calls attachBarToStream with the cudaMemAttachHost flag.
    return attachBarToStream(bar_ptr, stream, cudaMemAttachHost);
}


template<typename T>
int cudaRing<T>::detachBarFromStream(void** bar_ptr) {
    std::unique_lock<std::mutex> lock(ringMutex);

    if (!vaild || !bar_ptr) {
        return -1;
    }

    ptrdiff_t bar_index = bar_ptr - pStart;
    if (bar_index < 0 || bar_index >= (ptrdiff_t)ringSize) {
        return -1;
    }

    if (!this->bar_stream_info[bar_index].is_bound) {
        return 0;  // Already in a detached state
    }

    cudaStream_t stream = this->bar_stream_info[bar_index].stream;

    // Detach by reverting to Global mode (accessible by CPU)
    cudaStreamAttachMemAsync(stream, pData[bar_index], barPitch, cudaMemAttachGlobal);
    cudaStreamAttachMemAsync(stream, pAux[bar_index], auxPitch, cudaMemAttachGlobal);
    cudaStreamAttachMemAsync(stream, pMark[bar_index], markPitch, cudaMemAttachGlobal);

    // Clear binding information
    this->bar_stream_info[bar_index].is_bound = false;
    this->bar_stream_info[bar_index].stream = nullptr;
    this->active_bindings.erase(bar_ptr);

    printf("Bar[%td] has been detached from stream %p\n", bar_index, (void*)stream);
    return 0;
}

template<typename T>
cudaStream_t cudaRing<T>::getBarBoundStream(void** bar_ptr) {
    std::unique_lock<std::mutex> lock(ringMutex);

    auto it = this->active_bindings.find(bar_ptr);
    return (it != this->active_bindings.end()) ? it->second : nullptr;
}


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
    // Initialize other uint64_t members
    barSize = 0;
    auxSize = 0;
    markSize = 0;
    barPitch = 0;
    auxPitch = 0;
    markPitch = 0;
}

template<typename T> cudaRing<T>::~cudaRing() {
    if(vaild == true)
        release();
}

template<typename T> bool cudaRing<T>::isVaild() {
    std::unique_lock<std::mutex> lock(ringMutex);
    return vaild;
}

template<typename T> int cudaRing<T>::init(const unsigned int& rSize, const uint64_t& bSize, const uint64_t&aSize, const uint64_t& mSize,unsigned int mode) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == true) {
        return -1;
    }

    if(rSize<=1 || bSize<1 || aSize<1 || mSize<1) {
        return -1;
    }

    cudaMallocManaged(&pData, rSize*sizeof(void*),mode);
    cudaMallocManaged(&pAux, rSize*sizeof(int*),mode);
    cudaMallocManaged(&pMark, rSize*sizeof(int*),mode);


    if(pData==NULL || pAux==NULL || pMark==NULL) {
        // Clean up partially allocated memory before returning
        if(pData) cudaFree(pData);
        if(pAux) cudaFree(pAux);
        if(pMark) cudaFree(pMark);
        return -1;
    }
    ringSize = rSize;
    this->bar_stream_info.resize(ringSize);


    barLength = bSize*sizeof(T);
    auxLength = aSize*sizeof(int);
    markLength = mSize*sizeof(int);
    barPitch = ((barLength>>8)+2)<<8; // pitch by 256 +2 for add align
    auxPitch = ((auxLength>>8)+2)<<8;
    markPitch = ((markLength>>8)+2)<<8;

    for (unsigned int i = 0; i < rSize; ++i) {
        cudaMallocManaged(&pData[i], barPitch,mode);
        cudaMallocManaged(&pAux[i], auxPitch,mode);
        cudaMallocManaged(&pMark[i], markPitch,mode);
        if(pData[i] == NULL || pAux[i] == NULL || pMark[i] == NULL) {
             // Clean up everything allocated so far if one allocation fails
             release();
             return -1;
        }
        printf("pData[%u] address: %p\n", i, pData[i]);
    }

    printf("barPitch: %lu\n", (unsigned long)barPitch);
    printf("bsize  : %lu\n", (unsigned long)barPitch);
    printf("【关键】pData 数组本身的地址: %p (存储在 %p ~ %p)\n",
           (void*)pData, (void*)&pData[0], (void*)&pData[rSize-1]);

    barSize = bSize;
    auxSize = aSize;
    markSize = mSize;

    pStart = pData;
    pEnd = pData + rSize;
    pWrite = pStart;
    pRead = NULL;

    usedSize = 0;
    cudaError_t err = cudaDeviceSynchronize();
    if (err != cudaSuccess) {
        fprintf(stderr, "CUDA Sync failed after ring init: %s\n", cudaGetErrorString(err));
        release();
        return -1;
    }
    vaild = true;
    return 0;
}

template<typename T> int cudaRing<T>::release() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    vaild = false; // Prevent re-entry

    // Free the memory for each bar
    if (pData) {
        for(unsigned int i=0; i<ringSize; ++i) {
            if (pData[i]) cudaFree(pData[i]);
        }
    }
    if (pAux) {
        for(unsigned int i=0; i<ringSize; ++i) {
            if (pAux[i]) cudaFree(pAux[i]);
        }
    }
    if (pMark) {
        for(unsigned int i=0; i<ringSize; ++i) {
            if (pMark[i]) cudaFree(pMark[i]);
        }
    }

    // Free the pointer arrays themselves
    cudaFree(pData);
    cudaFree(pAux);
    cudaFree(pMark);
    
    // Reset all members to their initial state
    pData = NULL; pAux = NULL; pMark = NULL;
    pStart = NULL; pEnd = NULL; pWrite = NULL; pRead = NULL;

    barSize=barLength=barPitch=0;
    auxSize=auxLength=auxPitch=0;
    markSize=markLength=markPitch=0;
    ringSize = 0;
    usedSize = 0;
    
    return 0;
}

template<typename T> int cudaRing<T>::clear() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1;
    }

    pRead = NULL;
    usedSize = 0;
    return 0;
}

template<typename T> unsigned int cudaRing<T>::getRingSize() {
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

template<typename T> uint64_t cudaRing<T>::getBarLength() {
    if(vaild == false) {
        return 0;
    }
    return barLength;
}

template<typename T> uint64_t cudaRing<T>::getBarSize() {
    if(vaild == false) {
        return 0;
    }
    return barSize;
}

template<typename T> void** cudaRing<T>::getReadBar(const unsigned int& bias) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false || pRead==NULL || usedSize<=bias) {
        return NULL;
    }

    // Calculate the target read pointer
    void** target_pRead = pRead + bias;
    if (target_pRead < pEnd) {
         // Check if it wraps around pWrite
        if(pWrite > pRead && target_pRead >= pWrite) return NULL;
        return target_pRead;
    } else {
        // Handle wrap-around case
        target_pRead = pStart + (target_pRead - pEnd);
        if(target_pRead >= pWrite) return NULL;
        return target_pRead;
    }
}

template<typename T>
void** cudaRing<T>::getWriteBar(const unsigned int& bias) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return NULL;
    }

    // The total number of "in-flight" bars (written but not confirmed read, plus requested for writing)
    // must not exceed the total ring size.
    if (usedSize + bias >= ringSize) {
        return NULL;
    }

    // pWrite points to the next available slot.
    void** target_pWrite = pWrite + bias;

    if (target_pWrite < pEnd) {
        return target_pWrite;
    }
    else {
        // Handle wrap-around
        return pStart + (target_pWrite - pEnd);
    }
}

template<typename T> int cudaRing<T>::afterRead() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false || pRead==NULL) {
        return -1;
    }

    if (pWrite == NULL) { // This means the buffer was full
        pWrite = pRead; // Free up the slot pRead just finished with
    }

    pRead++;
    if(pRead == pEnd) {
        pRead = pStart;
    }
    
    usedSize--;

    if(pRead == pWrite) { // Buffer is now empty
        pRead = NULL;
    }
    return 0;
}

template<typename T> int cudaRing<T>::afterWrite() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) {
        return -1; // Cannot write to an invalid ring
    }

    if (pRead == NULL) { // This means the buffer was empty
        pRead = pWrite;
    }

    pWrite++;
    if(pWrite == pEnd) {
        pWrite = pStart;
    }

    usedSize++;

    if(pWrite == pRead) { // Buffer is now full
        // pWrite is left pointing to the next logical slot,
        // but getWriteBar will now return NULL until a read happens.
    }
    return 0;
}

template<typename T> unsigned int cudaRing<T>::popRead(const unsigned int& popSize) {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false || pRead == NULL || popSize == 0) {
        return 0;
    }

    unsigned int actualPopSize = (usedSize < popSize) ? usedSize : popSize;

    if (pWrite == NULL) { // Buffer was full
       pWrite = pRead; // Now we can start writing again from the first popped slot
    }

    ptrdiff_t remaining_in_chunk = pEnd - pRead;
    if (actualPopSize < (unsigned int)remaining_in_chunk) {
        pRead += actualPopSize;
    } else {
        pRead = pStart + (actualPopSize - remaining_in_chunk);
    }

    usedSize -= actualPopSize;

    if (pRead == pWrite) { // Buffer is now empty
        pRead = NULL;
    }

    return actualPopSize;
}

template<typename T> int* cudaRing<T>::getAux(void** p0) {
    if(vaild == false || p0 == NULL) {
        return NULL;
    }
    ptrdiff_t offset = p0 - pStart;
    if(offset >= 0 && offset < (ptrdiff_t)ringSize) {
        return pAux[offset];
    }
    return NULL;
}

template<typename T> uint64_t cudaRing<T>::getAuxLength() {
    return vaild ? auxLength : 0;
}

template<typename T> uint64_t cudaRing<T>::getAuxSize() {
    return vaild ? auxSize : 0;
}

template<typename T> int* cudaRing<T>::getMark(void** p0) {
    if(vaild == false || p0 == NULL) {
        return NULL;
    }
    ptrdiff_t offset = p0 - pStart;
    if(offset >= 0 && offset < (ptrdiff_t)ringSize) {
        return pMark[offset];
    }
    return NULL;
}

template<typename T> uint64_t cudaRing<T>::getMarkLength() {
    return vaild ? markLength : 0;
}

template<typename T> uint64_t cudaRing<T>::getMarkSize() {
    return vaild ? markSize : 0;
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
