#ifndef eventData_h
#define eventData_h 1
#include <stdint.h>

typedef struct eventRawdata {
    uint16_t event_x;
    uint16_t event_y;
    uint32_t event_t;
} eventRawdata;

typedef struct pulseRawData {
    uint32_t head0;
    uint32_t head1;
    uint32_t reserve66;
    uint32_t eventCount;
    uint64_t ID;
    eventRawdata *pEventRawData;
    uint32_t reserve;
    uint32_t byteCount;
    uint32_t end0;
    uint32_t end1; 
} pulseRawData;

class simDataGenerator {
    public:
        simDataGenerator();
        virtual ~simDataGenerator();
        unsigned int genRawData(void* p0, const unsigned int &size, const uint64_t &pulse=0);
    private:
        unsigned int fillEvent(void* p0, const unsigned int &size);
        uint64_t randomNum(const unsigned int &mod);
        uint32_t eventCount;
        uint32_t byteCount;
        uint64_t pID;
        uint64_t runID;
        int seed;
};
#endif
