#ifndef CONFIG_PARSER_H
#define CONFIG_PARSER_H

#include <string>
#include <memory>
#include <map>
#include <mutex>
#include <vector>
#include <atomic>

#include <epicsThread.h>
#include <pv/pvDatabase.h>
#include <pv/pvData.h>
#include <pv/standardPVField.h>
#include "rapidjson/document.h"

class rosMonitor;
namespace config { 
    class configManager; 
}

// 前向声明
class ConfigParser;

// 用于存储PV字段到configManager路径的映射
struct FieldMapping {
    std::string field_name;
    std::string config_path;
    double update_interval;  // 更新间隔（秒）
    
    // 位字段提取参数（可选）
    bool use_bit_extraction;  // 是否启用位提取
    int bit_index;            // 提取单个位（0-31），-1表示不使用
    int bit_start;            // 位范围起始（0-31），-1表示不使用
    int bit_end;              // 位范围结束（0-31），-1表示不使用
    
    FieldMapping() : update_interval(1.0), use_bit_extraction(false), 
                     bit_index(-1), bit_start(-1), bit_end(-1) {}
};

struct PVMapping {
    std::string pv_name;
    std::string config_path;  // 对于标量PV
    std::vector<FieldMapping> fields;  // 对于结构体PV
    double update_interval;
    bool is_structure;
};

// 回调函数类型：当 rosMonitor 读取到值后调用
// 参数：param_name（参数名），value（读取到的值），user_data（ConfigParser指针）
typedef void (*ReadResultCallback)(const std::string& param_name, const std::string& value, void* user_data);

class ConfigParser : public epics::pvDatabase::PVRecord
{
public:
    static std::tr1::shared_ptr<ConfigParser> create(
        std::string const & recordName, 
        rosMonitor* p_ros_monitor,
        std::string const & pvConfigFilePath = "",
        std::string const & mappingFilePath = "");
    
    // 新增：使用外部 PVStructure 创建
    static std::tr1::shared_ptr<ConfigParser> createWithPVStructure(
        std::string const & recordName,
        epics::pvData::PVStructurePtr const & pvStructure,
        rosMonitor* p_ros_monitor,
        std::string const & pvConfigFilePath = "",
        std::string const & mappingFilePath = "");
    
    virtual ~ConfigParser();

    virtual void process();
    virtual bool init();  // 声明完整实现
    virtual void destroy(); // [修改] 需要实现destroy来停止线程

    //  启动和停止监控线程的公共方法
    void startMonitoring();
    void stopMonitoring();
    
    //  设置 configManager 指针
    void setConfigManager(config::configManager* pConfigMgr);
    
    //  获取读取结果的回调函数（给 rosMonitor 使用）
    static ReadResultCallback getReadResultCallback();
    
    //  处理读取结果的静态回调（rosMonitor 调用此函数）
    static void onReadResult(const std::string& param_name, const std::string& value, void* user_data);
    
    //  处理读取结果的实例方法
    void handleReadResult(const std::string& param_name, const std::string& value);

    // 公开字段访问（用于外部重新映射到不同的 PVStructure）
    epics::pvData::PVStringPtr pvRequest;
    epics::pvData::PVStringPtr pvResponse;
    epics::pvData::PVStringPtr pvMonitorStream;

private:
    ConfigParser(std::string const & recordName,
                 epics::pvData::PVStructurePtr const & pvStructure,
                 rosMonitor* p_ros_monitor,
                 std::string const & pvConfigFilePath,
                 std::string const & mappingFilePath);

    //  从JSON文件加载PV配置并创建
    bool loadPvConfigFromJson(const std::string& configFilePath);
    
    //  从JSON文件加载PV到configManager的映射关系
    bool loadPvMappingFromJson(const std::string& mappingFilePath);
    
    //  从configManager更新单个PV的值
    void updatePvFromConfigManager(const std::string& pv_name);

    //  将 PV 当前值回写到 configManager
    void syncPvToConfigManager(const std::string& pv_name, epics::pvDatabase::PVRecord& pv_record);
    
    // [修改] 元命令处理函数
    std::string handleWritePv(const rapidjson::Value& params);
    std::string handleReadPv(const rapidjson::Value& params);
    //  监控命令处理函数
    std::string handleStartMonitoring(const rapidjson::Value& params);
    std::string handleStopMonitoring(const rapidjson::Value& params);

    //  后台线程相关
    void monitorLoop();
    static void threadEntryPoint(void* arg);
    
    //  PV配置文件路径
    std::string m_pv_config_file_path;
    std::string m_mapping_file_path;

    rosMonitor* m_ros_monitor;
    config::configManager* m_config_manager;  // configManager 指针
    
    // 动态PV列表
    std::map<std::string, epics::pvDatabase::PVRecordPtr> m_dynamic_pvs;
    std::mutex m_pv_map_mutex;

    //  PV到configManager路径的映射
    std::map<std::string, PVMapping> m_pv_mappings;
    std::mutex m_mapping_mutex;
    
    //  存储待处理的读取请求
    // key: 请求ID或参数名, value: 原始请求字符串
    std::map<std::string, std::string> m_pending_read_requests;
    std::mutex m_read_request_mutex;

    //  监控线程状态
    epicsThreadId m_monitor_thread;
    std::atomic<bool> m_monitoring_active;
    double m_monitor_interval_sec;
    std::vector<std::string> m_monitored_pvs;
    std::mutex m_monitor_list_mutex;
};

typedef std::tr1::shared_ptr<ConfigParser> ConfigParserPtr;

#endif // CONFIG_PARSER_H
