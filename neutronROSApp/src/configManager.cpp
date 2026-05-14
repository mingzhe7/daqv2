/**
 *  Filename: configManager.cpp
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#include <iostream>
#include <algorithm>
#include <sys/msg.h>
#include <sys/ipc.h>
#include <sys/types.h>

#include "configManager.h"
#include "asynServer.h"
#include "common.h"

using namespace std;

// private construction could be called here since instance is part of the static member of class
config::configManager* config::configManager::instance;// = new configManager();
config::configManager::configGarbo config::configManager::garbo;
std::mutex config::configManager::initMutex;

namespace config {

configNode::configNode(const std::string& name, configNodePtr parentNode) 
    : name_(name), parentNode_(parentNode) {}

void configNode::addChild(const configNodePtr& child) {
    children_[child->getName()] = child;
}

configNodePtr configNode::getChild(const std::string& name) const {
    auto it = children_.find(name);
    if (it != children_.end()) {
        return it->second;
    }
    return nullptr;
}

const std::string& configNode::getName() const {
    return name_;
}

const rapidjson::Value* configNode::getValue() const {
    return &value_;
}

void configNode::setValue(const rapidjson::Value& value, rapidjson::Document::AllocatorType& allocator) {
    value_.CopyFrom(value, allocator);
}

const std::map<std::string, configNodePtr>& configNode::getChildren() const {
    return children_;
}

std::vector<std::string> configNode::collectAllChildrenValues() const {
    std::vector<std::string> result;
    for (const auto& child : children_) {
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        child.second->getValue()->Accept(writer);
        result.push_back(buffer.GetString());
    }
    return result;
}

configNodePtr configNode::getParentNode() const {
    return parentNode_;
}

configNodePtr configNode::operator[](const std::string& name) const {
    auto child = getChild(name);
	return child;
}


// configManager
configManager::configManager() {
    cout << "creating configManager" << endl;
    pJD = new jsonDocument();
	pDeviceConfigMap_ = new map<string, configNodePtr>();
    // pJsonDocs_ = new map<string, std::unique_ptr<rapidjson::Document>>();
}

configManager::~configManager() {
    delete pJD;
	delete pDeviceConfigMap_;
    // delete pJsonDocs_;
}

// json part
// void configManager::loadConfigFile(const std::string& filePath, const std::string& deviceName) {
//     std::ifstream configFile(filePath);
//     if (!configFile.is_open()) {
//         throw std::runtime_error("Failed to open config file: " + filePath);
//     }

//     std::string content((std::istreambuf_iterator<char>(configFile)), std::istreambuf_iterator<char>());
//     configFile.close();

//     rapidjson::Document doc;
//     doc.Parse<rapidjson::kParseDefaultFlags>(content.c_str());

//     if (doc.HasParseError()) {
//         throw std::runtime_error("Failed to parse JSON file: " + filePath);
//     }

//     if (doc.HasMember("cata")) {
//         const rapidjson::Value& cataValue = doc["cata"];
//         if (cataValue.IsString()) {
//             std::string cataStringValue = cataValue.GetString();
//             configNodePtr rootNode = getOrCreateRootNode(deviceName);
//             configNodePtr cataNode = getOrCreateCataNode(rootNode, cataStringValue);

//             for (auto it = doc.MemberBegin(); it != doc.MemberEnd(); ++it) {
//                 std::string name = it->name.GetString();
//                 if (name == "cata") {
//                     continue;
//                 }

//                 if (it->value.IsObject() || it->value.IsArray()) {
//                     configNodePtr child = std::make_shared<configNode>(name, cataNode);
//                     cataNode->addChild(child);
//                     buildConfigTree(child, it->value, cataStringValue, doc.GetAllocator());
//                 } else {
//                     cataNode->addChild(std::make_shared<configNode>(name, cataNode));
//                     cataNode->operator[](name)->setValue(it->value, doc.GetAllocator());
//                 }
//             }
//         }
//     }
// }

std::optional<std::string> configManager::getConfigValue(const std::string& pathStr) const {
    std::vector<std::string> path = splitPath(pathStr);
    if (path.empty()) {
        return std::nullopt;
    }

    std::string deviceName = getDeviceNameFromPath(path);
    configNodePtr rootNode = getDeviceRootNode(deviceName);
    if (!rootNode) {
        return std::nullopt;
    }

    configNodePtr currentNode = rootNode;
    const size_t startIndex = (path[0] == deviceName) ? 1 : 0;
    for (size_t i = startIndex; i < path.size(); ++i) {
        currentNode = currentNode->getChild(path[i]);
        if (!currentNode) {
            return std::nullopt;
        }
    }

    if (!currentNode->getValue()) {
        return std::nullopt;
    }

    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    currentNode->getValue()->Accept(writer);

    return buffer.GetString();
}

void configManager::setConfigValue(const std::string& pathStr, const std::string& value) {
    std::vector<std::string> path = splitPath(pathStr);
    if (path.empty()) {
        return;
    }

    std::string deviceName = getDeviceNameFromPath(path);
    configNodePtr rootNode = getDeviceRootNode(deviceName);
    if (!rootNode) {
        rootNode = getOrCreateRootNode(deviceName);
    }

    configNodePtr currentNode = rootNode;
    const size_t startIndex = (path[0] == deviceName) ? 1 : 0;
    for (size_t i = startIndex; i < path.size(); ++i) {
        configNodePtr child = currentNode->getChild(path[i]);
        if (!child) {
            child = std::make_shared<configNode>(path[i], currentNode);
            currentNode->addChild(child);
        }
        currentNode = child;
    }

    rapidjson::Document doc;
    doc.Parse(value.c_str());
    if (doc.HasParseError()) {
        doc.SetString(value.c_str(), doc.GetAllocator());
    }

    currentNode->setValue(doc, doc.GetAllocator());
}

void configManager::addConfigValue(const std::string& pathStr, const std::string& type, const std::string& value) {
    std::vector<std::string> path = splitPath(pathStr);
    if (path.empty()) {
        return;
    }

    std::string deviceName = getDeviceNameFromPath(path);
    configNodePtr rootNode = getOrCreateRootNode(deviceName);

    configNodePtr currentNode = rootNode;
    for (size_t i = 1; i < path.size(); ++i) {
        configNodePtr child = currentNode->getChild(path[i]);
        if (!child) {
            child = std::make_shared<configNode>(path[i], currentNode);
            currentNode->addChild(child);
        }
        currentNode = child;
    }

    rapidjson::Document doc;
    if (type == "int") {
        doc.SetInt(std::stoi(value));
    } else if (type == "uint") {
        doc.SetUint(std::stoul(value));
    } else if (type == "double") {
        doc.SetDouble(std::stod(value));
    } else if (type == "string") {
        doc.SetString(value.c_str(), doc.GetAllocator());
    } else if (type == "bool") {
        doc.SetBool(value == "true");
    } else {
        doc.SetNull();
    }

    currentNode->setValue(doc, doc.GetAllocator());

    std::string fullPath = getFullPath(currentNode);
   // std::cout << "Added node: " << fullPath << ", Type: " << type << ", Value: ";
    printJsonValue(*currentNode->getValue());
    std::cout << std::endl;
}

configNodePtr configManager::getOrCreateRootNode(const std::string& deviceName) {
    auto it = (*pDeviceConfigMap_).find(deviceName);
    if (it != (*pDeviceConfigMap_).end()) {
        return it->second;
    } else {
        configNodePtr rootNode = std::make_shared<configNode>("root", nullptr);
        rapidjson::Document doc;
        doc.SetString(deviceName.c_str(), doc.GetAllocator());
        rootNode->setValue(doc, doc.GetAllocator());
        (*pDeviceConfigMap_)[deviceName] = rootNode;
        return rootNode;
    }
}

configNodePtr configManager::getOrCreateCataNode(configNodePtr rootNode, const std::string& cataValue) {
    configNodePtr cataNode = rootNode->getChild(cataValue);
    if (cataNode) {
        return cataNode;
    }

    cataNode = std::make_shared<configNode>(cataValue, rootNode);
    rapidjson::Document doc;
    doc.SetString(cataValue.c_str(), doc.GetAllocator());
    cataNode->setValue(doc, doc.GetAllocator());
    rootNode->addChild(cataNode);
    return cataNode;
}

configNodePtr configManager::getCataNode(configNodePtr rootNode, const std::string& cataValue) const {
    configNodePtr cataNode = rootNode->getChild(cataValue);
    if (cataNode && cataNode->getValue()->IsString() && cataNode->getValue()->GetString() == cataValue) {
        return cataNode;
    }
    return nullptr;
}

void configManager::buildConfigTree(configNodePtr parent, const rapidjson::Value& jsonNode, const std::string& cataValue, rapidjson::Document::AllocatorType& allocator) {
    for (auto it = jsonNode.MemberBegin(); it != jsonNode.MemberEnd(); ++it) {
        std::string name = it->name.GetString();
        const rapidjson::Value& value = it->value;

        if (value.IsObject() || value.IsArray()) {
            configNodePtr child = std::make_shared<configNode>(name, parent);
            parent->addChild(child);
            buildConfigTree(child, value, cataValue, allocator);
           // std::cout << "Added node: " << getFullPath(child) << ", Type: " << getJsonValueTypeName(value) << std::endl;
        } else {
            configNodePtr child = std::make_shared<configNode>(name, parent);
            parent->addChild(child);
            child->setValue(value, allocator);
            //std::cout << "Added node: " << getFullPath(child) << ", Type: " << getJsonValueTypeName(value) << ", Value: ";
        }
    }
}

std::vector<std::string> configManager::splitPath(const std::string& pathStr) const {
    std::vector<std::string> path;
    std::string current;
    for (char c : pathStr) {
        if (c == '.') {
            if (!current.empty()) {
                path.push_back(current);
                current.clear();
            }
        } else {
            current += c;
        }
    }
    if (!current.empty()) {
        path.push_back(current);
    }
    return path;
}

std::string configManager::getDeviceNameFromPath(const std::vector<std::string>& path) const {
    if (path.empty()) {
        return "";
    }

    if (getDeviceRootNode(path[0])) {
        return path[0];
    }

    if (getDeviceRootNode("Device1")) {
        return "Device1";
    }

    if (pDeviceConfigMap_ && !pDeviceConfigMap_->empty()) {
        return pDeviceConfigMap_->begin()->first;
    }

    return path[0];
}

configNodePtr configManager::getDeviceRootNode(const std::string& deviceName) const {
    auto it = (*pDeviceConfigMap_).find(deviceName);
    if (it != (*pDeviceConfigMap_).end()) {
        return it->second;
    }
    return nullptr;
}

std::string configManager::getFullPath(configNodePtr node) const {
    if (!node) {
        return "";
    }

    std::vector<std::string> path;
    while (node->getName() != "root") {
        path.push_back(node->getName());
        node = node->getParentNode();
    }

    std::reverse(path.begin(), path.end());
    std::string fullPath;
    for (size_t i = 0; i < path.size(); ++i) {
        fullPath += path[i];
        if (i != path.size() - 1) {
            fullPath += ".";
        }
    }
    return fullPath;
}

std::string configManager::getJsonValueTypeName(const rapidjson::Value& value) const {
    if (value.IsNull()) {
        return "null";
    } else if (value.IsBool()) {
        return "bool";
    } else if (value.IsInt()) {
        return "int";
    } else if (value.IsUint()) {
        return "uint";
    } else if (value.IsDouble()) {
        return "double";
    } else if (value.IsString()) {
        return "string";
    } else if (value.IsArray()) {
        return "array";
    } else if (value.IsObject()) {
        return "object";
    } else {
        return "unknown";
    }
}

void configManager::printJsonValue(const rapidjson::Value& value) const {
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    value.Accept(writer);
   // std::cout << buffer.GetString();
}

configNodePtr configManager::operator[](const std::string& deviceName) const {
    auto it = (*pDeviceConfigMap_).find(deviceName);
    if (it != (*pDeviceConfigMap_).end()) {
        return it->second;
    } else {
        throw std::out_of_range("Device name not found");
		return nullptr;
    }
}

/*
configManager::configManager() {
    cout << "creating configManager" << endl;
    pJD = new jsonDocument();
}

configManager::~configManager() {
    delete pJD;
}
*/

