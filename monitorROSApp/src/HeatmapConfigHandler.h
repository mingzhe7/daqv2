#ifndef HEATMAP_CONFIG_HANDLER_H
#define HEATMAP_CONFIG_HANDLER_H

#include <string>
#include <memory>
#include <pv/pvDatabase.h>
#include <pv/pvData.h>
#include <pv/standardPVField.h>

class HeatmapController; // 前向声明，避免循环包含

/**
 * @class HeatmapConfigHandler
 * @brief 监听 TPX4:Heatmap:Config PV，解析配置JSON并分发给 HeatmapController。
 */
class HeatmapConfigHandler : public epics::pvDatabase::PVRecord
{
public:
    /**
     * @brief 工厂方法，创建此EPICS记录。
     * @param recordName PV的全名 (e.g., "TPX4:Heatmap:Config")
     * @param controller 指向主控制器对象的共享指针
     * @return 一个指向新创建记录的共享指针
     */
    static std::tr1::shared_ptr<HeatmapConfigHandler> create(
        std::string const & recordName, 
        std::shared_ptr<HeatmapController> controller);
    
    virtual ~HeatmapConfigHandler() {}

    // EPICS框架调用的标准接口
    virtual void process();
    virtual bool init();
    virtual void destroy() {}

private:
    HeatmapConfigHandler(std::string const & recordName,
                         epics::pvData::PVStructurePtr const & pvStructure,
                         std::shared_ptr<HeatmapController> controller);

    // 指向要控制的目标对象
    std::shared_ptr<HeatmapController> m_controller;
    
    // 指向PV内部数据结构的指针
    epics::pvData::PVStringPtr pvValue;
};

typedef std::tr1::shared_ptr<HeatmapConfigHandler> HeatmapConfigHandlerPtr;

#endif // HEATMAP_CONFIG_HANDLER_H
