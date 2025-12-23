/**
 *  Filename: jsonDocument.c
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#include <iostream>
#include <fstream>

#include "jsonDocument.h"
#include "rapidjson/prettywriter.h" // for stringify JSON
#include "rapidjson/stringbuffer.h"
//#include "rapidjson/filestream.h"
#include "rapidjson/filereadstream.h"
#include "rapidjson/filewritestream.h"


static const char* kTypeNames[] = {"Null", "False", "True", "Object", "Array", "String", "Number"};

using namespace rapidjson;
using namespace std;

jsonDocument::jsonDocument() {
    fileMap = new map<string, string>;
    jsonMap = new map<string, rapidjson::Document*>();
}
        
jsonDocument::~jsonDocument() {
    delete jsonMap;
    delete fileMap;
}

int jsonDocument::create(const std::string &jk, const std::string &jf, std::map<std::string, CONFIGMAP*> *jsonStore) {

    if(fileMap->find(jk)!=fileMap->end() || jsonMap->find(jk)!=jsonMap->end() || jsonStore->find(jk)!=jsonStore->end()) {
        cout << "jsonDocument: jsonKey " << jk << " has already exist." << endl;
        return -1;
    }

    (*fileMap)[jk] = jf;
    FILE* fp = fopen(jf.c_str(), "r"); // non-Windows use "r"
    char* readBuffer =  new char[16384];
    FileReadStream rs(fp, readBuffer, sizeof(readBuffer)); 
    Document *document = new Document;
    (*jsonMap)[jk] = document;
    document->ParseStream(rs);

    (*jsonStore)[jk] = new CONFIGMAP ();
    int res=0;
    for(Value::ConstMemberIterator itr=document->MemberBegin(); itr!=document->MemberEnd(); itr++) {
        subKey = itr->name.GetString();
        //cout << "adding subKey " << subKey << " with valye type " << itr->value.GetType() << endl;
        //(*(*jsonStore)[jk])[subKey] = itr->value.GetType();
        
        if(itr->value.IsInt()) {
            (*(*jsonStore)[jk])[subKey] = "int32";
        }
        else if(itr->value.IsInt64()) {
            (*(*jsonStore)[jk])[subKey] = "int64";
        }
        //else if(itr->value.IsUint()) {
        //    (*(*jsonStore)[jk])[subKey] = "uint32";
        //}
        //else if(itr->value.IsUint64()) {
        //    (*(*jsonStore)[jk])[subKey] = "uint64";
        //}
        else if(itr->value.IsDouble()) {
            (*(*jsonStore)[jk])[subKey] = "float64";
        }
        else if(itr->value.IsBool()) {
            (*(*jsonStore)[jk])[subKey] = "bool";
        }
        else if(itr->value.IsString()) {
            (*(*jsonStore)[jk])[subKey] = "string";
        }
    }

    delete [] readBuffer;
    if(res == -1) {
        delete (*jsonStore)[jk];
        jsonStore->erase(jk);
        delete document;
        jsonMap->erase(jk);
        fileMap->erase(jk);
    }
    return res;
}
        
int jsonDocument::release(const std::string &jk, std::map<std::string, CONFIGMAP*> *jsonStore) {
    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end() || jsonStore->find(jk)==jsonStore->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    fileMap->erase(jk);

    Document *document= (*jsonMap)[jk];
    delete document;
    jsonMap->erase(jk);

    delete (*jsonStore)[jk];
    jsonStore->erase(jk);

    return 0;
}

int jsonDocument::getInt32Value(const std::string &jk, const std::string &key, int32_t &value) {

    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        //cout << "json Document key: " << itr->name.GetString() << endl;
        if(itr->value.IsInt()) {
            res = 0;
            value = itr->value.GetInt();
            //cout << "json Document get int32: " << value << endl;
        }
    }
    return res;
}

int jsonDocument::setInt32Value(const std::string &jk, const std::string &key, const int32_t &value) {
    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        if(itr->value.IsInt()) {
            res = 0;
            //itr->value.SetInt(value); //itr->value refers to a const Value
            (*document)[key.c_str()] = value; // short cut for Value(int);
        }
    }

    return res;
}
 
int jsonDocument::getInt64Value(const std::string &jk, const std::string &key, int64_t &value) {

    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        //cout << "json Document key: " << itr->name.GetString() << endl;
        if(itr->value.IsInt64()) {
            res = 0;
            value = itr->value.GetInt64();
            //cout << "json Document get int64: " << value << endl;
        }
    }

    return res;
}

int jsonDocument::setInt64Value(const std::string &jk, const std::string &key, const int64_t &value) {
    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        if(itr->value.IsInt64()) {
            res = 0;
            //itr->value.SetInt64(value); //itr->value refers to a const Value
            (*document)[key.c_str()] = value; // short cut for Value(int);
        }
    }

    return res;
}

int jsonDocument::getUint32Value(const std::string &jk, const std::string &key, uint32_t &value) {

    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        //cout << "json Document key: " << itr->name.GetString() << endl;
        if(itr->value.IsUint()) {
            res = 0;
            value = itr->value.GetUint();
            //cout << "json Document get uint32: " << value << endl;
        }
    }

    return res;
}

int jsonDocument::setUint32Value(const std::string &jk, const std::string &key, const uint32_t &value) {
    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        if(itr->value.IsUint()) {
            res = 0;
            //itr->value.SetInt(value); //itr->value refers to a const Value
            (*document)[key.c_str()] = value; // short cut for Value(int);
        }
    }

    return res;
}

int jsonDocument::getUint64Value(const std::string &jk, const std::string &key, uint64_t &value) {

    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        //cout << "json Document key: " << itr->name.GetString() << endl;
        if(itr->value.IsUint64()) {
            res = 0;
            value = itr->value.GetUint64();
            //cout << "json Document get uint64: " << value << endl;
        }
    }

    return res;
}

int jsonDocument::setUint64Value(const std::string &jk, const std::string &key, const uint64_t &value) {
    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        if(itr->value.IsUint64()) {
            res = 0;
            //itr->value.SetInt(value); //itr->value refers to a const Value
            (*document)[key.c_str()] = value; // short cut for Value(int);
        }
    }

    return res;
}

int jsonDocument::getDoubleValue(const std::string &jk, const std::string &key, double &value) {

    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        //cout << "json Document key: " << itr->name.GetString() << endl;
        if(itr->value.IsDouble()) {
            res = 0;
            value = itr->value.GetDouble();
            //cout << "json Document get float64: " << value << endl;
        }
    }

    return res;
}

int jsonDocument::setDoubleValue(const std::string &jk, const std::string &key, const double &value) {
    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        if(itr->value.IsDouble()) {
            res = 0;
            //itr->value.SetInt(value); //itr->value refers to a const Value
            (*document)[key.c_str()] = value; // short cut for Value(int);
        }
    }

    return res;
}

int jsonDocument::getBoolValue(const std::string &jk, const std::string &key, bool &value) {

    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        //cout << "json Document key: " << itr->name.GetString() << endl;
        if(itr->value.IsBool()) {
            res = 0;
            value = itr->value.GetBool();
            //cout << "json Document get bool: " << value << endl;
        }
    }

    return res;
}

int jsonDocument::setBoolValue(const std::string &jk, const std::string &key, const bool &value) {
    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        if(itr->value.IsBool()) {
            res = 0;
            //itr->value.SetInt(value); //itr->value refers to a const Value
            (*document)[key.c_str()] = value; // short cut for Value(int);
        }
    }

    return res;
}

int jsonDocument::getStringValue(const std::string &jk, const std::string &key, string &value) {

    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        //cout << "json Document key: " << itr->name.GetString() << endl;
        if(itr->value.IsString()) {
            res = 0;
            value = itr->value.GetString();
            //cout << "json Document get string: " << value << endl;
        }
    }

    return res;
}

int jsonDocument::setStringValue(const std::string &jk, const std::string &key, const string &value) {
    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    Document *document= (*jsonMap)[jk];
    Document::AllocatorType& allocator = document->GetAllocator();
    int res=-1;
    rapidjson::Value::ConstMemberIterator itr = document->FindMember(key.c_str());
    if(itr != document->MemberEnd()) {
        if(itr->value.IsString()) {
            res = 0;
            //itr->value.SetInt(value); //itr->value refers to a const Value
            (*document)[key.c_str()].SetString(value.c_str(), value.length(), allocator); // short cut for Value(string);
        }
    }

    return res;
}
 
int jsonDocument::update(const std::string &jk) {

    if(fileMap->find(jk)==fileMap->end() || jsonMap->find(jk)==jsonMap->end()) {
        cout << "jsonDocument: jsonKey " << jk << " does not exist." << endl;
        return -1;
    }

    FILE* fp = fopen((*fileMap)[jk].c_str(), "w");
    char* writeBuffer =  new char[16384];
    FileWriteStream ws(fp, writeBuffer, sizeof(writeBuffer));
    PrettyWriter<FileWriteStream> writer(ws);
    (*jsonMap)[jk]->Accept(writer);
    fclose(fp);
    delete [] writeBuffer;

    //StringBuffer jsonBuffer;
    //PrettyWriter<StringBuffer> writer(jsonBuffer);
    //(*jsonMap)[jk]->Accept(writer);
    //ofstream fout((*fileMap)[jk]);
    //fout << returnbuffer.GetString();
    //fout.close();

    return 0;
}
