#include <unistd.h>

#include "rbcpConfig.h"
#include "JsonReader.h"
#include "monitorCommon.h"

using namespace std;

rbcpConfig::rbcpConfig() : rbcpConfigBase() {
    mRbcpConfigData = rbcpConfigData();
}

rbcpConfig::~rbcpConfig() {
}

int rbcpConfig::init() {
    return 0;
}

int rbcpConfig::configure() {
    isSim = 1;
    tmpInt = 0;
    pConfig->getParamInt32("Simulation", tmpInt);
    cout << "rbcpConfig param Simulation: " << tmpInt << endl;
    if(tmpInt==0) {
        isSim = 0;
        
        tmpString = "";
        pConfig->getParamString("RbcpJson", tmpString);
        cout << "rbcpConfig param RbcpJson: " << tmpString << endl;
        if(tmpString!="") {
            jPath = tmpString;
        }
        else {
            jPath = "rbcp.json";
        }

        JsonReader *pj = new JsonReader(jPath);
        mRbcpConfigData = pj->mRbcpConfigData;
        delete pj;
        printf("=================================================\n");
        printf("mIpre is %d\n", mRbcpConfigData.mIpre);
        printf("mIsha is %d\n", mRbcpConfigData.mIsha);
        printf("mIbuf is %d\n", mRbcpConfigData.mIbuf);
        printf("mIcomp is %d\n", mRbcpConfigData.mIcomp);
        printf("mIdriver is %d\n", mRbcpConfigData.mIdriver);
        printf("mVfp is %d\n", mRbcpConfigData.mVfp);
        printf("mVfs is %d\n", mRbcpConfigData.mVfs);
        printf("mVref0 is %d\n", mRbcpConfigData.mVref0);
        printf("mVref1 is %d\n", mRbcpConfigData.mVref1);
        printf("mVoffset is %d\n", mRbcpConfigData.mVoffset);
        printf("mAout is %d\n", mRbcpConfigData.mAout);
        printf("mTpReg is %d\n", mRbcpConfigData.mTpReg);
        printf("mCReg is %d\n", mRbcpConfigData.mCReg);
        printf("testMode is %s\n", mRbcpConfigData.testMode?"true":"false");
        printf("multiHitFilter is %s\n", mRbcpConfigData.multiHitFilter?"true":"false");
        printf("=================================================\n");


        tmpString = "";
        pConfig->getParamString("DeviceIP", tmpString);
        cout << "rbcpConfig param DeviceIP: " << tmpString << endl;
        if(tmpString!="")
            uAddr = tmpString;
        else
            uAddr = UDP_IP;

        tmpInt = 0;
        pConfig->getParamInt32("UdpPort", tmpInt);
        cout << "rbcpConfig param UdpPort: " << tmpInt << endl;
        if(tmpInt!=0) {
            uPort = tmpInt;
        }
        else {
            uPort = UDP_PORT;
        }

        mUdpSR.setConfig(uAddr, uPort);

        stopCommit();
        usleep(SLEEP_TIME);
        reset();
        usleep(SLEEP_TIME);
        configCommit();
    }

    return 0;
}

int rbcpConfig::start() {
    if(isSim==0) {
        startCommit();
    }
    return 0;
}

int rbcpConfig::stop() {
    if(isSim==0) {
        stopCommit();
    }
    return 0;
}

// set threshold on-the-fly
int rbcpConfig::cotf(void* ret, const int& devIdx, const int& paramIdx, const std::string& paramName, const int& opIdx, const bool& readback, void* pvalue) {
    if(paramName=="Threshold" && opIdx==2) {
        mRbcpConfigData.mVref0 = *(int*)pvalue;
        mRbcpConfigData.mVref1 = *(int*)pvalue;
        Vref0Config();
        Vref1Config();
        pConfig->setParamInt32(0, "Threshold", *(int*)pvalue, 0);
    }
    return 0;
}

