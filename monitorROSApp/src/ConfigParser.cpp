#include "ConfigParser.h"
#include "PVRecordWithCallback.h"
#include "rosMonitor.h"
#include <iostream>
#include <sstream>
#include <fstream>
#include <algorithm> // for std::find
#include <ctime>     // for time()
#include <iomanip>
#include <cctype>

// 引入 rapidjson 的相关头文件
#include "rapidjson/document.h"
#include "rapidjson/writer.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/filereadstream.h"
#include "rapidjson/error/en.h"

namespace epics { namespace pvData {
    using std::tr1::static_pointer_cast;
    using namespace epics::pvData;
}}

namespace {

std::string scalarToConfigString(const epics::pvData::PVScalarPtr& field)
{
    if (!field) {
        return "";
    }

    std::ostringstream os;
    const epics::pvData::ScalarType type = field->getScalar()->getScalarType();
    switch (type) {
    case epics::pvData::pvDouble:
    case epics::pvData::pvFloat:
        os << std::setprecision(16) << field->getAs<double>();
        return os.str();
    case epics::pvData::pvInt:
    case epics::pvData::pvShort:
    case epics::pvData::pvByte:
        return std::to_string(field->getAs<int>());
    case epics::pvData::pvLong:
        return std::to_string(field->getAs<epics::pvData::int64>());
    case epics::pvData::pvString: {
        epics::pvData::PVStringPtr pvs =
            std::tr1::dynamic_pointer_cast<epics::pvData::PVString>(field);
        return pvs ? pvs->get() : std::string("");
    }
    default:
        return "";
    }
}

std::string normalizeConfigScalarText(const std::string& raw)
{
    rapidjson::Document doc;
    doc.Parse(raw.c_str());

    if (doc.HasParseError()) {
        return raw;
    }

    if (doc.IsString()) {
        return doc.GetString();
    }

    if (doc.IsBool()) {
        return doc.GetBool() ? "true" : "false";
    }

    if (doc.IsInt64()) {
        return std::to_string(doc.GetInt64());
    }

    if (doc.IsUint64()) {
        return std::to_string(doc.GetUint64());
    }

    if (doc.IsDouble()) {
        std::ostringstream os;
        os << std::setprecision(16) << doc.GetDouble();
        return os.str();
    }

    return raw;
}

std::string lowerCopy(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

bool isAsyncReadRequest(const std::string& request)
{
    const std::string lower = lowerCopy(request);
    if (lower.find("devicectrl=r") != std::string::npos) {
        return true;
    }

    const size_t eq_pos = lower.find('=');
    if (eq_pos == std::string::npos) {
        return false;
    }
    return lower.substr(0, eq_pos) == "r_param";
}

bool isSuccessResponse(const std::string& response)
{
    rapidjson::Document doc;
    doc.Parse(response.c_str());
    if (!doc.HasParseError() && doc.IsObject() &&
        doc.HasMember("status") && doc["status"].IsString()) {
        return std::string(doc["status"].GetString()) == "success";
    }
    return response.find("\"status\":\"success\"") != std::string::npos;
}

void addScalarToJsonObject(
    rapidjson::Value& object,
    rapidjson::Document::AllocatorType& allocator,
    const std::string& name,
    const epics::pvData::PVScalarPtr& field)
{
    if (!field) {
        return;
    }

    rapidjson::Value key(name.c_str(), allocator);
    const epics::pvData::ScalarType type = field->getScalar()->getScalarType();

    switch (type) {
    case epics::pvData::pvDouble:
    case epics::pvData::pvFloat:
        object.AddMember(key, field->getAs<double>(), allocator);
        return;
    case epics::pvData::pvInt:
    case epics::pvData::pvShort:
    case epics::pvData::pvByte:
        object.AddMember(key, field->getAs<int>(), allocator);
        return;
    case epics::pvData::pvLong:
        object.AddMember(key, static_cast<int64_t>(field->getAs<epics::pvData::int64>()), allocator);
        return;
    case epics::pvData::pvString: {
        epics::pvData::PVStringPtr pvs =
            std::tr1::dynamic_pointer_cast<epics::pvData::PVString>(field);
        const std::string value = pvs ? pvs->get() : std::string("");
        object.AddMember(key, rapidjson::Value(value.c_str(), allocator).Move(), allocator);
        return;
    }
    default:
        return;
    }
}

} // namespace

// --- 工厂方法和构造函数 ---

ConfigParserPtr ConfigParser::create(
    std::string const & recordName, 
    rosMonitor* p_ros_monitor,
    std::string const & pvConfigFilePath,
    std::string const & mappingFilePath)
{
    using namespace epics::pvData;
    
    // 定义包含 Request, Response, 和 MonitorStream 三个字段的结构
    FieldBuilderPtr fb = getFieldCreate()->createFieldBuilder();
    StructureConstPtr structure = fb
        ->setId("epics:nt/NTScalarArray:1.0")  // 设置标准 EPICS ID
        ->add("Request", pvString)
        ->add("Response", pvString)
        ->add("MonitorStream", pvString)
        ->createStructure();
        
    PVStructurePtr pvStructure = getPVDataCreate()->createPVStructure(structure);
    
    std::cout << "[ConfigParser::create] Creating ConfigParser object..." << std::endl;
    // 直接创建 ConfigParser 对象
    ConfigParserPtr pvRecord(new ConfigParser(recordName, pvStructure, p_ros_monitor, pvConfigFilePath, mappingFilePath));
    
    std::cout << "[ConfigParser::create] Object created: " << pvRecord.get() << std::endl;
    
    // 验证 PVStructure 是否初始化
    PVStructurePtr checkPV = pvRecord->getPVStructure();
    std::cout << "[ConfigParser::create] PVStructure: " << checkPV.get() << std::endl;
    
    if (!checkPV) {
        std::cerr << "[ConfigParser::create] ERROR: PVStructure is NULL!" << std::endl;
        return ConfigParserPtr();
    }
    
    // 调用 init() 方法（返回 true）
    bool init_ok = pvRecord->init();
    std::cout << "[ConfigParser::create] init() returned: " << (init_ok ? "true" : "false") << std::endl;
    
    std::cout << "[ConfigParser::create] COMPLETE for " << recordName << std::endl;
    return pvRecord;
}

// 新增：使用外部 PVStructure 创建
ConfigParserPtr ConfigParser::createWithPVStructure(
    std::string const & recordName,
    epics::pvData::PVStructurePtr const & pvStructure,
    rosMonitor* p_ros_monitor,
    std::string const & pvConfigFilePath,
    std::string const & mappingFilePath)
{
    std::cout << "[ConfigParser::createWithPVStructure] Creating with external PVStructure..." << std::endl;
    
    // 直接使用外部的 PVStructure 创建 ConfigParser
    ConfigParserPtr pvRecord(new ConfigParser(recordName, pvStructure, p_ros_monitor, pvConfigFilePath, mappingFilePath));
    
    std::cout << "[ConfigParser::createWithPVStructure] Object created: " << pvRecord.get() << std::endl;
    
    // 验证 PVStructure 是否初始化
    epics::pvData::PVStructurePtr checkPV = pvRecord->getPVStructure();
    std::cout << "[ConfigParser::createWithPVStructure] PVStructure: " << checkPV.get() << std::endl;
    
    if (!checkPV) {
        std::cerr << "[ConfigParser::createWithPVStructure] ERROR: PVStructure is NULL!" << std::endl;
        return ConfigParserPtr();
    }

    // [重要] 不在这里调用 init()！
    // init() 必须在 shared_ptr 完全构造后由外部调用
    // 因为 initPVRecord() 内部会调用 shared_from_this()

    std::cout << "[ConfigParser::createWithPVStructure] COMPLETE for " << recordName << std::endl;
    std::cout << "[ConfigParser::createWithPVStructure] IMPORTANT: Call init() after this returns!" << std::endl;
    return pvRecord;
}

ConfigParser::ConfigParser(
    std::string const & recordName,
    epics::pvData::PVStructurePtr const & pvStructure,
    rosMonitor* p_ros_monitor,
    std::string const & pvConfigFilePath,
    std::string const & mappingFilePath)
: epics::pvDatabase::PVRecord(recordName, pvStructure),
  m_ros_monitor(p_ros_monitor),
  m_config_manager(nullptr),
  m_pv_config_file_path(pvConfigFilePath),
  m_mapping_file_path(mappingFilePath),
  m_monitoring_active(false),
  m_monitor_interval_sec(1.0) // 默认1秒更新一次
{
    // [修复] 添加空指针检查和错误日志
    pvRequest = pvStructure->getSubField<epics::pvData::PVString>("Request");
    pvResponse = pvStructure->getSubField<epics::pvData::PVString>("Response");
    pvMonitorStream = pvStructure->getSubField<epics::pvData::PVString>("MonitorStream"); // 获取新字段指针
    
    // 验证字段是否成功获取
    if (!pvRequest) {
        std::cerr << "[ConfigParser] FATAL: Failed to get 'Request' field!" << std::endl;
    }
    if (!pvResponse) {
        std::cerr << "[ConfigParser] FATAL: Failed to get 'Response' field!" << std::endl;
    }
    if (!pvMonitorStream) {
        std::cerr << "[ConfigParser] FATAL: Failed to get 'MonitorStream' field!" << std::endl;
    }
    
    std::cout << "[ConfigParser] rosMonitor pointer: " << (void*)m_ros_monitor << std::endl;

    // 从JSON文件加载并创建PV
    if (!pvConfigFilePath.empty()) {
        if (loadPvConfigFromJson(pvConfigFilePath)) {
            std::cout << "[ConfigParser] Successfully loaded PV configuration from: " << pvConfigFilePath << std::endl;
        } else {
            std::cerr << "[ConfigParser] Failed to load PV configuration from: " << pvConfigFilePath << std::endl;
        }
    }
    
    // 加载PV映射配置
    if (!mappingFilePath.empty()) {
        if (loadPvMappingFromJson(mappingFilePath)) {
            std::cout << "[ConfigParser] Successfully loaded PV mapping from: " << mappingFilePath << std::endl;
        } else {
            std::cerr << "[ConfigParser] Failed to load PV mapping from: " << mappingFilePath << std::endl;
        }
    }

    // [临时禁用] 监控线程可能导致崩溃，暂时禁用以测试
    // startMonitoring(); // 在构造时自动启动后台监控线程
    std::cout << "[ConfigParser] Monitoring thread DISABLED for testing" << std::endl;
}

ConfigParser::~ConfigParser() {
    stopMonitoring();
}

void ConfigParser::destroy() {
    stopMonitoring();
}

// --- 设置 configManager 指针 ---
void ConfigParser::setConfigManager(config::configManager* pConfigMgr) {
    m_config_manager = pConfigMgr;
    std::cout << "[ConfigParser] configManager pointer set" << std::endl;
}

// --- 获取读取结果回调函数 ---
ReadResultCallback ConfigParser::getReadResultCallback() {
    return &ConfigParser::onReadResult;
}

// --- 静态回调函数（rosMonitor 调用）---
void ConfigParser::onReadResult(const std::string& param_name, const std::string& value, void* user_data) {
    if (!user_data) {
        std::cerr << "[ConfigParser] onReadResult: user_data is nullptr" << std::endl;
        return;
    }
    
    ConfigParser* parser = static_cast<ConfigParser*>(user_data);
    parser->handleReadResult(param_name, value);
}

// --- 实例方法：处理读取结果 ---
void ConfigParser::handleReadResult(const std::string& param_name, const std::string& value) {
    std::cout << "[ConfigParser] Received read result: " << param_name << " = " << value << std::endl;

    rapidjson::Document direct_response;
    direct_response.Parse(value.c_str());
    if (!direct_response.HasParseError() && direct_response.IsObject() &&
        direct_response.HasMember("status") && direct_response["status"].IsString()) {
        lock();
        try {
            beginGroupPut();
            pvResponse->put(value);
            endGroupPut();
            std::cout << "[ConfigParser] Structured read result written to Response PV: "
                      << value << std::endl;
        } catch(const std::exception& e) {
            std::cerr << "[ConfigParser] Exception while writing structured read result: "
                      << e.what() << std::endl;
        }
        unlock();

        std::lock_guard<std::mutex> lock(m_read_request_mutex);
        m_pending_read_requests.erase(param_name);
        return;
    }
    
    // 构造 JSON 响应
    rapidjson::Document response_doc;
    response_doc.SetObject();
    rapidjson::Document::AllocatorType& allocator = response_doc.GetAllocator();
    
    response_doc.AddMember("status", "success", allocator);
    response_doc.AddMember("command", "read", allocator);
    response_doc.AddMember("param", rapidjson::Value(param_name.c_str(), allocator).Move(), allocator);
    
    // 尝试解析 value 为 JSON，如果失败则作为字符串
    rapidjson::Document value_doc;
    value_doc.Parse(value.c_str());
    
    if (!value_doc.HasParseError()) {
        // value 是有效的 JSON
        rapidjson::Value value_copy;
        value_copy.CopyFrom(value_doc, allocator);
        response_doc.AddMember("value", value_copy, allocator);
    } else {
        // value 是普通字符串
        response_doc.AddMember("value", rapidjson::Value(value.c_str(), allocator).Move(), allocator);
    }
    
    // 转换为字符串
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    response_doc.Accept(writer);
    std::string response_str = buffer.GetString();
    
    // 将结果写回 Response PV
    lock();
    try {
        beginGroupPut();
        pvResponse->put(response_str);
        endGroupPut();
        std::cout << "[ConfigParser] Read result written to Response PV: " << response_str << std::endl;
    } catch(const std::exception& e) {
        std::cerr << "[ConfigParser] Exception while writing read result: " << e.what() << std::endl;
    }
    unlock();
    
    // 清理待处理请求（如果需要的话）
    {
        std::lock_guard<std::mutex> lock(m_read_request_mutex);
        m_pending_read_requests.erase(param_name);
    }
}

// --- 从JSON文件加载PV配置 ---
bool ConfigParser::loadPvConfigFromJson(const std::string& configFilePath) {
    using namespace epics::pvData;
    
    std::cout << "[ConfigParser] Loading PV configuration from: " << configFilePath << std::endl;
    
    // 读取JSON文件
    std::ifstream ifs(configFilePath.c_str());
    if (!ifs.is_open()) {
        std::cerr << "[ConfigParser] Cannot open file: " << configFilePath << std::endl;
        return false;
    }
    
    // 读取文件内容
    std::string json_content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    ifs.close();
    
    // 解析JSON
    rapidjson::Document doc;
    doc.Parse(json_content.c_str());
    
    if (doc.HasParseError()) {
        std::cerr << "[ConfigParser] JSON parse error: " 
                  << rapidjson::GetParseError_En(doc.GetParseError())
                  << " at offset " << doc.GetErrorOffset() << std::endl;
        return false;
    }
    
    if (!doc.IsObject() || !doc.HasMember("pvs") || !doc["pvs"].IsArray()) {
        std::cerr << "[ConfigParser] Invalid JSON format: missing 'pvs' array" << std::endl;
        return false;
    }
    
    auto master = epics::pvDatabase::PVDatabase::getMaster();
    std::lock_guard<std::mutex> lock(m_pv_map_mutex);
    
    int created_count = 0;
    const rapidjson::Value& pvs = doc["pvs"];
    
    for (rapidjson::SizeType i = 0; i < pvs.Size(); i++) {
        const rapidjson::Value& pv_def = pvs[i];
        
        if (!pv_def.HasMember("name") || !pv_def.HasMember("type")) {
            std::cerr << "[ConfigParser] PV definition missing 'name' or 'type'" << std::endl;
            continue;
        }
        
        std::string pv_name = pv_def["name"].GetString();
        std::string pv_type = pv_def["type"].GetString();
        
        // 检查是否已存在
        if (m_dynamic_pvs.count(pv_name)) {
            std::cout << "[ConfigParser] PV already exists: " << pv_name << std::endl;
            continue;
        }
        
        epics::pvData::PVStructurePtr pvStructure;
        
        if (pv_type == "structure" && pv_def.HasMember("fields")) {
            // 创建结构体类型的PV
            const rapidjson::Value& fields = pv_def["fields"];
            if (!fields.IsObject()) {
                std::cerr << "[ConfigParser] 'fields' must be an object for structure type" << std::endl;
                continue;
            }
            
            epics::pvData::FieldBuilderPtr builder = epics::pvData::getFieldCreate()->createFieldBuilder();
            
            // 添加所有字段
            for (rapidjson::Value::ConstMemberIterator itr = fields.MemberBegin(); 
                 itr != fields.MemberEnd(); ++itr) {
                std::string field_name = itr->name.GetString();
                std::string field_type = itr->value.GetString();
                
                ScalarType scalar_type = pvString;
                if (field_type == "double") {
                    scalar_type = pvDouble;
                } else if (field_type == "int") {
                    scalar_type = pvInt;
                } else if (field_type == "long") {
                    scalar_type = pvLong;
                } else if (field_type == "string") {
                    scalar_type = pvString;
                } else if (field_type == "float") {
                    scalar_type = pvFloat;
                } else if (field_type == "short") {
                    scalar_type = pvShort;
                } else if (field_type == "byte") {
                    scalar_type = pvByte;
                }
                
                builder->add(field_name, scalar_type);
            }
            
            epics::pvData::StructureConstPtr structure = builder->createStructure();
            pvStructure = getPVDataCreate()->createPVStructure(structure);
            
        } else if (pv_type == "scalar" && pv_def.HasMember("scalar_type")) {
            // 创建标量类型的PV
            std::string scalar_type_str = pv_def["scalar_type"].GetString();
            
            ScalarType scalar_type = pvString;
            if (scalar_type_str == "double") {
                scalar_type = pvDouble;
            } else if (scalar_type_str == "int") {
                scalar_type = pvInt;
            } else if (scalar_type_str == "long") {
                scalar_type = pvLong;
            } else if (scalar_type_str == "string") {
                scalar_type = pvString;
            } else if (scalar_type_str == "float") {
                scalar_type = pvFloat;
            }
            
            FieldBuilderPtr fb2 = getFieldCreate()->createFieldBuilder();
            StructureConstPtr structure2 = fb2->add("value", scalar_type)->createStructure();
            pvStructure = getPVDataCreate()->createPVStructure(structure2);
        } else {
            std::cerr << "[ConfigParser] Unknown PV type or missing required fields: " << pv_type << std::endl;
            continue;
        }
        
        // 创建并注册PV记录。使用带回调的记录类型，使 direct pvput 能回写 configManager。
        auto callback_record = epics::pvDatabase::PVRecordWithCallback::create(
            pv_name,
            pvStructure,
            [this, pv_name](epics::pvDatabase::PVRecordWithCallback& record) {
                syncPvToConfigManager(pv_name, record);
            }
        );

        if (!callback_record) {
            std::cerr << "[ConfigParser] Failed to create callback PV record: " << pv_name << std::endl;
            continue;
        }

        epics::pvDatabase::PVRecordPtr new_pv =
            std::tr1::static_pointer_cast<epics::pvDatabase::PVRecord>(callback_record);

        if (master->addRecord(new_pv)) {
            m_dynamic_pvs[pv_name] = new_pv;
            created_count++;
            std::cout << "[ConfigParser] Created PV: " << pv_name << " (type: " << pv_type << ")" << std::endl;
        } else {
            std::cerr << "[ConfigParser] Failed to add PV to database: " << pv_name << std::endl;
        }
    }
    
    std::cout << "[ConfigParser] Successfully created " << created_count << " PVs from configuration file" << std::endl;
    return created_count > 0;
}

// --- 从JSON文件加载PV映射配置 ---
bool ConfigParser::loadPvMappingFromJson(const std::string& mappingFilePath) {
    std::cout << "[ConfigParser] Loading PV mapping from: " << mappingFilePath << std::endl;
    
    // 读取JSON文件
    std::ifstream ifs(mappingFilePath.c_str());
    if (!ifs.is_open()) {
        std::cerr << "[ConfigParser] Cannot open mapping file: " << mappingFilePath << std::endl;
        return false;
    }
    
    // 读取文件内容
    std::string json_content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    ifs.close();
    
    // 解析JSON
    rapidjson::Document doc;
    doc.Parse(json_content.c_str());
    
    if (doc.HasParseError()) {
        std::cerr << "[ConfigParser] JSON parse error: " 
                  << rapidjson::GetParseError_En(doc.GetParseError())
                  << " at offset " << doc.GetErrorOffset() << std::endl;
        return false;
    }
    
    if (!doc.IsObject() || !doc.HasMember("mappings") || !doc["mappings"].IsArray()) {
        std::cerr << "[ConfigParser] Invalid JSON format: missing 'mappings' array" << std::endl;
        return false;
    }
    
    std::lock_guard<std::mutex> lock(m_mapping_mutex);
    const rapidjson::Value& mappings = doc["mappings"];
    
    int mapping_count = 0;
    for (rapidjson::SizeType i = 0; i < mappings.Size(); i++) {
        const rapidjson::Value& mapping_def = mappings[i];
        
        if (!mapping_def.HasMember("pv_name")) {
            std::cerr << "[ConfigParser] Mapping definition missing 'pv_name'" << std::endl;
            continue;
        }
        
        PVMapping mapping;
        mapping.pv_name = mapping_def["pv_name"].GetString();
        
        // 检查是结构体类型还是标量类型
        if (mapping_def.HasMember("fields") && mapping_def["fields"].IsArray()) {
            // 结构体类型 - 包含多个字段
            mapping.is_structure = true;
            mapping.update_interval = 1.0; // 默认值
            
            const rapidjson::Value& fields = mapping_def["fields"];
            for (rapidjson::SizeType j = 0; j < fields.Size(); j++) {
                const rapidjson::Value& field_def = fields[j];
                
                if (field_def.HasMember("field_name") && field_def.HasMember("config_path")) {
                    FieldMapping field_mapping;
                    field_mapping.field_name = field_def["field_name"].GetString();
                    field_mapping.config_path = field_def["config_path"].GetString();
                    field_mapping.update_interval = field_def.HasMember("update_interval") ? 
                                                    field_def["update_interval"].GetDouble() : 1.0;
                    
                    // 解析位提取参数
                    if (field_def.HasMember("bit_index")) {
                        field_mapping.use_bit_extraction = true;
                        field_mapping.bit_index = field_def["bit_index"].GetInt();
                        std::cout << "[ConfigParser] Field '" << field_mapping.field_name 
                                  << "' uses bit extraction: bit " << field_mapping.bit_index << std::endl;
                    } else if (field_def.HasMember("bit_range") && field_def["bit_range"].IsArray()) {
                        const rapidjson::Value& bit_range = field_def["bit_range"];
                        if (bit_range.Size() >= 2) {
                            field_mapping.use_bit_extraction = true;
                            field_mapping.bit_start = bit_range[0].GetInt();
                            field_mapping.bit_end = bit_range[1].GetInt();
                            std::cout << "[ConfigParser] Field '" << field_mapping.field_name 
                                      << "' uses bit extraction: bits [" << field_mapping.bit_start 
                                      << ":" << field_mapping.bit_end << "]" << std::endl;
                        }
                    }
                    
                    mapping.fields.push_back(field_mapping);
                }
            }
        } else if (mapping_def.HasMember("config_path")) {
            // 标量类型 - 单一值
            mapping.is_structure = false;
            mapping.config_path = mapping_def["config_path"].GetString();
            mapping.update_interval = mapping_def.HasMember("update_interval") ? 
                                      mapping_def["update_interval"].GetDouble() : 1.0;
        } else {
            std::cerr << "[ConfigParser] Mapping definition missing 'fields' or 'config_path': " 
                      << mapping.pv_name << std::endl;
            continue;
        }
        
        m_pv_mappings[mapping.pv_name] = mapping;
        mapping_count++;
        std::cout << "[ConfigParser] Loaded mapping for PV: " << mapping.pv_name 
                  << " (type: " << (mapping.is_structure ? "structure" : "scalar") << ")" << std::endl;
    }
    
    std::cout << "[ConfigParser] Successfully loaded " << mapping_count << " PV mappings" << std::endl;
    return mapping_count > 0;
}

// --- 从configManager更新单个PV的值 ---
void ConfigParser::updatePvFromConfigManager(const std::string& pv_name) {
    if (!m_config_manager) {
        return;  // configManager未设置，无法更新
    }
    
    std::lock_guard<std::mutex> mapping_lock(m_mapping_mutex);
    auto mapping_it = m_pv_mappings.find(pv_name);
    if (mapping_it == m_pv_mappings.end()) {
        return;  // 没有此PV的映射配置
    }
    
    const PVMapping& mapping = mapping_it->second;
    
    std::lock_guard<std::mutex> pv_lock(m_pv_map_mutex);
    auto pv_it = m_dynamic_pvs.find(pv_name);
    if (pv_it == m_dynamic_pvs.end()) {
        return;  // PV不存在
    }
    
    epics::pvDatabase::PVRecordPtr pv_record = pv_it->second;
    pv_record->lock();
    
    try {
        pv_record->beginGroupPut();
        
        if (mapping.is_structure) {
            // 结构体类型 - 更新所有字段
            for (const FieldMapping& field_mapping : mapping.fields) {
                auto value_opt = m_config_manager->getConfigValue(field_mapping.config_path);
                if (value_opt.has_value()) {
                    epics::pvData::PVScalarPtr field = 
                        pv_record->getPVStructure()->getSubField<epics::pvData::PVScalar>(field_mapping.field_name);
                    
                    if (field) {
                        std::string value_str = normalizeConfigScalarText(value_opt.value());
                        epics::pvData::ScalarType type = field->getScalar()->getScalarType();
                        
                        // 如果启用了位提取，先提取位
                        if (field_mapping.use_bit_extraction) {
                            // 将字符串转换为整数（支持十六进制）
                            uint32_t raw_value = static_cast<uint32_t>(std::stoull(value_str, nullptr, 0));
                            
                            uint32_t extracted_value = 0;
                            
                            if (field_mapping.bit_index >= 0) {
                                // 提取单个位
                                extracted_value = (raw_value >> field_mapping.bit_index) & 0x1;
                            } else if (field_mapping.bit_start >= 0 && field_mapping.bit_end >= 0) {
                                // 提取位范围
                                int num_bits = field_mapping.bit_end - field_mapping.bit_start + 1;
                                uint32_t mask = (1U << num_bits) - 1;
                                extracted_value = (raw_value >> field_mapping.bit_start) & mask;
                            }
                            
                            // 更新字段值
                            if (type == epics::pvData::pvDouble || type == epics::pvData::pvFloat) {
                                field->putFrom<double>(static_cast<double>(extracted_value));
                            } else if (type == epics::pvData::pvInt) {
                                field->putFrom<int>(static_cast<int>(extracted_value));
                            } else if (type == epics::pvData::pvLong) {
                                field->putFrom<epics::pvData::int64>(static_cast<epics::pvData::int64>(extracted_value));
                            } else if (type == epics::pvData::pvString) {
                                field->putFrom<std::string>(std::to_string(extracted_value));
                            }
                        } else {
                            // 正常处理（无位提取）
                            if (type == epics::pvData::pvDouble || type == epics::pvData::pvFloat) {
                                double value = std::stod(value_str);
                                field->putFrom<double>(value);
                            } else if (type == epics::pvData::pvInt) {
                                int value = std::stoi(value_str);
                                field->putFrom<int>(value);
                            } else if (type == epics::pvData::pvLong) {
                                epics::pvData::int64 value = std::stoll(value_str);
                                field->putFrom<epics::pvData::int64>(value);
                            } else if (type == epics::pvData::pvString) {
                                field->putFrom<std::string>(value_str);
                            }
                        }
                    }
                }
            }
        } else {
            // 标量类型 - 更新单一值
            auto value_opt = m_config_manager->getConfigValue(mapping.config_path);
            if (value_opt.has_value()) {
                epics::pvData::PVScalarPtr pvValue = 
                    pv_record->getPVStructure()->getSubField<epics::pvData::PVScalar>("value");
                
                if (pvValue) {
                    std::string value_str = normalizeConfigScalarText(value_opt.value());
                    epics::pvData::ScalarType type = pvValue->getScalar()->getScalarType();
                    
                    if (type == epics::pvData::pvDouble || type == epics::pvData::pvFloat) {
                        double value = std::stod(value_str);
                        pvValue->putFrom<double>(value);
                    } else if (type == epics::pvData::pvInt) {
                        int value = std::stoi(value_str);
                        pvValue->putFrom<int>(value);
                    } else if (type == epics::pvData::pvLong) {
                        epics::pvData::int64 value = std::stoll(value_str);
                        pvValue->putFrom<epics::pvData::int64>(value);
                    } else if (type == epics::pvData::pvString) {
                        pvValue->putFrom<std::string>(value_str);
                    }
                }
            }
        }
        
        pv_record->endGroupPut();
    } catch (const std::exception& e) {
        std::cerr << "[ConfigParser] Error updating PV " << pv_name << " from configManager: " 
                  << e.what() << std::endl;
    }
    
    pv_record->unlock();
}

void ConfigParser::syncPvToConfigManager(const std::string& pv_name, epics::pvDatabase::PVRecord& pv_record) {
    if (!m_config_manager) {
        return;
    }

    PVMapping mapping;
    {
        std::lock_guard<std::mutex> mapping_lock(m_mapping_mutex);
        auto mapping_it = m_pv_mappings.find(pv_name);
        if (mapping_it == m_pv_mappings.end()) {
            return;
        }
        mapping = mapping_it->second;
    }

    try {
        if (mapping.is_structure) {
            for (const FieldMapping& field_mapping : mapping.fields) {
                epics::pvData::PVScalarPtr field =
                    pv_record.getPVStructure()->getSubField<epics::pvData::PVScalar>(field_mapping.field_name);
                if (field) {
                    m_config_manager->setConfigValue(field_mapping.config_path, scalarToConfigString(field));
                }
            }
        } else {
            epics::pvData::PVScalarPtr pvValue =
                pv_record.getPVStructure()->getSubField<epics::pvData::PVScalar>("value");
            if (pvValue) {
                m_config_manager->setConfigValue(mapping.config_path, scalarToConfigString(pvValue));
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "[ConfigParser] Error syncing PV " << pv_name
                  << " to configManager: " << e.what() << std::endl;
    }
}


// --- init() 方法实现 ---
bool ConfigParser::init()
{
    // 必须调用 initPVRecord() 来初始化 PVRecordStructure
    initPVRecord();

    // 验证初始化是否成功
    if (!getPVRecordStructure()) {
        std::cerr << "[ConfigParser::init] ERROR: PVRecordStructure is NULL after initPVRecord()!" << std::endl;
        return false;
    }

    std::cout << "[ConfigParser::init] PVRecord initialized successfully" << std::endl;
    return true;
}


// --- 核心 process 方法 ---
void ConfigParser::process()
{
    // [修复] 添加空指针检查，防止崩溃
    if (!pvRequest || !pvResponse) {
        std::cerr << "[ConfigParser] ERROR: PV fields not initialized!" << std::endl;
        return;
    }
    
    std::string request_str = pvRequest->get();
    std::string response_str;
    bool should_write_response = true;

    if (!m_ros_monitor) {
        response_str = "{\"status\":\"error\", \"message\":\"rosMonitor is not attached.\"}";
    } else {
        // --- 智能分发逻辑 ---
        rapidjson::Document doc;
        doc.Parse(request_str.c_str());

        bool command_was_handled = false;
        
        if (!doc.HasParseError() && doc.IsObject() && doc.HasMember("command") && doc["command"].IsString()) {
            
            std::string command = doc["command"].GetString();
            rapidjson::Value empty(rapidjson::kObjectType);
            const rapidjson::Value& params = doc.HasMember("params") ? doc["params"] : empty;

            // 检查是否为本类处理的"元命令"
            if (command == "test" || command == "ping") {
                // 测试命令 - 不需要 rosMonitor，直接返回响应
                std::cout << "[ConfigParser] TEST command received!" << std::endl;
                rapidjson::Document resp_doc;
                resp_doc.SetObject();
                auto& allocator = resp_doc.GetAllocator();
                
                resp_doc.AddMember("status", "success", allocator);
                resp_doc.AddMember("message", "ConfigParser is working!", allocator);
                resp_doc.AddMember("timestamp", (int64_t)time(nullptr), allocator);
                
                // 回显请求内容
                if (params.IsObject() && !params.ObjectEmpty()) {
                    rapidjson::Value echo(rapidjson::kObjectType);
                    echo.CopyFrom(params, allocator);
                    resp_doc.AddMember("echo", echo, allocator);
                }
                
                // 转换为字符串
                rapidjson::StringBuffer buffer;
                rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
                resp_doc.Accept(writer);
                response_str = buffer.GetString();
                
                command_was_handled = true;
                std::cout << "[ConfigParser] TEST response: " << response_str << std::endl;
                
            } else if (command == "write_pv") {
                response_str = handleWritePv(params);
                command_was_handled = true;
            } else if (command == "read_pv") {
                response_str = handleReadPv(params);
                command_was_handled = true;
            } else if (command == "start_monitoring") {
                response_str = handleStartMonitoring(params);
                command_was_handled = true;
            } else if (command == "stop_monitoring") {
                response_str = handleStopMonitoring(params);
                command_was_handled = true;
            }
        }
        
        // 如果不是元命令，则将原始请求字符串转发给 rosMonitor 处理
        if (!command_was_handled) {
            std::cout << "[ConfigParser] Forwarding business logic command to rosMonitor..." << std::endl;
            
            // 读取命令走异步回调：兼容老格式 Devicectrl=r，也支持当前 GUI 的 r_param=...
            if (isAsyncReadRequest(request_str)) {
                
                std::cout << "[ConfigParser] Detected read command, will use async callback" << std::endl;
                
                // 记录待处理的读取请求
                {
                    std::lock_guard<std::mutex> lock(m_read_request_mutex);
                    m_pending_read_requests[request_str] = request_str;
                }
                
                // 调用 deviceCtrl 并传递回调函数和 this 指针
                response_str = m_ros_monitor->deviceCtrl(request_str, 
                                                         ConfigParser::onReadResult, 
                                                         static_cast<void*>(this));
                
                // 成功的异步读会在 UDP 回包到达时由 onReadResult 写回真正 value，
                // 这里不能再用 "submitted" 覆盖它。失败则仍同步写回错误。
                if (!response_str.empty() && isSuccessResponse(response_str)) {
                    should_write_response = false;
                } else if (response_str.empty()) {
                    response_str = "{\"status\":\"pending\", \"message\":\"Read request submitted, result will be delivered via callback.\"}";
                }
            } else {
                // 非读取命令，直接调用
                response_str = m_ros_monitor->deviceCtrl(request_str);
            }
        } else {
            std::cout << "[ConfigParser] Executed meta-command internally." << std::endl;
        }
    }

    // 将处理结果写回 Response PV。异步读成功时，真正读回值已由 handleReadResult 写回。
    if (should_write_response) {
        lock();
        try {
            beginGroupPut();
            pvResponse->put(response_str);
            endGroupPut();
        } catch(const std::exception& e) {
             std::cerr << "Exception in ConfigParser::process while putting response: " << e.what() << std::endl;
        }
        unlock();
    }

    epics::pvDatabase::PVRecord::process();
}

// --- 元命令处理方法的完整实现 ---

std::string ConfigParser::handleWritePv(const rapidjson::Value& params)
{
    if (!params.IsObject() || !params.HasMember("name")) {
         return "{\"status\":\"error\", \"message\":\"'write_pv' requires 'name' field.\"}";
    }
    
    std::string name = params["name"].GetString();
    std::lock_guard<std::mutex> lock(m_pv_map_mutex);

    auto it = m_dynamic_pvs.find(name);
    if (it == m_dynamic_pvs.end()) {
        return "{\"status\":\"error\", \"message\":\"PV not found: " + name + "\"}";
    }

    epics::pvDatabase::PVRecordPtr pv_record = it->second;
    pv_record->lock();
    try {
        pv_record->beginGroupPut();
        
        // 检查是标量类型还是结构体类型
        epics::pvData::PVScalarPtr pvValue = pv_record->getPVStructure()->getSubField<epics::pvData::PVScalar>("value");
        
        if (pvValue) {
            // 标量类型 - 需要 value 字段
            if (!params.HasMember("value")) {
                pv_record->unlock();
                return "{\"status\":\"error\", \"message\":\"Scalar PV requires 'value' field.\"}";
            }
            
            if (params["value"].IsString()) pvValue->putFrom<std::string>(params["value"].GetString());
            else if (params["value"].IsDouble()) pvValue->putFrom<double>(params["value"].GetDouble());
            else if (params["value"].IsInt64()) pvValue->putFrom<epics::pvData::int64>(params["value"].GetInt64());
            else if (params["value"].IsInt()) pvValue->putFrom<int>(params["value"].GetInt());
        } else {
            // 结构体类型 - 需要 fields 字段
            if (!params.HasMember("fields") || !params["fields"].IsObject()) {
                pv_record->unlock();
                return "{\"status\":\"error\", \"message\":\"Structure PV requires 'fields' object.\"}";
            }
            
            const rapidjson::Value& fields = params["fields"];
            for (rapidjson::Value::ConstMemberIterator itr = fields.MemberBegin(); 
                 itr != fields.MemberEnd(); ++itr) {
                std::string field_name = itr->name.GetString();
                epics::pvData::PVScalarPtr field = pv_record->getPVStructure()->getSubField<epics::pvData::PVScalar>(field_name);
                
                if (field) {
                    const rapidjson::Value& value = itr->value;
                    if (value.IsString()) field->putFrom<std::string>(value.GetString());
                    else if (value.IsDouble()) field->putFrom<double>(value.GetDouble());
                    else if (value.IsInt64()) field->putFrom<epics::pvData::int64>(value.GetInt64());
                    else if (value.IsInt()) field->putFrom<int>(value.GetInt());
                }
            }
        }
        
        pv_record->endGroupPut();
        syncPvToConfigManager(name, *pv_record);
    } catch (const std::exception& e) {
        pv_record->unlock();
        return "{\"status\":\"error\", \"message\":\"Error writing to " + name + ": " + e.what() + ".\"}";
    }
    pv_record->unlock();
    return "{\"status\":\"success\", \"message\":\"Write to " + name + " successful.\"}";
}

std::string ConfigParser::handleReadPv(const rapidjson::Value& params)
{
    if (!params.IsObject() || !params.HasMember("name")) {
         return "{\"status\":\"error\", \"message\":\"'read_pv' requires a 'name' field.\"}";
    }
    
    std::string name = params["name"].GetString();

    if (m_config_manager) {
        updatePvFromConfigManager(name);
    }

    std::lock_guard<std::mutex> lock(m_pv_map_mutex);

    auto it = m_dynamic_pvs.find(name);
    if (it == m_dynamic_pvs.end()) {
        return "{\"status\":\"error\", \"message\":\"PV not found: " + name + "\"}";
    }

    epics::pvDatabase::PVRecordPtr pv_record = it->second;
    pv_record->lock();
    
    rapidjson::Document response_doc;
    response_doc.SetObject();
    rapidjson::Document::AllocatorType& allocator = response_doc.GetAllocator();
    
    try {
        // 检查是标量类型还是结构体类型
        epics::pvData::PVScalarPtr pvValue = pv_record->getPVStructure()->getSubField<epics::pvData::PVScalar>("value");
        
        if (pvValue) {
            // 标量类型
            response_doc.AddMember("status", "success", allocator);
            response_doc.AddMember("name", rapidjson::Value(name.c_str(), allocator).Move(), allocator);
            addScalarToJsonObject(response_doc, allocator, "value", pvValue);
        } else {
            // 结构体类型 - 读取所有字段
            response_doc.AddMember("status", "success", allocator);
            response_doc.AddMember("name", rapidjson::Value(name.c_str(), allocator).Move(), allocator);
            
            rapidjson::Value fields_obj(rapidjson::kObjectType);
            epics::pvData::PVStructurePtr pv_struct = pv_record->getPVStructure();
            epics::pvData::PVFieldPtrArray const & field_array = pv_struct->getPVFields();
            epics::pvData::StringArray const & field_names = pv_struct->getStructure()->getFieldNames();
            
            for (size_t i = 0; i < field_array.size(); i++) {
                epics::pvData::PVScalarPtr field = std::tr1::dynamic_pointer_cast<epics::pvData::PVScalar>(field_array[i]);
                if (field) {
                    addScalarToJsonObject(fields_obj, allocator, field_names[i], field);
                }
            }
            response_doc.AddMember("fields", fields_obj, allocator);
        }
    } catch (const std::exception& e) {
        pv_record->unlock();
        return "{\"status\":\"error\", \"message\":\"Could not read value from " + name + ": " + e.what() + ".\"}";
    }
    pv_record->unlock();

    // 将JSON对象转换为字符串
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    response_doc.Accept(writer);
    return buffer.GetString();
}


std::string ConfigParser::handleStartMonitoring(const rapidjson::Value& params) {
    if (!params.IsObject() || !params.HasMember("pvs") || !params["pvs"].IsArray()) {
        return "{\"status\":\"error\", \"message\":\"'start_monitoring' requires 'pvs' array.\"}";
    }

    std::lock_guard<std::mutex> lock(m_monitor_list_mutex);
    
    if (params.HasMember("interval") && params["interval"].IsDouble()) {
        m_monitor_interval_sec = params["interval"].GetDouble();
    }

    int added_count = 0;
    for (const auto& pv_name_val : params["pvs"].GetArray()) {
        if (pv_name_val.IsString()) {
            std::string pv_name = pv_name_val.GetString();
            if (std::find(m_monitored_pvs.begin(), m_monitored_pvs.end(), pv_name) == m_monitored_pvs.end()) {
                m_monitored_pvs.push_back(pv_name);
                added_count++;
            }
        }
    }
    return "{\"status\":\"success\", \"message\":\"Added " + std::to_string(added_count) + " PVs to monitor list.\"}";
}

std::string ConfigParser::handleStopMonitoring(const rapidjson::Value& params) {
    if (!params.IsObject() || !params.HasMember("pvs") || !params["pvs"].IsArray()) {
        return "{\"status\":\"error\", \"message\":\"'stop_monitoring' requires 'pvs' array.\"}";
    }

    std::lock_guard<std::mutex> lock(m_monitor_list_mutex);
    int removed_count = 0;
    for (const auto& pv_name_val : params["pvs"].GetArray()) {
        if (pv_name_val.IsString()) {
            std::string pv_name_to_remove = pv_name_val.GetString();
            auto it = std::remove(m_monitored_pvs.begin(), m_monitored_pvs.end(), pv_name_to_remove);
            if (it != m_monitored_pvs.end()) {
                m_monitored_pvs.erase(it, m_monitored_pvs.end());
                removed_count++;
            }
        }
    }
    return "{\"status\":\"success\", \"message\":\"Removed " + std::to_string(removed_count) + " PVs from monitor list.\"}";
}


// --- 后台监控线程的完整实现 ---

void ConfigParser::startMonitoring() {
    if (m_monitoring_active) return;
    m_monitoring_active = true;
    m_monitor_thread = epicsThreadCreate(
        "configParserMonitor",
        epicsThreadPriorityMedium,
        epicsThreadGetStackSize(epicsThreadStackMedium),
        (EPICSTHREADFUNC)&ConfigParser::threadEntryPoint,
        this);
}

void ConfigParser::stopMonitoring() {
    m_monitoring_active = false;
}

void ConfigParser::threadEntryPoint(void* arg) {
    ConfigParser* p_this = static_cast<ConfigParser*>(arg);
    if (p_this) {
        p_this->monitorLoop();
    }
}

void ConfigParser::monitorLoop() {
    while (m_monitoring_active) {
        epicsThreadSleep(m_monitor_interval_sec);

        // 如果configManager已设置，从configManager更新所有有映射的PV
        if (m_config_manager) {
            std::vector<std::string> pv_names;
            {
                std::lock_guard<std::mutex> mapping_lock(m_mapping_mutex);
                for (const auto& mapping_pair : m_pv_mappings) {
                    pv_names.push_back(mapping_pair.first);
                }
            }

            for (const std::string& pv_name : pv_names) {
                updatePvFromConfigManager(pv_name);
            }
        }

        // 构建监控数据流JSON
        rapidjson::Document doc;
        doc.SetObject();
        rapidjson::Document::AllocatorType& allocator = doc.GetAllocator();
        
        { // 作用域，用于自动释放锁
            std::lock_guard<std::mutex> list_lock(m_monitor_list_mutex);
            if (m_monitored_pvs.empty()) continue;

            // 遍历所有需要监控的PV
            for (const std::string& pv_name : m_monitored_pvs) {
                std::lock_guard<std::mutex> map_lock(m_pv_map_mutex);
                auto it = m_dynamic_pvs.find(pv_name);
                if (it != m_dynamic_pvs.end()) {
                    epics::pvDatabase::PVRecordPtr pv_record = it->second;
                    pv_record->lock();
                    try {
                        // 检查是标量还是结构体
                        epics::pvData::PVScalarPtr pvValue = pv_record->getPVStructure()->getSubField<epics::pvData::PVScalar>("value");
                        if (pvValue) {
                            addScalarToJsonObject(doc, allocator, pv_name, pvValue);
                        } else {
                            // 结构体类型 - 添加所有字段
                            rapidjson::Value pv_obj(rapidjson::kObjectType);
                            epics::pvData::PVStructurePtr pv_struct = pv_record->getPVStructure();
                            epics::pvData::PVFieldPtrArray const & field_array = pv_struct->getPVFields();
                            epics::pvData::StringArray const & field_names = pv_struct->getStructure()->getFieldNames();
                            
                            for (size_t i = 0; i < field_array.size(); i++) {
                                epics::pvData::PVScalarPtr field = std::tr1::dynamic_pointer_cast<epics::pvData::PVScalar>(field_array[i]);
                                if (field) {
                                    addScalarToJsonObject(pv_obj, allocator, field_names[i], field);
                                }
                            }
                            doc.AddMember(rapidjson::Value(pv_name.c_str(), allocator).Move(), pv_obj, allocator);
                        }
                    } catch (...) {}
                    pv_record->unlock();
                }
            }
        }
        
        if (doc.MemberCount() > 0) {
            rapidjson::StringBuffer buffer;
            rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
            doc.Accept(writer);
            std::string json_string = buffer.GetString();
            
            // 更新 MonitorStream PV
            lock();
            try {
                beginGroupPut();
                pvMonitorStream->put(json_string);
                endGroupPut();
            } catch (...) {}
            unlock();
        }
    }
}