// asyn part
configManager* configManager::getInstance() {
    if(instance==NULL) {
        cout << "configManager is not created yet." << endl;
        // at least C++11 the following code is saft for multithread
        {
            static configManager cm;
            instance = &cm;
        }
        // otherwise it should use mutex lock for multithread safty
        //{
        //    std::unique_lock<std::mutex> lock(initMutex);
        //    if(instance==NULL)
        //        instance = new configManager();
        //}
    }
    return instance;
}

int configManager::init(asynServer *as) {
    pAsyn = as;
    deviceNum = pAsyn->maxAddr;

    cout << "configManager init" << endl;
    configMap = new std::map<int, std::vector<string>* > ();
    configMap->clear();
    paramStore = new map<int, map<string, int>* >();
    paramStore->clear();
    otfStore = new map<int, map<string, int>* >();
    otfStore->clear();
    rbStore = new map<int, vector<int>* >();
    rbStore->clear();
    //roStore = new map<int, vector<int>* >();
    //roStore->clear();
    jsonStore = new map<string, CONFIGMAP*>();
    jsonStore->clear();

    std::vector<string>* pJ;
    std::map<string, int> *pP1, *pP2;
    std::vector<int> *pRB;
    for(int i=0; i<deviceNum; i++) {
        pJ = new std::vector<string> ();
        configMap->insert(pair<int, std::vector<string>* >(i, pJ));
        pP1 = new std::map<string, int> ();
        paramStore->insert(pair<int, std::map<string, int>* >(i, pP1));
        pP2 = new std::map<string, int> ();
        otfStore->insert(pair<int, std::map<string, int>* >(i, pP2));
        pRB = new std::vector<int> ();
        rbStore->insert(pair<int, std::vector<int>* >(i, pRB));
        //pRO = new std::vector<int> ();
        //roStore->insert(pair<int, std::vector<int>* >(i, pRO));
    }

    if((rbQue=msgget(IPC_PRIVATE, IPC_CREAT|IPC_EXCL|0666))==-1) {
        cout << "rbQue IPC fails to create." << endl;
        return -1;
    }

    //if((roQue=msgget(IPC_PRIVATE, IPC_CREAT|IPC_EXCL|0666))==-1) {
    //    cout << "roQue IPC fails to create." << endl;
    //    return -1;
    //}

    cout << "configManager init done." << endl;
    return 0;
}

