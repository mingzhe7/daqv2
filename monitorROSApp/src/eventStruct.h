
#ifndef EVENT_STRUCT_H
#define EVENT_STRUCT_H

#include <vector>
#include <string>
#include <iostream>
#include <cstring> // For std::memcmp
#include <mutex>

#define MAXEVENTLENGTH 1000000  // 定义最大事件长度

class eventStruct {
    public:
        eventStruct();
        ~eventStruct();
        int clear();
        uint64_t pID;
        std::vector<uint32_t> *pTOF;
        std::vector<uint32_t> *pPOS;
        uint32_t size;
        uint32_t devId;
        std::string devName;
};

#endif // EVENT_STRUCT_H