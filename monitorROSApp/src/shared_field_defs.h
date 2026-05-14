/**
 * 文件名: shared_field_defs.h
 * 描述: CPU和GPU共享的字段定义，用于动态字段访问
 * 作者: Generated for dynamic field access
 */
#ifndef SHARED_FIELD_DEFS_H
#define SHARED_FIELD_DEFS_H

#include "ParsedData.h"

/**
 * 字段ID枚举 - ParsedData成员的标识符
 * 每个枚举值对应ParsedData结构中的一个成员
 */
enum FieldID {
    // --- 包头信息 ---
    FIELD_T0 = 0,           // 时间戳 T0
    FIELD_T0_sync = 1,      // 同步时间戳
    FIELD_PID = 2,          // 包ID
    FIELD_SID = 3,          // 序列ID
    FIELD_FEB_ID = 4,       // 前端板ID
    FIELD_TPX4_ID = 5,      // TPX4芯片编号 (0~3)

    // --- 解析字段 ---
    FIELD_Top = 6,          // 顶部标志
    FIELD_EoC = 7,          // End of Cluster 标志
    FIELD_SPGroup = 8,      // Super Pixel Group
    FIELD_SPixel = 9,       // Super Pixel
    FIELD_Pixel = 10,       // 像素编号
    FIELD_ToA = 11,         // Time of Arrival (到达时间)
    FIELD_ufToA_start = 12, // 细时间戳起始
    FIELD_ufToA_stop = 13,  // 细时间戳结束
    FIELD_fToA_rise = 14,   // 上升沿细时间戳
    FIELD_fToA_fall = 15,   // 下降沿细时间戳
    FIELD_ToT = 16,         // Time over Threshold (脉冲宽度)
    FIELD_Pileup = 17,      // 堆积标志
    FIELD_Col = 18,         // 列坐标
    FIELD_Row = 19,         // 行坐标

    // --- Kafka数据 ---
    FIELD_POS = 20,         // 探测器上的绝对位置
    FIELD_TOF = 21,         // Time Of Flight (飞行时间)
    
    FIELD_COUNT             // 字段总数（用于数组大小）
};

/**
 * 字段信息结构 - 描述每个字段的属性
 */
struct FieldInfo {
    const char* name;         // 字段名称
    bool visualizable;        // 是否可用于可视化
    const char* description;  // 字段描述
    const char* unit;         // 单位
};

// 编译时字段信息表（只在CPU端编译）
#ifndef __CUDA_ARCH__
static const FieldInfo g_field_info[FIELD_COUNT] = {
    // 包头信息
    {"T0",           false, "Timestamp T0",                    "tick"},
    {"T0_sync",      false, "Sync timestamp",                 "tick"},
    {"PID",          false, "Packet ID",                      "id"},
    {"SID",          false, "Sequence ID",                    "id"},
    {"FEB_ID",       false, "Front End Board ID",             "id"},
    {"TPX4_ID",      false, "TPX4 Chip ID",                   "id"},

    // 解析字段
    {"Top",          false, "Top flag",                       "bool"},
    {"EoC",          false, "End of Cluster",                 "code"},
    {"SPGroup",      false, "Super Pixel Group",              "id"},
    {"SPixel",       false, "Super Pixel",                    "id"},
    {"Pixel",        false, "Pixel number",                   "id"},
    {"ToA",          true,  "Time of Arrival",                "tick"},
    {"ufToA_start",  false, "Fine timestamp start",           "tick"},
    {"ufToA_stop",   false, "Fine timestamp stop",            "tick"},
    {"fToA_rise",    false, "Rising edge fine timestamp",     "tick"},
    {"fToA_fall",    false, "Falling edge fine timestamp",    "tick"},
    {"ToT",          true,  "Time over Threshold",            "tick"},
    {"Pileup",       false, "Pileup flag",                    "bool"},
    {"Col",          true,  "Column position",                "pixel"},
    {"Row",          true,  "Row position",                   "pixel"},
    
    // Kafka数据
    {"POS",          true,  "Absolute position on detector",  "position"},
    {"TOF",          true,  "Time Of Flight",                 "ns"}
};
#endif

/**
 * 获取字段的数据类型信息
 */
enum FieldType {
    TYPE_FLOAT,
    TYPE_INT,
    TYPE_UINT8,
    TYPE_UINT16,
    TYPE_UINT32,
    TYPE_UINT64,
    TYPE_BOOL
};

// 字段类型映射（只在CPU端编译）
#ifndef __CUDA_ARCH__
static const FieldType g_field_types[FIELD_COUNT] = {
    // 包头信息
    TYPE_UINT64,  // T0
    TYPE_UINT64,  // T0_sync
    TYPE_UINT64,  // PID
    TYPE_UINT16,  // SID
    TYPE_UINT8,   // FEB_ID
    TYPE_UINT8,   // TPX4_ID

    // 解析字段
    TYPE_BOOL,    // Top
    TYPE_UINT8,   // EoC
    TYPE_UINT8,   // SPGroup
    TYPE_UINT8,   // SPixel
    TYPE_UINT8,   // Pixel
    TYPE_UINT16,  // ToA
    TYPE_UINT8,   // ufToA_start
    TYPE_UINT8,   // ufToA_stop
    TYPE_UINT8,   // fToA_rise
    TYPE_UINT8,   // fToA_fall
    TYPE_UINT16,  // ToT
    TYPE_BOOL,    // Pileup
    TYPE_INT,     // Col
    TYPE_INT,     // Row
    
    // Kafka数据
    TYPE_INT,     // POS
    TYPE_INT      // TOF
};
#endif

#endif // SHARED_FIELD_DEFS_H