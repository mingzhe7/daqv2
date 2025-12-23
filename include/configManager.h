/**
 *  Filename: configManager.h
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#ifndef configManager_h
#define configManager_h 1

#include <iostream>
#include <string>
#include <sstream>
#include <map>
#include <vector>
#include <mutex>

#include "jsonDocument.h"

#include <iostream>
#include <map>
#include <string>
#include <vector>
#include <optional>
#include <memory>
#include <stdexcept>
#include <fstream>
#include <rapidjson/document.h>
#include <rapidjson/writer.h>
#include <rapidjson/stringbuffer.h>

//class initializer {
//    public:
//        initializer();
//        ~initializer();
//        static int initCount;
//};
//static initializer configInit;


class asynServer;

namespace config {

class configNode;

using configNodePtr = std::shared_ptr<configNode>;

class configNode {
public:
    configNode(const std::string& name, configNodePtr parentNode = nullptr);

    void addChild(const configNodePtr& child);
    configNodePtr getChild(const std::string& name) const;
    const std::string& getName() const;
    const rapidjson::Value* getValue() const;
    void setValue(const rapidjson::Value& value, rapidjson::Document::AllocatorType& allocator);
    const std::map<std::string, configNodePtr>& getChildren() const;
    std::vector<std::string> collectAllChildrenValues() const;
    configNodePtr getParentNode() const;

    configNodePtr operator[](const std::string& name) const;

private:
    std::string name_;
    rapidjson::Value value_;
    std::map<std::string, configNodePtr> children_;
    configNodePtr parentNode_;
};

class configManager {
    public:
        struct configPack {
            long msgType;
            int devIdx;
            int paramIdx;
            int opIdx;
            bool readback=false;
        };

    public:
        typedef std::map<std::string, std::string> CONFIGMAP;
        //configManager() = delete; // it should not be deleted
        //~configManager();
        static configManager* getInstance();
        int init(asynServer *as);
        int release();

        int loadConfig(const std::string &jsonKey, const std::string &sf);
        int loadConfig(const int &devIdx, const std::string &jsonKey, const std::string &sf);
        int unloadConfig(const int &devIdx=0); // release jsonStore and Document affliated with this device, but paramStore and otfStore will not be affected
        int loadJson(const std::string &jsonKey, const std::string &sf); // load jsonStore
        int unloadJson(const std::string &jsonKey); // unload jsonStore
        int loadPara(const int &devIdx, const std::string &jsonKey); // load from jsonStore into paramStore
        int unloadPara(const int &devIdx, const std::string &jsonKey); // actually do nothing

        int addParamString(const int &devIdx, const std::string &paramKey);
        int setParamString(const int &devIdx, const std::string &paramKey, const std::string &value, const int &callback=1);
        int getParamString(const int &devIdx, const std::string &paramKey, std::string &value);
        int addParamInt32(const int &devIdx, const std::string &paramKey);
        int setParamInt32(const int &devIdx, const std::string &paramKey, const int32_t &value, const int &callback=1);
        int getParamInt32(const int &devIdx, const std::string &paramKey, int32_t &value);
        int addParamInt64(const int &devIdx, const std::string &paramKey);
        int setParamInt64(const int &devIdx, const std::string &paramKey, const int64_t &value, const int &callback=1);
        int getParamInt64(const int &devIdx, const std::string &paramKey, int64_t &value);
        int addParamDouble(const int &devIdx, const std::string &paramKey);
        int setParamDouble(const int &devIdx, const std::string &paramKey, const double &value, const int &callback=1);
        int getParamDouble(const int &devIdx, const std::string &paramKey, double &value);
        int addParamUInt32Digital(const int &devIdx, const std::string &paramKey);
        int setParamUInt32Digital(const int &devIdx, const std::string &paramKey, const uint32_t &value, const int &callback=1, const uint32_t &valueMask=0xFFFFFFFF, const uint32_t &interruptMask=0); // set uint32 AND with valueMask and then set the intterruptMask standalone, generally we do not use interrupMask, the default valueMask should be 0xFFFFFFFF
        int getParamUInt32Digital(const int &devIdx, const std::string &paramKey, uint32_t &value, const uint32_t &valueMask); // get uint32 AND with valueMask
        int setParamUInt32Interrupt(const int &devIdx, const std::string &paramKey, const uint32_t &interruptMask, const int &reason); // set uint32 interruptMask, reason 0:zero2one, 1:one2zero, 2:both
        int clearParamUInt32Interrupt(const int &devIdx, const std::string &paramKey, const uint32_t &interruptMask); // clear both rising and falling interrupt mask
        int getParamUInt32Interrupt(const int &devIdx, const std::string &paramKey, uint32_t &interruptMask, const int &reason); // get rising or falling or both interrupt mask

        // there is no uint64_t paramType in asynPortDriver ==!
        //int addParamUint64(const int &devIdx, const std::string &paramKey);
        //int setParamUint64(const int &devIdx, const std::string &paramKey, const uint64_t &value);
        //int getParamUint64(const int &devIdx, const std::string &paramKey, uint64_t &value);

        int setParamAlarmStatus(const int &devIdx, const std::string &paramKey, const int &alarmStatus);
        int setParamAlarmSeverity(const int &devIdx, const std::string &paramKey, const int &alarmSeverity);


        int addParamString(const std::string &paramKey) {return addParamString(0, paramKey);};
        int setParamString(const std::string &paramKey, const std::string &value, const int &callback=1) {return setParamString(0, paramKey, value, callback);};
        int getParamString(const std::string &paramKey, std::string &value) {return getParamString(0, paramKey, value);};
        int addParamInt32(const std::string &paramKey) {return addParamInt32(0, paramKey);};
        int setParamInt32(const std::string &paramKey, const int32_t &value, const int &callback=1) {return setParamInt32(0, paramKey, value, callback);};
        int getParamInt32(const std::string &paramKey, int32_t &value) {return getParamInt32(0, paramKey, value);};
        int addParamInt64(const std::string &paramKey) {return addParamInt64(0, paramKey);};
        int setParamInt64(const std::string &paramKey, const int64_t &value, const int &callback=1) {return setParamInt64(0, paramKey, value, callback);};
        int getParamInt64(const std::string &paramKey, int64_t &value) {return getParamInt64(0, paramKey, value);};
        int addParamDouble(const std::string &paramKey) {return addParamDouble(0, paramKey);};
        int setParamDouble(const std::string &paramKey, const double &value, const int &callback=1) {return setParamDouble(0, paramKey, value, callback);};
        int getParamDouble(const std::string &paramKey, double &value) {return getParamDouble(0, paramKey, value);};
        int addParamUInt32Digital(const std::string &paramKey) {return addParamUInt32Digital(0, paramKey);};
        int setParamUnt32Digital(const std::string &paramKey, const uint32_t &value, const int &callback=1, const uint32_t &valueMask=0xFFFFFFFF, const uint32_t &interruptMask=0) {return setParamUInt32Digital(0, paramKey, value, callback, valueMask, interruptMask);};
        int getParamUnt32Digital(const std::string &paramKey, uint32_t &value, const uint32_t &valueMask) {return getParamUInt32Digital(0, paramKey, value, valueMask);};
        int setParamUInt32Interrupt(const std::string &paramKey, const uint32_t &interruptMask, const int &reason) {return setParamUInt32Interrupt(0, paramKey, interruptMask, reason);}; // reason 0:zero2one, 1:one2zero, 2:both
        int clearParamUInt32Interrupt(const std::string &paramKey, const uint32_t &interruptMask) {return clearParamUInt32Interrupt(0, paramKey, interruptMask);};
        int getParamUInt32Interrupt(const std::string &paramKey, uint32_t &interruptMask, const int &reason) {return getParamUInt32Interrupt(0, paramKey, interruptMask, reason);};


        int setConfig(std::string &cfg); // verify the configuration
        int getParamName(const int &devIdx, const int &paramIdx, std::string &paramName);
        int getParamIdx(const int &devIdx, const std::string &paramName, int &paramIdx);
        int sendRBMessage(const int &devIdx, const int &paramIdx);
        int recieveRBMessage(int &devIdx, int &paramIdx);
        //int sendROMessage(const int &addr, const int &paramIdx);
        //int recieveROMessage(int &addr, int &paramIdx);

        int setOTF(const int &devIdx, const std::string &paramKey, const int &op=3); // set parameter into otfStore, op: 1,read;2,write;3,both
        bool checkOTF(const int &devIdx, const std::string &paramKey, const int &op=2); // check parameter from otfStore
        int setRB(const int &devIdx, const std::string &paramKey);
        bool checkRB(const int &devIdx, const std::string &paramKey);

        class configGarbo { // to free the static configManager instance when program ends
            public:
                ~configGarbo() {
                    if(configManager::instance != NULL) {
                        std::cout << "delete configManager" << std::endl;
                        delete configManager::instance;
                        configManager::instance = NULL;
                    }
                }
        };

    private:
        configManager();
        ~configManager(); // not allow to create from stack
        static configManager *instance; // the free operation will be taken by garbo
        static configGarbo garbo; // destruction wil be called in the end of program
        static std::mutex initMutex;

        std::stringstream ssline;
        std::string dkey, pkey, svalue, soption;
        jsonDocument *pJD;
        std::recursive_mutex configMutex;

        int deviceNum;
        std::map<int, std::vector<std::string>* > *configMap; // associate the device index with jsonKey
        std::map<int, std::map<std::string, int>* > *paramStore; //devIdx, paramKey, paramIdx
        std::map<int, std::map<std::string, int>* > *otfStore; //devIdx, paramKey, opIdx
        std::map<int, std::vector<int>* > *rbStore; //devIdx, paramIdx
        std::map<std::string, CONFIGMAP*> *jsonStore; //jsonKey, paramKey, type
        asynServer *pAsyn;

        int rbQue;

	// for new json decode
    public:
        void loadConfigFile(const std::string& filePath, const std::string& deviceName);
        std::optional<std::string> getConfigValue(const std::string& pathStr) const;
        void setConfigValue(const std::string& pathStr, const std::string& value);
        void addConfigValue(const std::string& pathStr, const std::string& type, const std::string& value = "0");
        std::vector<std::string> getCommandList(const std::string& deviceName)const ;
        configNodePtr operator[](const std::string& deviceName) const;

    private:
        configNodePtr getOrCreateRootNode(const std::string& deviceName);
        configNodePtr getOrCreateCataNode(configNodePtr rootNode, const std::string& cataValue);
        configNodePtr getCataNode(configNodePtr rootNode, const std::string& cataValue) const;
        void buildConfigTree(configNodePtr parent, const rapidjson::Value& jsonNode, const std::string& cataValue, rapidjson::Document::AllocatorType& allocator);
        std::vector<std::string> splitPath(const std::string& pathStr) const;
        std::string getDeviceNameFromPath(const std::vector<std::string>& path) const;
        configNodePtr getDeviceRootNode(const std::string& deviceName) const;
        std::string getFullPath(configNodePtr node) const;
        std::string getJsonValueTypeName(const rapidjson::Value& value) const;
        void printJsonValue(const rapidjson::Value& value) const;

    private:
        std::map<std::string, configNodePtr>* pDeviceConfigMap_;
        // std::map<std::string, std::unique_ptr<rapidjson::Document>>* pJsonDocs_;
};

}  // namespace config

#endif