int configManager::release() {
    // must unload json store before release
    for(int i=0; i<deviceNum; i++) {
        (*configMap)[i]->clear();
        (*paramStore)[i]->clear();
        (*otfStore)[i]->clear();
        (*rbStore)[i]->clear();
        //(*roStore)[i]->clear();
    }
    configMap->clear();
    paramStore->clear();
    otfStore->clear();
    rbStore->clear();
    //roStore->clear();

    delete configMap;
    configMap = NULL;
    delete paramStore;
    paramStore = NULL;
    delete otfStore;
    otfStore = NULL;
    delete rbStore;
    rbStore = NULL;
    //delete roStore;
    //roStore = NULL;
    delete jsonStore;
    jsonStore = NULL;

    if(msgctl(rbQue, IPC_RMID, 0)==-1) {
        cout << "rbQue IPC fails to remove." << endl;
        return -1;
    }
    
    //if(msgctl(roQue, IPC_RMID, 0)==-1) {
    //    cout << "roQue IPC fails to remove." << endl;
    //    return -1;
    //}

    return 0;
}

int configManager::loadConfig(const string &jsonKey, const string &sf) {
    return loadConfig(0, jsonKey, sf);
}

int configManager::loadConfig(const int &devIdx, const string &jsonKey, const string &sf) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int res = loadJson(jsonKey, sf);
    if(res==0) {
        res = loadPara(devIdx, jsonKey);
        if(res==0) {
            if(ROSDEBUG) cout << "configManager::loadConfig. load paramters from jsonKey " << jsonKey << " to device " << devIdx << "." << endl;
            (*configMap)[devIdx]->push_back(jsonKey);
        }
        else {
            cout << "could not load paramter from jsonKey " << jsonKey << ", check overlaps." << endl;
            unloadJson(jsonKey);
        }
    }
    else {
        cout << "could not load jsonKey " << jsonKey << " from config file " << sf << endl;
    }

    return res;
}
 
int configManager::unloadConfig(const int &devIdx) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    std::vector<string>::iterator jsonIter = (*configMap)[devIdx]->begin();
    for(; jsonIter!=(*configMap)[devIdx]->end(); jsonIter++) {
        unloadPara(devIdx, *jsonIter);
        unloadJson(*jsonIter);
    }
    (*configMap)[devIdx]->clear();
    return 0;
}

