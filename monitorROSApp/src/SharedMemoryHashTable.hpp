#include <cuda_runtime.h>

/**
 * @brief 一个通用的、基于共享内存的、线程安全的哈希表。
 * * @tparam KeyType 键的数据类型 (例如 int, long long)。
 * @tparam ValueType 值的数据类型 (例如 int, float)。
 * @tparam TableSize 哈希表的容量（槽位数）。
 * @tparam EmptyKey 一个特殊的键值，用于表示一个槽位是空的。
 */
template<typename KeyType, typename ValueType, int TableSize, KeyType EmptyKey>
class SharedMemoryHashTable {
private:
    // 哈希表条目的内部结构
    struct KeyValuePair {
        KeyType key;
        ValueType value;
    };

    // 哈希表的存储数组，它将被放置在共享内存中
    KeyValuePair table[TableSize];

public:
    /**
     * @brief 并行初始化哈希表。
     * 块内的所有线程必须共同调用此函数。
     */
    __device__ void init() {
        // 每个线程负责初始化一部分槽位
        for (int i = threadIdx.x; i < TableSize; i += blockDim.x) {
            table[i].key = EmptyKey;
            table[i].value = static_cast<ValueType>(0);
        }
    }

    /**
     * @brief 原子地向哈希表中插入一个键，或累加一个已存在键的值。
     * @param key 要插入或更新的键。
     * @param value 要累加的值。
     * @return 如果操作成功则返回 true，如果哈希表已满则返回 false。
     */
    __device__ bool insertOrAdd(KeyType key, ValueType value) {
        // 1. 计算初始哈希位置
        int hash_idx = static_cast<unsigned int>(key) % TableSize;

        // 2. 线性探测寻找可用的槽位
        for (int i = 0; i < TableSize; ++i) {
            int current_idx = (hash_idx + i) % TableSize;

            // 尝试原子地将一个空槽位(EmptyKey)用我们的key占据
            KeyType old_key = atomicCAS(&table[current_idx].key, EmptyKey, key);

            // 2a. 如果槽位原本为空(old_key == EmptyKey)，或者槽位已被相同的key占据
            if (old_key == EmptyKey || old_key == key) {
                // 成功为该key 확보了位置，现在可以安全地进行原子累加
                atomicAdd(&table[current_idx].value, value);
                return true; // 操作成功
            }
            // 2b. 如果槽位被其他key占据，继续线性探测下一个槽位
        }
        
        // 循环结束仍未找到位置，说明哈希表已满
        return false;
    }
    
    /**
     * @brief 获取指定索引处的哈希条目（用于迭代）。
     * @param index 要访问的哈希表槽位索引。
     * @return 对该条目的常量引用。
     */
    __device__ const KeyValuePair& getEntry(int index) const {
        return table[index];
    }
    
    /**
     * @brief 检查一个键是否为空键。
     * @param key 要检查的键。
     * @return 如果是空键则返回 true。
     */
    __device__ static bool isKeyEmpty(const KeyType& key) {
        return key == EmptyKey;
    }
};