/**
 * @file PVRecordWithCallback.cpp
 * @brief Implementation of PVRecordWithCallback
 */

#include "PVRecordWithCallback.h"
#include <iostream>

namespace epics { namespace pvDatabase {

PVRecordWithCallback::shared_pointer PVRecordWithCallback::create(
    std::string const & recordName,
    epics::pvData::PVStructurePtr const & pvStructure,
    ProcessCallback callback)
{
    std::cout << "[PVRecordWithCallback] Creating PVRecord: " << recordName << std::endl;
    
    // 步骤 1: 创建对象并包装成 shared_ptr
    // 注意：必须使用 new + shared_ptr 构造，而不是 make_shared
    // 因为构造函数是私有的
    shared_pointer record(new PVRecordWithCallback(recordName, pvStructure));
    
    std::cout << "[PVRecordWithCallback] Object created: " << record.get() << std::endl;
    
    // 步骤 2: 现在对象已经被 shared_ptr 管理，可以调用 initPVRecord()
    // 这会初始化内部的 PVRecordStructure
    std::cout << "[PVRecordWithCallback] Calling initPVRecord()..." << std::endl;
    try {
        record->initPVRecord();
        std::cout << "[PVRecordWithCallback] initPVRecord() completed" << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "[PVRecordWithCallback] ERROR in initPVRecord(): " << e.what() << std::endl;
        return shared_pointer();
    }
    
    // 步骤 3: 验证 PVRecordStructure 是否正确初始化
    auto pvRecordStructure = record->getPVRecordStructure();
    std::cout << "[PVRecordWithCallback] PVRecordStructure: " << pvRecordStructure.get() << std::endl;
    
    if (!pvRecordStructure) {
        std::cerr << "[PVRecordWithCallback] ERROR: PVRecordStructure is NULL after initPVRecord()!" << std::endl;
        return shared_pointer();
    }
    
    // 步骤 4: 设置回调函数
    if (callback) {
        record->m_callback = callback;
        std::cout << "[PVRecordWithCallback] Callback registered" << std::endl;
    }
    
    std::cout << "[PVRecordWithCallback] Successfully created: " << recordName << std::endl;
    return record;
}

void PVRecordWithCallback::process()
{
    std::cout << "[PVRecordWithCallback::process] Called for " << getRecordName() << std::endl;
    
    // 调用用户注册的回调
    if (m_callback) {
        try {
            m_callback(*this);
        } catch (const std::exception& e) {
            std::cerr << "[PVRecordWithCallback] Exception in process callback: " << e.what() << std::endl;
        }
    } else {
        std::cout << "[PVRecordWithCallback::process] No callback registered" << std::endl;
    }
}

}} // namespace epics::pvDatabase

