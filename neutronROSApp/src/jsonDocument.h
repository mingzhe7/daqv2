/**
 *  Filename: jsonDocument.h
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#ifndef jsonDocument_h
#define jsonDocument_h 1

#include <string>
#include <map>

#include "rapidjson/document.h"     // rapidjson's DOM-style API

class jsonDocument {
    public:
        typedef std::map<std::string, std::string> CONFIGMAP;
        jsonDocument();
        ~jsonDocument();

        int create(const std::string &jk, const std::string &jf, std::map< std::string, CONFIGMAP* > *jsonStore);
        int release(const std::string &jk, std::map<std::string, CONFIGMAP*> *jsonStore);

        int getInt32Value(const std::string &jk, const std::string &key, int32_t &result);
        int setInt32Value(const std::string &jk, const std::string &key, const int32_t &value);
        int getInt64Value(const std::string &jk, const std::string &key, int64_t &result);
        int setInt64Value(const std::string &jk, const std::string &key, const int64_t &value);
        int getUint32Value(const std::string &jk, const std::string &key, uint32_t &result);
        int setUint32Value(const std::string &jk, const std::string &key, const uint32_t &value);
        int getUint64Value(const std::string &jk, const std::string &key, uint64_t &result);
        int setUint64Value(const std::string &jk, const std::string &key, const uint64_t &value);
        int getDoubleValue(const std::string &jk, const std::string &key, double &result);
        int setDoubleValue(const std::string &jk, const std::string &key, const double &value);
        int getBoolValue(const std::string &jk, const std::string &key, bool &result);
        int setBoolValue(const std::string &jk, const std::string &key, const bool &value);
        int getStringValue(const std::string &jk, const std::string &key, std::string &result);
        int setStringValue(const std::string &jk, const std::string &key, const std::string &value);

        int update(const std::string &jk);

    private:
        std::string subKey, tmpValue;
        std::map<std::string, std::string> *fileMap; // jsonKey, filePath
        std::map<std::string, rapidjson::Document*> *jsonMap; // jsonKey, Document
};

#endif
