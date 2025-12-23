#include "HeatmapConfigHandler.h"
#include "HeatmapController.h" // 包含完整定义
#include <iostream>

// ===================================================================
// [修改] 引入 rapidjson 的头文件
// ===================================================================
#include "rapidjson/document.h"
#include "rapidjson/error/en.h"


namespace epics { namespace pvData {
    using std::tr1::static_pointer_cast;
    using namespace epics::pvData;
}}

// --- 工厂方法和构造函数 (此部分与之前完全相同) ---

HeatmapConfigHandlerPtr HeatmapConfigHandler::create(
    std::string const & recordName,
    std::shared_ptr<HeatmapController> controller)
{
    using namespace epics::pvData;

    // 创建一个简单的 NTScalar 结构：包含 value 字段
    FieldBuilderPtr fb = getFieldCreate()->createFieldBuilder();
    StructureConstPtr structure = fb
        ->setId("epics:nt/NTScalar:1.0")
        ->add("value", pvString)
        ->createStructure();

    PVStructurePtr pvStructure = getPVDataCreate()->createPVStructure(structure);

    HeatmapConfigHandlerPtr pvRecord(new HeatmapConfigHandler(recordName, pvStructure, controller));

    if (!pvRecord->init()) {
        pvRecord.reset();
    }
    return pvRecord;
}

HeatmapConfigHandler::HeatmapConfigHandler(
    std::string const & recordName,
    epics::pvData::PVStructurePtr const & pvStructure,
    std::shared_ptr<HeatmapController> controller)
: epics::pvDatabase::PVRecord(recordName, pvStructure),
  m_controller(controller)
{
    pvValue = pvStructure->getSubField<epics::pvData::PVString>("value");
}

bool HeatmapConfigHandler::init()
{
    // 必须调用 initPVRecord() 来初始化 PVRecordStructure，否则PVA侧可能无法正确提供此PV。
    initPVRecord();
    return (getPVRecordStructure() != nullptr);
}


// --- 核心处理逻辑 (使用 rapidjson) ---

void HeatmapConfigHandler::process()
{
    std::string json_string = pvValue->get();
    
    std::cout << "HeatmapConfigHandler received JSON: " << json_string << std::endl;

    if (!m_controller) {
        std::cerr << "HeatmapConfigHandler Error: HeatmapController is not attached." << std::endl;
        return;
    }

    // ===================================================================
    // [修改] 使用 rapidjson 解析 JSON 字符串
    // ===================================================================
    rapidjson::Document document;
    document.Parse(json_string.c_str());

    // 1. 检查解析是否成功
    if (document.HasParseError()) {
        std::cerr << "JSON parse error in HeatmapConfigHandler: " 
                  << rapidjson::GetParseError_En(document.GetParseError())
                  << " (offset " << document.GetErrorOffset() << ")" << std::endl;
        // 可以在这里通过一个状态PV返回错误给客户端
        epics::pvDatabase::PVRecord::process();
        return;
    }

    // 2. 检查并处理 'mode' 字段
    if (document.HasMember("mode") && document["mode"].IsInt()) {
        int mode_val = document["mode"].GetInt();
        if (mode_val >= 0 && mode_val <= 2) {
            m_controller->setMode(static_cast<VisualizationMode>(mode_val));
        } else {
            std::cerr << "Invalid mode value: " << mode_val << std::endl;
        }
    }

    // 3. 检查并处理 'fields' 字段 (这是一个嵌套的对象)
    if (document.HasMember("fields") && document["fields"].IsObject()) {
        const rapidjson::Value& fields = document["fields"];
        
        // 使用 .GetString() 并提供默认值
        std::string x = (fields.HasMember("x") && fields["x"].IsString()) ? fields["x"].GetString() : "";
        std::string y = (fields.HasMember("y") && fields["y"].IsString()) ? fields["y"].GetString() : "";
        std::string z = (fields.HasMember("z") && fields["z"].IsString()) ? fields["z"].GetString() : "";

        // 只有当至少提供一个字段时才调用
        if (!x.empty() || !y.empty() || !z.empty()) {
            m_controller->setFields(x, y, z);
        }
    }
    
    epics::pvDatabase::PVRecord::process();
}