int configManager::loadJson(const string &jsonKey, const string &sf) {
    std::unique_lock<std::recursive_mutex> lock(configMutex);
    if(ROSDEBUG) cout << "configManager::loadJson " << jsonKey << " from file " << sf << endl;
    int res = pJD->create(jsonKey, sf, jsonStore);
    return res;
}

int configManager::unloadJson(const string &jsonKey) {
    std::unique_lock<std::recursive_mutex> lock(configMutex);
    pJD->release(jsonKey, jsonStore);
    return 0;
}

int configManager::loadPara(const int &devIdx, const string &jsonKey) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    if(ROSDEBUG) cout << "configManager::loadPara " << jsonKey << ", devIdx " << devIdx << endl;

    int idx; int32_t i32; int64_t i64; uint32_t ui32; uint64_t ui64; double f64; bool bo; string st; int res;
    string paramKey, cfgtype;
    map<string, string> *pm;
    map<string, CONFIGMAP*>::iterator jsonItr=jsonStore->find(jsonKey);
    if(jsonItr != jsonStore->end()) {
        pm = jsonItr->second;
        for(map<string, string>::iterator sItr=pm->begin(); sItr!=pm->end(); sItr++) {
            paramKey = sItr->first;
            cfgtype = sItr->second;
            if(ROSDEBUG) cout << "load jsonKey " << jsonKey << ", paramKey " << paramKey << ", cfgtype " << cfgtype << endl;
            
            if(cfgtype=="int32") {
                pJD->getInt32Value(jsonKey, paramKey, i32);
                pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
                if(idx==-1) {
                    if(ROSDEBUG) cout << "asynROSDriver create device " << devIdx << " paramInt32 " << paramKey << endl;
                    pAsyn->createParam(devIdx, paramKey.c_str(), asynParamInt32, &idx);
                    (*(*paramStore)[devIdx])[paramKey] = idx;
                }
                res = pAsyn->setIntegerParam(devIdx, idx, i32);
                if(ROSDEBUG) cout << "set paramInt32 jsonKey: " << jsonKey << ", paramKey: " << paramKey << ", value: " << i32 << endl;
            }
            else if(cfgtype=="int64") {
                pJD->getInt64Value(jsonKey, paramKey, i64);
                pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
                if(idx==-1) {
                    if(ROSDEBUG) cout << "asynROSDriver create device " << devIdx << " paramInt64 " << paramKey << endl;
                    pAsyn->createParam(devIdx, paramKey.c_str(), asynParamInt64, &idx);
                    (*(*paramStore)[devIdx])[paramKey] = idx;
                }
                res = pAsyn->setInteger64Param(devIdx, idx, i64);
                if(ROSDEBUG) cout << "set paramInt64 jsonKey: " << jsonKey << ", paramKey: " << paramKey << ", value: " << i64 << endl;
            }
            else if(cfgtype=="uint32") {
                pJD->getUint32Value(jsonKey, paramKey, ui32);
                pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
                if(idx==-1) {
                    if(ROSDEBUG) cout << "asynROSDriver create device " << devIdx << " paramUInt32 " << paramKey << endl;
                    pAsyn->createParam(devIdx, paramKey.c_str(), asynParamUInt32Digital, &idx);
                    (*(*paramStore)[devIdx])[paramKey] = idx;
                }
                res = pAsyn->setUIntDigitalParam(devIdx, idx, ui32, 0xFFFFFFFF); // valueMask 0xFFFFFFFF for all 32bits
                if(ROSDEBUG) cout << "set paramInt32 jsonKey: " << jsonKey << ", paramKey: " << paramKey << ", value: " << ui32 << endl;
            }
            else if(cfgtype=="uint64") {
                pJD->getUint64Value(jsonKey, paramKey, ui64);
                pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
                if(idx==-1) {
                    if(ROSDEBUG) cout << "asynROSDriver create device " << devIdx << " paramInt64(UInt64) " << paramKey << endl;
                    pAsyn->createParam(devIdx, paramKey.c_str(), asynParamInt64, &idx); // use Int64 for uint64_t
                    (*(*paramStore)[devIdx])[paramKey] = idx;
                }
                res = pAsyn->setInteger64Param(devIdx, idx, (int64_t)ui64);
                if(ROSDEBUG) cout << "set paramInt64 jsonKey: " << jsonKey << ", paramKey: " << paramKey << ", value: " << ui64 << endl;
            }
            else if(cfgtype=="double") {
                pJD->getDoubleValue(jsonKey, paramKey, f64);
                pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
                if(idx==-1) {
                    if(ROSDEBUG) cout << "asynROSDriver create device " << devIdx << " paramFloat64 " << paramKey << endl;
                    pAsyn->createParam(devIdx, paramKey.c_str(), asynParamFloat64, &idx);
                    (*(*paramStore)[devIdx])[paramKey] = idx;
                }
                res = pAsyn->setDoubleParam(devIdx, idx, f64);
                if(ROSDEBUG) cout << "set paramInt32 jsonKey: " << jsonKey << ", paramKey: " << paramKey << ", value: " << f64 << endl;
            }
            else if(cfgtype=="bool") {
                pJD->getBoolValue(jsonKey, paramKey, bo);
                pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
                if(idx==-1) {
                    if(ROSDEBUG) cout << "asynROSDriver create device " << devIdx << " paramInt32(Bool) " << paramKey << endl;
                    pAsyn->createParam(devIdx, paramKey.c_str(), asynParamInt32, &idx);
                    (*(*paramStore)[devIdx])[paramKey] = idx;
                }
                res = pAsyn->setIntegerParam(devIdx, idx, (int32_t)bo);
                if(ROSDEBUG) cout << "set paramInt64 jsonKey: " << jsonKey << ", paramKey: " << paramKey << ", value: " << bo << endl;
            }
            else if(cfgtype=="string") {
                pJD->getStringValue(jsonKey, paramKey, st);
                pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
                if(idx==-1) {
                    if(ROSDEBUG) cout << "asynROSDriver create device " << devIdx << " paramString " << paramKey << endl;
                    pAsyn->createParam(devIdx, paramKey.c_str(), asynParamOctet, &idx);
                    (*(*paramStore)[devIdx])[paramKey] = idx;
                }
                res = pAsyn->setStringParam(devIdx, idx, st);
                if(ROSDEBUG) cout << "set paramString jsonKey: " << jsonKey << ", paramKey: " << paramKey << ", value: " << st << endl;
            }
        }
    }
    else {
        cout << "could not load parameters from jsonKey " << jsonKey << endl;
        return -1;
    }

    return (res==asynSuccess) ? 0 : -1;
}

