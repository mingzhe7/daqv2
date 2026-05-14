#ifndef GPU_DATA_UTILS_HPP
#define GPU_DATA_UTILS_HPP

#include <cuda_runtime.h>
#include "shared_field_defs.h" // For ParsedData and FieldID

/**
 * @class GpuDataUtils
 * @brief 一个静态工具类，提供在GPU设备端运行的辅助函数。
 * * 所有函数都是 static __device__ inline，可以直接通过类名调用，
 * 并且会被编译器内联以获得最高性能。
 */
class GpuDataUtils {
public:
    /**
     * @brief 根据字段ID从ParsedData结构中提取数值。
     */
    static __device__ inline float getFieldValue(const ParsedData& pd, FieldID field_id) {
        switch (field_id) {
            case FIELD_T0:          return static_cast<float>(pd.T0 & 0xFFFFFFFF);
            case FIELD_T0_sync:     return static_cast<float>(pd.T0_sync & 0xFFFFFFFF);
            case FIELD_PID:         return static_cast<float>(pd.PID & 0xFFFFFFFF);
            case FIELD_SID:         return static_cast<float>(pd.SID);
            case FIELD_FEB_ID:      return static_cast<float>(pd.FEB_ID);
            case FIELD_TPX4_ID:     return static_cast<float>(pd.TPX4_ID);
            case FIELD_Top:         return pd.Top ? 1.0f : 0.0f;
            case FIELD_EoC:         return static_cast<float>(pd.EoC);
            case FIELD_SPGroup:     return static_cast<float>(pd.SPGroup);
            case FIELD_SPixel:      return static_cast<float>(pd.SPixel);
            case FIELD_Pixel:       return static_cast<float>(pd.Pixel);
            case FIELD_ToA:         return static_cast<float>(pd.ToA);
            case FIELD_ufToA_start: return static_cast<float>(pd.ufToA_start);
            case FIELD_ufToA_stop:  return static_cast<float>(pd.ufToA_stop);
            case FIELD_fToA_rise:   return static_cast<float>(pd.fToA_rise);
            case FIELD_fToA_fall:   return static_cast<float>(pd.fToA_fall);
            case FIELD_ToT:         return static_cast<float>(pd.ToT);
            case FIELD_Pileup:      return pd.Pileup ? 1.0f : 0.0f;
            case FIELD_Col:         return static_cast<float>(pd.Col);
            case FIELD_Row:         return static_cast<float>(pd.Row);
            case FIELD_POS:         return static_cast<float>(pd.POS);
            case FIELD_TOF:         return static_cast<float>(pd.TOF);
            default:                return 0.0f;
        }
    }

    /**
     * @brief 将二维坐标打包成一个64位长整型键。
     */
    static __device__ inline long long pack_key_2d(int x, int y) {
        return (static_cast<long long>(y) << 32) | static_cast<unsigned int>(x);
    }

    /**
     * @brief 将三维坐标打包成一个64位长整型键。
     */
    static __device__ inline long long pack_key_3d(int x, int y, int z) {
        long long packed = static_cast<long long>(z) << 40;
        packed |= (static_cast<long long>(y) << 20);
        packed |= static_cast<unsigned int>(x);
        return packed;
    }

    /**
     * @brief 从64位键中解包出二维坐标。
     */
    static __device__ inline void unpack_key_2d(long long key, int& x, int& y) {
        x = static_cast<int>(key & 0xFFFFFFFF);
        y = static_cast<int>(key >> 32);
    }

    /**
     * @brief 从64位键中解包出三维坐标。
     */
    static __device__ inline void unpack_key_3d(long long key, int& x, int& y, int& z) {
        x = static_cast<int>(key & 0xFFFFF);
        y = static_cast<int>((key >> 20) & 0xFFFFF);
        z = static_cast<int>(key >> 40);
    }
    
    /**
     * @brief 判断一个ParsedData结构是否所有成员都为零。
     */
    static __device__ inline bool isAllZeroDevice(const ParsedData& data) {
        const unsigned int* p = reinterpret_cast<const unsigned int*>(&data);
        constexpr int num_chunks = sizeof(ParsedData) / sizeof(unsigned int);
        for (int i = 0; i < num_chunks; ++i) {
            if (p[i] != 0) return false;
        }
        if constexpr (sizeof(ParsedData) % sizeof(unsigned int) != 0) {
            const unsigned char* pc = reinterpret_cast<const unsigned char*>(&p[num_chunks]);
            for (int i = 0; i < sizeof(ParsedData) % sizeof(unsigned int); ++i) {
                if (pc[i] != 0) return false;
            }
        }
        return true;
    }
};

#endif // GPU_DATA_UTILS_HPP