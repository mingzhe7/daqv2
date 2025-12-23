#include <stdlib.h>
#include "eventData.h"
#include "monitorCommon.h"

simDataGenerator::simDataGenerator() {
    pID = 0;
    runID = 0;
    seed = 0;
}

simDataGenerator::~simDataGenerator() {
}

unsigned int simDataGenerator::genRawData(void *p0, const unsigned int &size, const uint64_t &pulse) {
    // 96 bytes for empty pulseRawData 
    if(size==0 || size>MAXEVENTLENGTH) {
        return 0;
    }

    char *pIdx = (char*)p0;
    memset(pIdx, 0xfa, sizeof(uint64_t));
    memset(pIdx+8, 0x66, sizeof(uint32_t));
    if(pulse!=0) {
        *(uint64_t*)(pIdx+16) = pulse;
    }
    else {
        *(uint64_t*)(pIdx+16) = pID;
    }
    pID++;

    eventCount = fillEvent(pIdx+24, size);
    *(uint32_t*)(pIdx+12) = eventCount;

    byteCount = eventCount*8+40;
    memset(pIdx+28+eventCount*8, &byteCount, sizeof(uint32_t));
    memset(pIdx+32+eventCount*8, 0xf5, sizeof(uint64_t));

    return byteCount;
}

unsigned int simDataGenerator::fillEvent(void *p0, const unsigned int &size) {
    unsigned int count = (size>=SIMEVENTCOUNT) ? SIMEVENTCOUNT : size;
    uint32_t tStep = 5000000/count;

    eventRawdata *pEventData = (eventRawdata*)p0;
    for(int i=0; i<count; i++) {
        //memset(&(pEventData[i]), 0x00, sizeof(EventRawdata));
        pEventData[i].event_data = ((uint64_t)0x01<<(i%32+32))+((uint64_t)0x01<<(i%32));//(randomNum(32)<<32)+randomNum(32);//0x100000001;
        pEventData[i].event_time_0 = ((0x5000000+(i+1)*tStep)<<3);
        pEventData[i].event_time_1 = 0x01;
    }
    return count;
}

uint64_t simDataGenerator::randomNum(const unsigned int &mod) {
    //srand((int)time(0));
    srand(seed++);
    uint64_t res = (rand()%mod);
    if(res==0) {
        res = randomNum(mod);
    }
    return res;
}