int configManager::unloadPara(const int &devIdx, const string &jsonKey) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    if(ROSDEBUG) cout << "configManager::unloadPara " << jsonKey << ", devIdx " << devIdx << endl;
    // actually parameters are solid in asynPortDriver so paramStore also keep them permently and do not delete anything.

    return 0;
}

int configManager::addParamString(const int &devIdx, const std::string &paramKey) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        pAsyn->createParam(devIdx, paramKey.c_str(), asynParamOctet, &idx);
        (*(*paramStore)[devIdx])[paramKey] = idx;
    }
    else {
        if(ROSDEBUG) cout << "device " << devIdx << ", param " << paramKey << " is already exsit." << endl;
        return -1;
    }

    return idx;
}
        
int configManager::setParamString(const int &devIdx, const std::string &paramKey, const std::string &value, const int &callback) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->setStringParam(devIdx, idx, value);
        if(callback==1) {
            pAsyn->callParamCallbacks(devIdx, devIdx);
        }
    }
    
    return 0;
}
        
int configManager::getParamString(const int &devIdx, const std::string &paramKey, std::string &value) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        char tv[100];
        pAsyn->getStringParam(devIdx, idx, 100, tv);
        value = tv;
    }
    
    return 0;
}
 
int configManager::addParamInt32(const int &devIdx, const std::string &paramKey) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        pAsyn->createParam(devIdx, paramKey.c_str(), asynParamInt32, &idx);
        (*(*paramStore)[devIdx])[paramKey] = idx;
    }
    else {
        cout << "device " << devIdx << ", param " << paramKey << " is already exsit." << endl;
        return -1;
    }

    return idx;
}
        
int configManager::setParamInt32(const int &devIdx, const std::string &paramKey, const int32_t &value, const int &callback) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->setIntegerParam(devIdx, idx, value);
        if(callback==1) {
            pAsyn->callParamCallbacks(devIdx, devIdx);
        }
    }

    return 0;
}
        
int configManager::getParamInt32(const int &devIdx, const std::string &paramKey, int32_t &value) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->getIntegerParam(devIdx, idx, &value);
    }

    return 0;
}
 
int configManager::addParamInt64(const int &devIdx, const std::string &paramKey) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        pAsyn->createParam(devIdx, paramKey.c_str(), asynParamInt64, &idx);
        (*(*paramStore)[devIdx])[paramKey] = idx;
    }
    else {
        cout << "device " << devIdx << ", param " << paramKey << " is already exsit." << endl;
        return -1;
    }

    return idx;
}

int configManager::setParamInt64(const int &devIdx, const std::string &paramKey, const int64_t &value, const int &callback) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->setInteger64Param(devIdx, idx, value);
        if(callback==1) {
            pAsyn->callParamCallbacks(devIdx, devIdx);
        }
    }

    return 0;
}

int configManager::getParamInt64(const int &devIdx, const std::string &paramKey, int64_t &value) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->getInteger64Param(devIdx, idx, (epicsInt64*)&value);
    }

    return 0;
}

int configManager::addParamDouble(const int &devIdx, const std::string &paramKey) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        pAsyn->createParam(devIdx, paramKey.c_str(), asynParamFloat64, &idx);
        (*(*paramStore)[devIdx])[paramKey] = idx;
    }
    else {
        cout << "device " << devIdx << ", param " << paramKey << " is already exsit." << endl;
        return -1;
    }

    return idx;
}

int configManager::setParamDouble(const int &devIdx, const std::string &paramKey, const double &value, const int &callback) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->setDoubleParam(devIdx, idx, value);
        if(callback==1) {
            pAsyn->callParamCallbacks(devIdx, devIdx);
        }
    }

    return 0;
}

int configManager::getParamDouble(const int &devIdx, const std::string &paramKey, double &value) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->getDoubleParam(devIdx, idx, &value);
    }

    return 0;
}

int configManager::addParamUInt32Digital(const int &devIdx, const std::string &paramKey) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        pAsyn->createParam(devIdx, paramKey.c_str(), asynParamUInt32Digital, &idx);
        (*(*paramStore)[devIdx])[paramKey] = idx;
    }
    else {
        cout << "device " << devIdx << ", param " << paramKey << " is already exsit." << endl;
        return -1;
    }

    return idx;
}

int configManager::setParamUInt32Digital(const int &devIdx, const std::string &paramKey, const uint32_t &value, const int &callback, const uint32_t &valueMask, const uint32_t &interruptMask) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->setUIntDigitalParam(devIdx, idx, value, valueMask, interruptMask);
        if(callback==1) {
            pAsyn->callParamCallbacks(devIdx, devIdx);
        }
    }

    return 0;
}

