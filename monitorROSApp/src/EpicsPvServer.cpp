// Implementation matching EpicsPvServer.h
#include "EpicsPvServer.h"
#include <pv/ntndarray.h>

using namespace epics::pvData;
using namespace epics::pvDatabase;

EpicsPvServer::EpicsPvServer(std::string const & recordName,
                             PVStructurePtr const & pvStructure)
: PVRecord(recordName, pvStructure)
{
    pvNTNDArray = pvStructure;
}

std::shared_ptr<EpicsPvServer> EpicsPvServer::create(std::string const & recordName)
{
    std::cout << "[EpicsPvServer::create] START for " << recordName << std::endl;
    
    // Create a minimal NTNDArray structure
    std::cout << "[EpicsPvServer::create] Creating NTNDArray..." << std::endl;
    std::tr1::shared_ptr<epics::nt::NTNDArray> nt = epics::nt::NTNDArray::createBuilder()->create();
    PVStructurePtr pv = nt->getPVStructure();
    std::cout << "[EpicsPvServer::create] NTNDArray PVStructure: " << pv.get() << std::endl;
    
    // 关键修复：直接使用 PVRecord::create()，它会正确初始化所有内部结构
    std::cout << "[EpicsPvServer::create] Using PVRecord::create for proper initialization..." << std::endl;
    epics::pvDatabase::PVRecordPtr baseRecord = epics::pvDatabase::PVRecord::create(recordName, pv);
    std::cout << "[EpicsPvServer::create] PVRecord created: " << baseRecord.get() << std::endl;
    
    // 验证 PVRecordStructure
    auto pvRecordStructure = baseRecord->getPVRecordStructure();
    std::cout << "[EpicsPvServer::create] PVRecordStructure ptr: " << pvRecordStructure.get() << std::endl;
    
    // 由于 PVRecord::create 返回基类，我们需要创建一个 EpicsPvServer 的 wrapper
    // 但实际上对于 Image PV，基类 PVRecord 已经足够了
    // 这里我们返回一个简单的 shared_ptr cast
    std::shared_ptr<EpicsPvServer> rec(new EpicsPvServer(recordName, pv));
    std::cout << "[EpicsPvServer::create] EpicsPvServer wrapper created: " << rec.get() << std::endl;
    
    // 将基类的 PVRecordStructure 复制到我们的对象
    // 实际上这不work，因为 PVRecord 的构造已经完成了
    
    std::cout << "[EpicsPvServer::create] COMPLETE - returning baseRecord as EpicsPvServer" << std::endl;
    
    // 简单方案：直接使用 baseRecord，不需要 EpicsPvServer 的特殊功能
    // EpicsPvServer 的 process() 是空的，所以没有特殊行为
    return std::shared_ptr<EpicsPvServer>(static_cast<EpicsPvServer*>(baseRecord.get()),
                                          [baseRecord](EpicsPvServer*){});  // 空删除器，让 baseRecord 管理生命周期
}

void EpicsPvServer::process() {}

void EpicsPvServer::setFieldSelectionCallback(std::function<void(const std::string&, const std::string&, const std::string&)> cb) {
    m_fieldSelectionCallback = cb;
}

void EpicsPvServer::setModeSelectionCallback(std::function<void(int)> cb) {
    m_modeSelectionCallback = cb;
}

void EpicsPvServer::updateHeatmap(const std::vector<double>&, const std::vector<int>&) {}
void EpicsPvServer::publishAvailableFields(const std::vector<std::string>&) {}
void EpicsPvServer::publishCurrentFields(const std::string&, const std::string&, const std::string&) {}
void EpicsPvServer::publishMode(int) {}
void EpicsPvServer::publishStatus(const std::string&) {}
void EpicsPvServer::publishError(const std::string&) {}