/**
 * @file PVRecordWithCallback.h
 * @brief PVRecord wrapper with proper initialization and callback support
 * 
 * 解决 PVRecord 的 shared_from_this() 初始化问题
 */

#ifndef PVRECORD_WITH_CALLBACK_H
#define PVRECORD_WITH_CALLBACK_H

#include <pv/pvDatabase.h>
#include <functional>

namespace epics { namespace pvDatabase {

/**
 * @brief PVRecord 包装类，支持自定义 process 回调
 * 
 * 正确处理 PVRecord 的初始化顺序：
 * 1. 创建 shared_ptr
 * 2. 调用 initPVRecord() 初始化 PVRecordStructure
 * 3. 注册自定义回调
 */
class PVRecordWithCallback : public PVRecord {
public:
    typedef std::tr1::shared_ptr<PVRecordWithCallback> shared_pointer;
    typedef std::function<void(PVRecordWithCallback&)> ProcessCallback;
    
    /**
     * @brief 创建 PVRecord with callback
     * @param recordName PV 名称
     * @param pvStructure PV 结构
     * @param callback process 回调函数
     * @return shared_ptr to the record
     */
    static shared_pointer create(
        std::string const & recordName,
        epics::pvData::PVStructurePtr const & pvStructure,
        ProcessCallback callback = ProcessCallback()
    );
    
    virtual ~PVRecordWithCallback() {}
    
    /**
     * @brief process 方法，会调用注册的回调
     */
    virtual void process() override;
    
    /**
     * @brief 设置 process 回调
     */
    void setProcessCallback(ProcessCallback callback) {
        m_callback = callback;
    }
    
    /**
     * @brief 获取 PVStructure 中的字段
     */
    template<typename T>
    std::tr1::shared_ptr<T> getField(const std::string& fieldName) {
        return getPVStructure()->getSubField<T>(fieldName);
    }

private:
    /**
     * @brief 私有构造函数，强制使用 create() 方法
     */
    PVRecordWithCallback(
        std::string const & recordName,
        epics::pvData::PVStructurePtr const & pvStructure
    ) : PVRecord(recordName, pvStructure) {}
    
    ProcessCallback m_callback;
};

}} // namespace epics::pvDatabase

#endif // PVRECORD_WITH_CALLBACK_H