int configManager::getParamUInt32Digital(const int &devIdx, const std::string &paramKey, uint32_t &value, const uint32_t &valueMask) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->getUIntDigitalParam(devIdx, idx, &value, valueMask);
    }

    return 0;

}

int configManager::setParamUInt32Interrupt(const int &devIdx, const std::string &paramKey, const uint32_t &interruptMask, const int &reason) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    asynParamType type;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->getParamType(devIdx, idx, &type);
        if(type==asynParamUInt32Digital) {
            pAsyn->setUInt32DigitalInterrupt(devIdx, idx, interruptMask, interruptReason(reason));
        }
        else {
            cout << "device " << devIdx << ", param " << paramKey << " is not UInt32Digital type." << endl;
            return -1;
        }
    }

    return 0;
}

int configManager::clearParamUInt32Interrupt(const int &devIdx, const std::string &paramKey, const uint32_t &interruptMask) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    asynParamType type;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->getParamType(devIdx, idx, &type);
        if(type==asynParamUInt32Digital) {
            pAsyn->clearUInt32DigitalInterrupt(devIdx, idx, interruptMask);
        }
        else {
            cout << "device " << devIdx << ", param " << paramKey << " is not UInt32Digital type." << endl;
            return -1;
        }
    }

    return 0;
}

int configManager::getParamUInt32Interrupt(const int &devIdx, const std::string &paramKey, uint32_t &interruptMask, const int &reason) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);
    int idx;
    asynParamType type;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        pAsyn->getParamType(devIdx, idx, &type);
        if(type==asynParamUInt32Digital) {
            pAsyn->getUInt32DigitalInterrupt(devIdx, idx, &interruptMask, interruptReason(reason));
        }
        else {
            cout << "device " << devIdx << ", param " << paramKey << " is not UInt32Digital type." << endl;
            return -1;
        }
    }

    return 0;
}

int configManager::setParamAlarmStatus(const int &devIdx, const std::string &paramKey, const int &alarmStatus) {
    int paramIdx;
    getParamIdx(devIdx, paramKey, paramIdx);
    pAsyn->setParamAlarmStatus(devIdx, paramIdx, alarmStatus);
    pAsyn->callParamCallbacks(devIdx, devIdx);

    return 0;
}

int configManager::setParamAlarmSeverity(const int &devIdx, const std::string &paramKey, const int &alarmSeverity) {
    int paramIdx;
    getParamIdx(devIdx, paramKey, paramIdx);
    pAsyn->setParamAlarmSeverity(devIdx, paramIdx, alarmSeverity);
    pAsyn->callParamCallbacks(devIdx, devIdx);

    return 0;
}

int configManager::setConfig(std::string &cfg) {
    std::unique_lock<std::recursive_mutex> lock(configMutex);
    ssline.clear();
    ssline.str("");
    ssline.str(cfg);
    getline(ssline, dkey, '.');
    getline(ssline, pkey, '=');
    getline(ssline, svalue, ';');
    getline(ssline, soption, ';');
    if(ROSDEBUG) cout << "configManager:: setConfig String: deviceKey=" << dkey << ", paramKey=" << pkey << ", value=" << svalue << ", option=" << soption << endl;
 
    int devIdx, paramIdx, opIdx; // opIdx: 1-read;2-write;3-read&write;
    asynParamType paramType;
    void* ret = (void*)&cfg;
    void* paramInfo[4];
    ssline.clear();
    ssline.str("");
    ssline << dkey;
    ssline >> devIdx;
    ssline.clear();
    ssline.str("");
    ssline << soption;
    ssline >> opIdx;

    pAsyn->findParam(devIdx, pkey.c_str(), &paramIdx);
    if(paramIdx>=0) {
        if(ROSDEBUG) cout << "configManager:: setConfig device：" << devIdx << ", param " << pkey << " with paramIdx " << paramIdx << " to value: " << svalue << ", opt " << opIdx << endl;
        pAsyn->getParamType(devIdx, paramIdx, &paramType);
        if(ROSDEBUG) cout << "configManager: paramType " << paramType << endl;
        // more operations
        paramInfo[0] = (void*)&devIdx;
        paramInfo[1] = (void*)&paramIdx;
        paramInfo[2] = (void*)&svalue;
        paramInfo[3] = (void*)&opIdx;
    }
    else {
        if(ROSDEBUG) cout << "configManager:: setConfig device：" << devIdx << ", param " << pkey << " does not exist." << endl;
        return -1;
    }
    
    return 0;
}

int configManager::getParamName(const int &devIdx, const int &paramIdx, string &paramName) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    const char *tmpName;
    pAsyn->getParamName(devIdx, paramIdx, &tmpName);
    paramName = tmpName;

    return 0;
}

int configManager::getParamIdx(const int &devIdx, const string &paramName, int &paramIdx) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    pAsyn->findParam(devIdx, paramName.c_str(), &paramIdx);

    return 0;
}

int configManager::sendRBMessage(const int &devIdx, const int &paramIdx) {
    configPack cfgPack;
    cfgPack.msgType = ((long)devIdx<<32)+(long)paramIdx+1;
    cfgPack.devIdx = devIdx;
    cfgPack.paramIdx = paramIdx;
    if(msgsnd(rbQue, &cfgPack, sizeof(cfgPack)-sizeof(long), IPC_NOWAIT) < 0) {
        cout << "rbQue IPC fails to send!" << endl;
        return -1;
    }

    return 0;
}

