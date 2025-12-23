#ifndef IMAGE_PUBLISHER_H
#define IMAGE_PUBLISHER_H

#include <string>
#include <vector>
#include <functional>
#include <memory>
#include <map>

// EPICS base 7.0.9 正确的头文件
#include <pv/pvDatabase.h>
#include <pv/standardPVField.h>
#include <pv/pvData.h>

// 使用EPICS命名空间
namespace pvd = epics::pvData;
namespace pvdb = epics::pvDatabase;

/**
 * @class ImagePublisher
 * @brief 负责通过EPICS PVAccess发布NTNDArray格式的图像数据
 *
 * 此类专门用于发布热力图/直方图等图像数据，支持1D/2D/3D数据格式。
 * 由HeatmapController调用以发布GPU处理后的图像数据。
 */
class ImagePublisher : public pvdb::PVRecord
{
public:
    /**
     * @brief 工厂方法，创建此EPICS记录的标准方式
     * @param recordName PV的名称
     * @return 一个指向新创建记录的共享指针
     */
    static std::shared_ptr<ImagePublisher> create(std::string const & recordName);

    virtual ~ImagePublisher() {}

    // --- EPICS 框架调用的标准接口 ---
    virtual void process();
    virtual bool init();  // 必须正确实现以调用 initPVRecord()
    virtual void destroy() {}

    // --- 应用层接口 (由 HeatmapController 调用) ---
    void setFieldSelectionCallback(std::function<void(const std::string&, const std::string&, const std::string&)> cb);
    void setModeSelectionCallback(std::function<void(int)> cb);

    void updateHeatmap(const std::vector<double>& data, const std::vector<int>& dims);
    void publishAvailableFields(const std::vector<std::string>& fields);
    void publishCurrentFields(const std::string& x, const std::string& y, const std::string& z);
    void publishMode(int mode);
    void publishStatus(const std::string& status);
    void publishError(const std::string& error_msg);

private:
    ImagePublisher(std::string const & recordName,
                  pvd::PVStructurePtr const & pvStructure);

    // 回调函数
    std::function<void(const std::string&, const std::string&, const std::string&)> m_fieldSelectionCallback;
    std::function<void(int)> m_modeSelectionCallback;

    // 指向 PV 内部数据结构的指针，用于快速访问
    pvd::PVStringPtr pvSelectX;
    pvd::PVStringPtr pvSelectY;
    pvd::PVStringPtr pvSelectZ;
    pvd::PVIntPtr    pvModeSet;

    pvd::PVStringPtr pvCurrentX;
    pvd::PVStringPtr pvCurrentY;
    pvd::PVStringPtr pvCurrentZ;
    pvd::PVIntPtr    pvMode;

    pvd::PVStringArrayPtr pvAvailableFields;
    pvd::PVStringPtr pvStatus;
    pvd::PVStringPtr pvError;

    pvd::PVStructurePtr pvNTNDArray;
};

// 定义一个类型别名，方便使用
typedef std::shared_ptr<ImagePublisher> ImagePublisherPtr;

#endif // IMAGE_PUBLISHER_H
