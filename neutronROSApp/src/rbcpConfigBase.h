#ifndef rbcpConfigBase_h
#define rbcpConfigBase_h 1

#include "configManager.h"

class rbcpConfigBase {

    public:
        rbcpConfigBase();
        ~rbcpConfigBase();
        virtual int init();
        virtual int release();
        virtual int configure();
        virtual int exit();
        virtual int start();
        virtual int stop();
        virtual int cotf(void* ret, const int& devIdx, const int& paramIdx, const std::string& paramName, const int& opIdx, const bool& readback, void* pvalue);

    protected:
        config::configManager *pConfig;
        int dummy;
};
#endif
