/**
 * 文件名: FieldMapper.cpp
 * 描述: CPU端字段映射器的实现
 */
#include "FieldMapper.h"
#include <iostream>
#include <algorithm>

// 初始化静态成员变量
const std::map<std::string, FieldID> FieldMapper::name_to_id_ = FieldMapper::initNameToIdMap();
const std::map<FieldID, std::string> FieldMapper::id_to_name_ = FieldMapper::initIdToNameMap();

std::map<std::string, FieldID> FieldMapper::initNameToIdMap() {
    return {
        // 包头信息
        {"T0",           FIELD_T0},
        {"T0_sync",      FIELD_T0_sync},
        {"PID",          FIELD_PID},
        {"SID",          FIELD_SID},
        {"FEB_ID",       FIELD_FEB_ID},
        
        // 解析字段
        {"Top",          FIELD_Top},
        {"EoC",          FIELD_EoC},
        {"SPGroup",      FIELD_SPGroup},
        {"SPixel",       FIELD_SPixel},
        {"Pixel",        FIELD_Pixel},
        {"ToA",          FIELD_ToA},
        {"ufToA_start",  FIELD_ufToA_start},
        {"ufToA_stop",   FIELD_ufToA_stop},
        {"fToA_rise",    FIELD_fToA_rise},
        {"fToA_fall",    FIELD_fToA_fall},
        {"ToT",          FIELD_ToT},
        {"Pileup",       FIELD_Pileup},
        {"Col",          FIELD_Col},
        {"Row",          FIELD_Row},
        
        // Kafka数据
        {"POS",          FIELD_POS},
        {"TOF",          FIELD_TOF}
    };
}

std::map<FieldID, std::string> FieldMapper::initIdToNameMap() {
    return {
        // 包头信息
        {FIELD_T0,           "T0"},
        {FIELD_T0_sync,      "T0_sync"},
        {FIELD_PID,          "PID"},
        {FIELD_SID,          "SID"},
        {FIELD_FEB_ID,       "FEB_ID"},
        
        // 解析字段
        {FIELD_Top,          "Top"},
        {FIELD_EoC,          "EoC"},
        {FIELD_SPGroup,      "SPGroup"},
        {FIELD_SPixel,       "SPixel"},
        {FIELD_Pixel,        "Pixel"},
        {FIELD_ToA,          "ToA"},
        {FIELD_ufToA_start,  "ufToA_start"},
        {FIELD_ufToA_stop,   "ufToA_stop"},
        {FIELD_fToA_rise,    "fToA_rise"},
        {FIELD_fToA_fall,    "fToA_fall"},
        {FIELD_ToT,          "ToT"},
        {FIELD_Pileup,       "Pileup"},
        {FIELD_Col,          "Col"},
        {FIELD_Row,          "Row"},
        
        // Kafka数据
        {FIELD_POS,          "POS"},
        {FIELD_TOF,          "TOF"}
    };
}

FieldID FieldMapper::getFieldID(const std::string& fieldName) {
    auto it = name_to_id_.find(fieldName);
    if (it != name_to_id_.end()) {
        return it->second;
    }
    
    std::cerr << "Warning: Unknown field name '" << fieldName 
              << "', using default field 'Col'" << std::endl;
    return FIELD_Col; // 默认返回Col字段
}

std::string FieldMapper::getFieldName(FieldID fieldID) {
    auto it = id_to_name_.find(fieldID);
    if (it != id_to_name_.end()) {
        return it->second;
    }
    return "Col"; // 默认返回
}

bool FieldMapper::isValidField(const std::string& fieldName) {
    return name_to_id_.find(fieldName) != name_to_id_.end();
}

bool FieldMapper::isVisualizableField(const std::string& fieldName) {
    if (!isValidField(fieldName)) {
        return false;
    }
    
    FieldID id = getFieldID(fieldName);
    if (id < FIELD_COUNT) {
        return g_field_info[id].visualizable;
    }
    return false;
}

std::vector<std::string> FieldMapper::getVisualizableFields() {
    std::vector<std::string> result;
    
    for (int i = 0; i < FIELD_COUNT; ++i) {
        if (g_field_info[i].visualizable) {
            result.push_back(g_field_info[i].name);
        }
    }
    
    return result;
}

FieldInfo FieldMapper::getFieldInfo(const std::string& fieldName) {
    if (!isValidField(fieldName)) {
        // 返回默认字段信息
        return {"Unknown", false, "Unknown field", ""};
    }
    
    FieldID id = getFieldID(fieldName);
    if (id < FIELD_COUNT) {
        return g_field_info[id];
    }
    
    return {"Unknown", false, "Invalid field", ""};
}

FieldType FieldMapper::getFieldType(const std::string& fieldName) {
    if (!isValidField(fieldName)) {
        return TYPE_FLOAT; // 默认类型
    }
    
    FieldID id = getFieldID(fieldName);
    if (id < FIELD_COUNT) {
        return g_field_types[id];
    }
    
    return TYPE_FLOAT;
}

bool FieldMapper::isValidFieldCombination(const std::string& xField, const std::string& yField) {
    // 检查两个字段都是可可视化的
    if (!isVisualizableField(xField) || !isVisualizableField(yField)) {
        return false;
    }
    
    // 可以添加更多的组合验证逻辑
    // 例如：某些字段组合可能没有意义
    
    return true;
}