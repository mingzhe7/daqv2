/**
 * 文件名: FieldMapper.h
 * 描述: CPU端字段映射器，实现字符串到FieldID的翻译
 */
#ifndef FIELD_MAPPER_H
#define FIELD_MAPPER_H

#include <map>
#include <string>
#include <vector>
#include "shared_field_defs.h"

/**
 * 字段映射器类 - CPU端的"翻译官"
 * 负责将用户输入的字符串翻译成GPU可理解的FieldID枚举
 */
class FieldMapper {
private:
    // 字符串到FieldID的翻译字典
    static const std::map<std::string, FieldID> name_to_id_;
    
    // 反向映射：FieldID到字符串
    static const std::map<FieldID, std::string> id_to_name_;

public:
    /**
     * 将字符串翻译为FieldID
     * @param fieldName 字段名称字符串
     * @return 对应的FieldID，如果不存在则返回FIELD_Col（默认值）
     */
    static FieldID getFieldID(const std::string& fieldName);
    
    /**
     * 将FieldID翻译为字符串
     * @param fieldID 字段ID
     * @return 对应的字符串名称
     */
    static std::string getFieldName(FieldID fieldID);
    
    /**
     * 检查字段名称是否有效
     * @param fieldName 字段名称
     * @return 如果字段存在返回true
     */
    static bool isValidField(const std::string& fieldName);
    
    /**
     * 检查字段是否可用于可视化
     * @param fieldName 字段名称
     * @return 如果字段可可视化返回true
     */
    static bool isVisualizableField(const std::string& fieldName);
    
    /**
     * 获取所有可可视化的字段列表
     * @return 可可视化字段名称的向量
     */
    static std::vector<std::string> getVisualizableFields();
    
    /**
     * 获取字段的详细信息
     * @param fieldName 字段名称
     * @return 字段信息结构，如果字段不存在则返回默认信息
     */
    static FieldInfo getFieldInfo(const std::string& fieldName);
    
    /**
     * 获取字段的数据类型
     * @param fieldName 字段名称
     * @return 字段的数据类型
     */
    static FieldType getFieldType(const std::string& fieldName);
    
    /**
     * 验证字段选择的组合是否合理
     * @param xField X轴字段名称
     * @param yField Y轴字段名称
     * @return 如果组合合理返回true
     */
    static bool isValidFieldCombination(const std::string& xField, const std::string& yField);

private:
    /**
     * 初始化映射表（内部使用）
     */
    static std::map<std::string, FieldID> initNameToIdMap();
    static std::map<FieldID, std::string> initIdToNameMap();
};

#endif // FIELD_MAPPER_H