void rbcpConfig::IpreConfig() {
    char IpreContent[256] = {0x0, 0xf8, 0x1, 0x1, mRbcpConfigData.mIpre, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1f", &IpreContent[0]);
    usleep(SLEEP_TIME);
    mUdpSR.rbcp("wrb", "0x1a", &IpreContent[1]);
    mUdpSR.rbcp("wrb", "0x1b", &IpreContent[2]);
    mUdpSR.rbcp("wrb", "0x1c", &IpreContent[3]);
    mUdpSR.rbcp("wrb", "0x1d", &IpreContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &IpreContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &IpreContent[6]);
    mUdpSR.rbcp("wrb", "0x20", &IpreContent[7]);
}

void rbcpConfig::IshaConfig() {
    char IshaContent[256] = {0xf8, 0x1, 0x2, mRbcpConfigData.mIsha, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &IshaContent[0]);
    mUdpSR.rbcp("wrb", "0x1b", &IshaContent[1]);
    mUdpSR.rbcp("wrb", "0x1c", &IshaContent[2]);
    mUdpSR.rbcp("wrb", "0x1d", &IshaContent[3]);//edit
    mUdpSR.rbcp("wrb", "0x20", &IshaContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &IshaContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &IshaContent[6]);
}

void rbcpConfig::IbufConfig() {
    char IbufContent[256] = {0xf8, 0x1, 0x3, mRbcpConfigData.mIbuf, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &IbufContent[0]);
    mUdpSR.rbcp("wrb", "0x1b", &IbufContent[1]);
    mUdpSR.rbcp("wrb", "0x1c", &IbufContent[2]);
    mUdpSR.rbcp("wrb", "0x1d", &IbufContent[3]);
    mUdpSR.rbcp("wrb", "0x20", &IbufContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &IbufContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &IbufContent[6]);

}

void rbcpConfig::IcompConfig() {
    char IcompContent[256] = {0xf8, 0x1, 0x4, mRbcpConfigData.mIcomp, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &IcompContent[0]);
    mUdpSR.rbcp("wrb", "0x1b", &IcompContent[1]);
    mUdpSR.rbcp("wrb", "0x1c", &IcompContent[2]);
    mUdpSR.rbcp("wrb", "0x1d", &IcompContent[3]);
    mUdpSR.rbcp("wrb", "0x20", &IcompContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &IcompContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &IcompContent[6]);
}

void rbcpConfig::IdriverConfig() {
    char IdriverContent[256] = {0xf8, 0x1, 0x5, mRbcpConfigData.mIdriver, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &IdriverContent[0]);
    mUdpSR.rbcp("wrb", "0x1b", &IdriverContent[1]);
    mUdpSR.rbcp("wrb", "0x1c", &IdriverContent[2]);
    mUdpSR.rbcp("wrb", "0x1d", &IdriverContent[3]);
    mUdpSR.rbcp("wrb", "0x20", &IdriverContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &IdriverContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &IdriverContent[6]);
}

void rbcpConfig::VfpConfig() {
    char VfpContent[256] = {0xf8, 0x1, 0x6, mRbcpConfigData.mVfp, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &VfpContent[0]);
    mUdpSR.rbcp("wrb", "0x1b", &VfpContent[1]);
    mUdpSR.rbcp("wrb", "0x1c", &VfpContent[2]);
    mUdpSR.rbcp("wrb", "0x1d", &VfpContent[3]);
    mUdpSR.rbcp("wrb", "0x20", &VfpContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &VfpContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &VfpContent[6]);

}

void rbcpConfig::VfsConfig() {
    char VfsContent[256] = {0xf8, 0x1, 0x7, mRbcpConfigData.mVfs, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &VfsContent[0]);
    mUdpSR.rbcp("wrb", "0x1b", &VfsContent[1]);
    mUdpSR.rbcp("wrb", "0x1c", &VfsContent[2]);
    mUdpSR.rbcp("wrb", "0x1d", &VfsContent[3]);
    mUdpSR.rbcp("wrb", "0x20", &VfsContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &VfsContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &VfsContent[6]);

}

void rbcpConfig::Vref0Config() {
    char Vref0Content[256] = {0xf8, 0x1, 0x8, mRbcpConfigData.mVref0, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &Vref0Content[0]);
    mUdpSR.rbcp("wrb", "0x1b", &Vref0Content[1]);
    mUdpSR.rbcp("wrb", "0x1c", &Vref0Content[2]);
    mUdpSR.rbcp("wrb", "0x1d", &Vref0Content[3]);
    mUdpSR.rbcp("wrb", "0x20", &Vref0Content[4]);
    mUdpSR.rbcp("wrb", "0x20", &Vref0Content[5]);
    mUdpSR.rbcp("wrb", "0x20", &Vref0Content[6]);

}

void rbcpConfig::Vref1Config() {
    char Vref1Content[256] = {0xf8, 0x1, 0x9, mRbcpConfigData.mVref1, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &Vref1Content[0]);
    mUdpSR.rbcp("wrb", "0x1b", &Vref1Content[1]);
    mUdpSR.rbcp("wrb", "0x1c", &Vref1Content[2]);
    mUdpSR.rbcp("wrb", "0x1d", &Vref1Content[3]);
    mUdpSR.rbcp("wrb", "0x20", &Vref1Content[4]);
    mUdpSR.rbcp("wrb", "0x20", &Vref1Content[5]);
    mUdpSR.rbcp("wrb", "0x20", &Vref1Content[6]);

}

void rbcpConfig::VoffsetConfig() {
    char VoffsetContent[256] = {0xf8, 0x1, 0xa, mRbcpConfigData.mVoffset, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &VoffsetContent[0]);
    mUdpSR.rbcp("wrb", "0x1b", &VoffsetContent[1]);
    mUdpSR.rbcp("wrb", "0x1c", &VoffsetContent[2]);
    mUdpSR.rbcp("wrb", "0x1d", &VoffsetContent[3]);
    mUdpSR.rbcp("wrb", "0x20", &VoffsetContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &VoffsetContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &VoffsetContent[6]);

}

void rbcpConfig::AoutConfig() {
#if 0
    char AoutContent[256] = {0xf8, 0x1, 0xc, mRbcpConfigData.mAout, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &AoutContent[0]);
    mUdpSR.rbcp("wrb", "0x1b", &AoutContent[1]);
    mUdpSR.rbcp("wrb", "0x1c", &AoutContent[2]);
    mUdpSR.rbcp("wrb", "0x1d", &AoutContent[3]);
    mUdpSR.rbcp("wrb", "0x20", &AoutContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &AoutContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &AoutContent[6]);
#endif
}

void rbcpConfig::TpRegConfig() {

    char TpRegContent[256] = {0xf8, 0x1, 0xc, mRbcpConfigData.mTpReg, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &TpRegContent[0]);
    mUdpSR.rbcp("wrb", "0x1b", &TpRegContent[1]);
    mUdpSR.rbcp("wrb", "0x1c", &TpRegContent[2]);
    mUdpSR.rbcp("wrb", "0x1d", &TpRegContent[3]);
    mUdpSR.rbcp("wrb", "0x20", &TpRegContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &TpRegContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &TpRegContent[6]);

}

void rbcpConfig::CRegConfig  () {
    char CRegContent[256] = {0xf8, 0x1, 0xd, mRbcpConfigData.mCReg, 0x0, 0x1, 0x0};
    mUdpSR.rbcp("wrb", "0x1a", &CRegContent[0]);
    mUdpSR.rbcp("wrb", "0x1b", &CRegContent[1]);
    mUdpSR.rbcp("wrb", "0x1c", &CRegContent[2]);
    mUdpSR.rbcp("wrb", "0x1d", &CRegContent[3]);
    mUdpSR.rbcp("wrb", "0x20", &CRegContent[4]);
    mUdpSR.rbcp("wrb", "0x20", &CRegContent[5]);
    mUdpSR.rbcp("wrb", "0x20", &CRegContent[6]);

}

void rbcpConfig::startRealityMode() {
    testModeOff();
    multiHitFilter();
    ready();
    start();
}

void rbcpConfig::configCommit() {
    if(mRbcpConfigData.testMode) {
        testModeOn();
        printf("=====================testModeOn ====================\n");
        /* code */
    } 
    else {
        testModeOff();
        printf("=====================testModeOff ====================\n");
        /* code */
    }
    usleep(SLEEP_TIME);
    multiHitFilter();
    usleep(SLEEP_TIME);
    ready();
}

void rbcpConfig::startCommit() {
    char CRegContent[256] = {0x01};
    mUdpSR.rbcp("wrb", "0x22", &CRegContent[0]);
}

void rbcpConfig::reset() {
    char CRegContent[256] = {0x0, 0x01, 0x0};
    mUdpSR.rbcp("wrb", "0x21", &CRegContent[0]);
    usleep(SLEEP_TIME);
    mUdpSR.rbcp("wrb", "0x21", &CRegContent[1]);
    usleep(SLEEP_TIME);
    mUdpSR.rbcp("wrb", "0x21", &CRegContent[2]);
    usleep(SLEEP_TIME);
}

void rbcpConfig::stopCommit() {
    char CRegContent[256] = {0x0, 0x01, 0x0};
    mUdpSR.rbcp("wrb", "0x22", &CRegContent[0]);
}

void rbcpConfig::testModeOn() {
    char CRegContent[256] = {0x01};
    mUdpSR.rbcp("wrb", "0x24", &CRegContent[0]);
}

void rbcpConfig::testModeOff() {
    char CRegContent[256] = {0x00};
    mUdpSR.rbcp("wrb", "0x24", &CRegContent[0]);
}

void rbcpConfig::multiHitFilter() {
    char CRegContent[256] = {0x01};
    mUdpSR.rbcp("wrb", "0x23", &CRegContent[0]);
}

void rbcpConfig::ready() {
    IpreConfig();
    usleep(SLEEP_TIME);
    IshaConfig();
    usleep(SLEEP_TIME);
    IbufConfig();
    usleep(SLEEP_TIME);
    IcompConfig();
    usleep(SLEEP_TIME);
    IdriverConfig();
    usleep(SLEEP_TIME);
    VfpConfig();
    usleep(SLEEP_TIME);
    VfsConfig();
    usleep(SLEEP_TIME);
    Vref0Config();
    usleep(SLEEP_TIME);
    Vref1Config();
    usleep(SLEEP_TIME);
    VoffsetConfig();
    usleep(SLEEP_TIME);
    AoutConfig();
    usleep(SLEEP_TIME);
    TpRegConfig();
    usleep(SLEEP_TIME);
    CRegConfig ();
    usleep(SLEEP_TIME);
}

void rbcpConfig::sleep() {
    usleep(SLEEP_TIME);
}