int configManager::recieveRBMessage(int &devIdx, int &paramIdx) {
    configPack cfgPack;
    if(msgrcv(rbQue, &cfgPack, sizeof(cfgPack), ((long)devIdx<<32)+(long)paramIdx+1, 0) < 0) {// use 0 instead of IPC_NOWAIT for block return
        cout << "rbQue IPC fails to recieve!" << endl;
        return -1;
    }
    devIdx = cfgPack.devIdx;
    paramIdx = cfgPack.paramIdx;

    return 0;
}

/*
int configManager::sendROMessage(const int &addr, const int &paramIdx) {
    configPack cfgPack;
    cfgPack.msgType = ((long)addr<<32)+(long)paramIdx+1;
    cfgPack.devIdx = addr;
    cfgPack.paramIdx = paramIdx;
    if(msgsnd(roQue, &cfgPack, sizeof(cfgPack)-sizeof(long), IPC_NOWAIT) < 0) {
        cout << "roQue IPC fails to send!" << endl;
        return -1;
    }

    return 0;
}

int configManager::recieveROMessage(int &addr, int &paramIdx) {
    configPack cfgPack;
    if(msgrcv(roQue, &cfgPack, sizeof(cfgPack), ((long)addr<<32)+(long)paramIdx+1, 0) < 0) {// use 0 instead of IPC_NOWAIT for block return
        cout << "roQue IPC fails to recieve!" << endl;
        return -1;
    }
    addr = cfgPack.devIdx;
    paramIdx = cfgPack.paramIdx;

    return 0;
}
*/

int configManager::setOTF(const int &devIdx, const string &paramKey, const int &op) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);

    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        if(ROSDEBUG) cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        (*(*otfStore)[devIdx])[paramKey] = op;
        return 0;
    }
}

bool configManager::checkOTF(const int &devIdx, const string &paramKey, const int &op) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return false;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);

    int res;
    if((*otfStore)[devIdx]->find(paramKey) != (*otfStore)[devIdx]->end()) {
        res = (*(*otfStore)[devIdx])[paramKey] & op;
        return (res==op) ? true : false;
    }
    else {
        return false;
    }
}

int configManager::setRB(const int &devIdx, const string &paramKey) {
    if(devIdx <0 || devIdx>=deviceNum) {
        return -1;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);

    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);

    if(idx==-1) {
        if(ROSDEBUG) cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return -1;
    }
    else {
        // paramters in rbStore must be a subset from otfStore
        if(checkOTF(devIdx, paramKey)==true) {
            (*rbStore)[devIdx]->push_back(idx);
            return 0;
        }
        else {
            return -1;
        }
    }
}

bool configManager::checkRB(const int &devIdx, const string &paramKey) {
    if(devIdx<0 || devIdx>=deviceNum) {
        return false;
    }

    std::unique_lock<std::recursive_mutex> lock(configMutex);

    // first find out the paramIdx as rbStore key
    int idx;
    pAsyn->findParam(devIdx, paramKey.c_str(), &idx);
    if(idx==-1) {
        if(ROSDEBUG) cout << "device " << devIdx << ", param " << paramKey << " does not exsit." << endl;
        return false;
    }

    return (find((*rbStore)[devIdx]->begin(), (*rbStore)[devIdx]->end(), idx) != (*rbStore)[devIdx]->end()) ? true : false;
}

void configManager::loadConfigFile(const std::string& filePath, const std::string& deviceName) {
    // 步骤 1: 读取并解析JSON文件
    std::ifstream configFile(filePath);
    if (!configFile.is_open()) {
        throw std::runtime_error("Failed to open config file: " + filePath);
    }

    std::string content((std::istreambuf_iterator<char>(configFile)), std::istreambuf_iterator<char>());
    configFile.close();

    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseDefaultFlags>(content.c_str());

    if (doc.HasParseError()) {
        throw std::runtime_error("Failed to parse JSON file: " + filePath);
    }

    // 获取设备的根节点
    configNodePtr rootNode = getOrCreateRootNode(deviceName);
    std::cout<<"DeviceName"<<deviceName<<std::endl;
    auto& allocator = doc.GetAllocator(); // 获取分配器以备后用
    std::cout<<"" << "Loading configuration for device: " << deviceName << std::endl;
    // 步骤 2: 定义一个可重用的lambda函数，用于处理单个JSON对象
    // 这个函数包含了我们之前讨论的所有动态创建节点的逻辑
    auto processJsonObject = [&](const rapidjson::Value& obj) {
        if (!obj.IsObject()) return; // 安全检查

        if (obj.HasMember("cata") && obj["cata"].IsString()) {
            // 从对象中动态读取“cata”字段的值
            std::string categoryName = obj["cata"].GetString();
            std::cout << "Processing category: " << categoryName << std::endl;
            // 查找或创建以此值为名的节点
            configNodePtr categoryNode = rootNode->getChild(categoryName);
            if (!categoryNode) {
                categoryNode = std::make_shared<configNode>(categoryName, rootNode);
                rootNode->addChild(categoryNode);
            }

            // 遍历该对象的所有成员，并将其添加到新创建的categoryNode下
            for (auto it = obj.MemberBegin(); it != obj.MemberEnd(); ++it) {
                std::string keyName = it->name.GetString();
                if (keyName == "cata") {
                    continue; // 跳过 "cata" 字段本身
                }
               // std::cout << "Processing key: " << keyName << " in category: " << categoryName << std::endl;

                // 根据值的类型（对象/数组或其他）创建子节点
                if (it->value.IsObject() || it->value.IsArray()) {
                    configNodePtr child = std::make_shared<configNode>(keyName, categoryNode);
                    categoryNode->addChild(child);
                    // 递归调用 buildConfigTree 来构建更深层次的树
                    buildConfigTree(child, it->value, categoryName, allocator);
                } else {
                    configNodePtr leafNode = std::make_shared<configNode>(keyName, categoryNode);
                    // 注意：这里需要传入一个有效的分配器
                    leafNode->setValue(it->value, allocator);
                    categoryNode->addChild(leafNode);
                }
            }
        }
    };


    // 步骤 3: 判断JSON的根类型并调用相应的处理逻辑
    // 情况二：JSON的根是一个数组
    if (doc.IsArray()) {
        // 遍历数组中的每一个元素
        for (auto& item : doc.GetArray()) {
            // 对每个元素调用我们定义好的lambda函数
            processJsonObject(item);
        }
    } 
    // 情况一：JSON的根是一个对象
    else if (doc.IsObject()) {
        // 直接对整个文档对象调用lambda函数
        std::cout << "Processing root JSON object for device: " << deviceName << std::endl;
        processJsonObject(doc);
    }

}}
std::vector<std::string> config::configManager::getCommandList(const std::string& deviceName)const{
    std::vector<std::string> commandList;

    // 1. 根据设备名找到对应的根节点
    configNodePtr deviceRoot = getDeviceRootNode(deviceName);
    if (!deviceRoot) {
        std::cout << "未找到设备 '" << deviceName << "' 的配置。" << std::endl;
        return commandList; // 如果设备不存在，返回空列表
    }

    // 2. 遍历根节点的所有子节点（这些是 "cata" 节点，如 "Reg", "TPX-1111"）
    const auto& categoryNodes = deviceRoot->getChildren();
    for (const auto& catPair : categoryNodes) {
                if (catPair.first == "registersMap") {
            continue; 
        }
        configNodePtr categoryNode = catPair.second;

        // 3. 遍历每个 "cata" 节点下的子节点（这些是主命令节点，如 "Init"）
        const auto& commandNodes = categoryNode->getChildren();
        for (const auto& cmdPair : commandNodes) {
            configNodePtr commandNode = cmdPair.second;

            // 4. 使用 getFullPath 获取从 "cata" 开始的路径，然后手动拼接设备名
            std::string path = getFullPath(commandNode); // 例如返回 "Reg.Init"
            commandList.push_back(deviceName + "." + path);
        }
    }

    return commandList;
}
// void configManager::loadConfigFile(const std::string& filePath, const std::string& deviceName) {
//     // 步骤 1: 读取文件内容
//     std::ifstream configFile(filePath);
//     if (!configFile.is_open()) {
//         throw std::runtime_error("Failed to open config file: " + filePath);
//     }
//     std::string content((std::istreambuf_iterator<char>(configFile)), std::istreambuf_iterator<char>());
//     configFile.close();

