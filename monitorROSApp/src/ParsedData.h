/**
 * @file ParsedData.h
 * @brief 定义解析后的数据结构 ParsedData
 * @author Generated from cudaRingPD.h refactoring
 * @date 2025-09-24
 * 
 * 该文件包含了中子探测器数据处理中使用的核心数据结构 ParsedData。
 * 该结构体包含了从原始硬件数据中解析出的所有字段信息。
 */

#ifndef PARSED_DATA_H
#define PARSED_DATA_H

#include <cstdint>

/**
 * @brief 解析后的数据结构
 * 
 * 该结构体包含了从中子探测器原始数据中解析出的所有信息，
 * 包括包头信息、时间戳、位置信息、物理测量值等。
 */
struct ParsedData {
    // --- 包头信息 ---
    uint64_t T0;           ///< 时间戳 T0
    uint64_t T0_sync;      ///< 同步时间戳
    uint64_t PID;          ///< 包ID (Packet ID)
    uint16_t SID;          ///< 序列ID (Sequence ID)
    uint8_t  FEB_ID;       ///< 前端板ID (Front End Board ID)
    uint8_t  TPX4_ID;      ///< TPX4芯片编号 (0~3)

    // --- 解析字段 ---
    bool      Top;         ///< 顶部标志
    uint8_t   EoC;         ///< End of Cluster 标志
    uint8_t   SPGroup;     ///< Super Pixel Group
    uint8_t   SPixel;      ///< Super Pixel
    uint8_t   Pixel;       ///< 像素编号
    uint16_t  ToA;         ///< Time of Arrival (到达时间)
    uint8_t   ufToA_start; ///< 细时间戳起始
    uint8_t   ufToA_stop;  ///< 细时间戳结束
    uint8_t   fToA_rise;   ///< 上升沿细时间戳
    uint8_t   fToA_fall;   ///< 下降沿细时间戳
    uint16_t  ToT;         ///< Time over Threshold (脉冲宽度)
    bool      Pileup;      ///< 堆积标志
    int       Col;         ///< 列坐标
    int       Row;         ///< 行坐标

    // --- 传入kafka所需的数据 ---
    int       POS;         ///< 探测器上的绝对位置
    int       TOF;         ///< Time Of Flight (飞行时间)

    /**
     * @brief 默认构造函数
     */
    ParsedData() = default;

    /**
     * @brief 拷贝构造函数
     */
    ParsedData(const ParsedData&) = default;

    /**
     * @brief 赋值运算符
     */
    ParsedData& operator=(const ParsedData&) = default;

    /**
     * @brief 移动构造函数
     */
    ParsedData(ParsedData&&) = default;

    /**
     * @brief 移动赋值运算符
     */
    ParsedData& operator=(ParsedData&&) = default;

    /**
     * @brief 析构函数
     */
    ~ParsedData() = default;
};

#endif // PARSED_DATA_H