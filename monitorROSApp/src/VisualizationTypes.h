/**
 * @file VisualizationTypes.h
 * @brief 可视化类型定义 - 避免循环依赖
 */

#ifndef VISUALIZATION_TYPES_H
#define VISUALIZATION_TYPES_H

// 可视化模式枚举
enum class VisualizationMode {
    D1 = 1,  // 1D模式：单维度投影/直方图 (例如: 只选择Col)
    D2 = 2,  // 2D模式：二维热力图 (例如: Col-Row, Col-ToA)
    D3 = 3   // 3D模式：三维体积渲染 (例如: Col-Row-TOF)
};

#endif // VISUALIZATION_TYPES_H