//     // 步骤 2: 在堆上创建一个 Document 对象并解析 JSON 内容
//     auto doc = std::make_unique<rapidjson::Document>();
//     if (doc->Parse<rapidjson::kParseDefaultFlags>(content.c_str()).HasParseError()) {
//         throw std::runtime_error("Failed to parse JSON file: " + filePath);
//     }

//     // 步骤 3: 将新 Document 的所有权转移到 configManager 的持久化存储中。
//     // 这确保了 Document 对象及其分配器在函数返回后依然存活。
//     (*pJsonDocs_)[deviceName] = std::move(doc);

//     // 步骤 4: 获取对持久化 Document 及其分配器的引用
//     rapidjson::Document& persistentDoc = *(*pJsonDocs_)[deviceName];
//     rapidjson::Document::AllocatorType& allocator = persistentDoc.GetAllocator();

//     // 获取设备的根节点
//     configNodePtr rootNode = getOrCreateRootNode(deviceName);
//     std::cout << "Loading configuration for device: " << deviceName << std::endl;

//     // 这个 lambda 表达式现在会使用一个持久化的 allocator，因此是安全的
//     auto processJsonObject = [&](const rapidjson::Value& obj) {
//         if (!obj.IsObject()) return;

//         if (obj.HasMember("cata") && obj["cata"].IsString()) {
//             std::string categoryName = obj["cata"].GetString();
//             std::cout << "Processing category: " << categoryName << std::endl;
//             configNodePtr categoryNode = rootNode->getChild(categoryName);
//             if (!categoryNode) {
//                 categoryNode = std::make_shared<configNode>(categoryName, rootNode);
//                 rootNode->addChild(categoryNode);
//             }

//             for (auto it = obj.MemberBegin(); it != obj.MemberEnd(); ++it) {
//                 std::string keyName = it->name.GetString();
//                 if (keyName == "cata") {
//                     continue;
//                 }

//                 if (it->value.IsObject() || it->value.IsArray()) {
//                     configNodePtr child = std::make_shared<configNode>(keyName, categoryNode);
//                     categoryNode->addChild(child);
//                     // 传入持久化的分配器来递归构建子树
//                     buildConfigTree(child, it->value, categoryName, allocator);
//                 } else {
//                     configNodePtr leafNode = std::make_shared<configNode>(keyName, categoryNode);
//                     // 使用持久化的分配器来安全地设置节点值
//                     leafNode->setValue(it->value, allocator);
//                     categoryNode->addChild(leafNode);
//                 }
//             }
//             std::cout << "Finished processing category: " << categoryName << std::endl;
//         }
//         std::cout << "Finished processing JSON object." << std::endl;
//     };


//     // 步骤 5: 从持久化的 Document 对象开始处理 JSON
//     if (persistentDoc.IsArray()) {
//         for (auto& item : persistentDoc.GetArray()) {
//             processJsonObject(item);
//         }
//     } else if (persistentDoc.IsObject()) {
//         std::cout << "Processing root JSON object for device: " << deviceName << std::endl;
//         processJsonObject(persistentDoc);
//         std::cout << "Finished processing root JSON object." << std::endl;
//     }
//     }}
