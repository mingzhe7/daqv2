// ImagePublisher 实现
#include "ImagePublisher.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iostream>

#include <epicsTime.h>
#include <pv/ntndarray.h>
#include <pv/pvTimeStamp.h>

using namespace epics::pvData;
using namespace epics::pvDatabase;

ImagePublisher::ImagePublisher(std::string const & recordName,
                             PVStructurePtr const & pvStructure)
: PVRecord(recordName, pvStructure)
{
    pvNTNDArray = pvStructure;
}

std::shared_ptr<ImagePublisher> ImagePublisher::create(std::string const & recordName)
{
    auto nt = epics::nt::NTNDArray::createBuilder()->addTimeStamp()->create();
    PVStructurePtr pv = nt->getPVStructure();

    std::shared_ptr<ImagePublisher> record(new ImagePublisher(recordName, pv));
    if (!record->init()) {
        std::cerr << "[ImagePublisher::create] Failed to init PVRecord for " << recordName << std::endl;
        return nullptr;
    }
    return record;
}

bool ImagePublisher::init()
{
    // 【关键修复】必须调用 initPVRecord() 来正确初始化 PVRecordStructure
    // 如果不调用此方法，访问 PV 时会导致空指针解引用和段错误
    std::cout << "[ImagePublisher::init] 调用 initPVRecord()..." << std::endl;
    initPVRecord();

    // 验证初始化是否成功
    if (!getPVRecordStructure()) {
        std::cerr << "[ImagePublisher::init] 错误: PVRecordStructure 初始化失败!" << std::endl;
        return false;
    }

    std::cout << "[ImagePublisher::init] PVRecordStructure 初始化成功" << std::endl;
    return true;
}

void ImagePublisher::process() {
    PVRecord::process();
}

void ImagePublisher::setFieldSelectionCallback(std::function<void(const std::string&, const std::string&, const std::string&)> cb) {
    m_fieldSelectionCallback = cb;
}

void ImagePublisher::setModeSelectionCallback(std::function<void(int)> cb) {
    m_modeSelectionCallback = cb;
}

void ImagePublisher::updateHeatmap(const std::vector<double>& data, const std::vector<int>& dims) {
    std::cout << "[DEBUG updateHeatmap] 进入函数, 数据大小=" << data.size()
              << ", 维度数=" << dims.size() << std::endl;

    if (!pvNTNDArray) {
        std::cerr << "[DEBUG updateHeatmap] 错误: pvNTNDArray为空!" << std::endl;
        return;
    }

    auto ntArray = epics::nt::NTNDArray::wrap(pvNTNDArray);
    if (!ntArray) {
        std::cerr << "[ImagePublisher] Invalid NTNDArray structure, aborting update." << std::endl;
        return;
    }

    static std::atomic<int> s_uniqueId{0};

    this->lock();
    try {
        // 开始批量修改 - 通知PVAccess我们要更新数据
        this->beginGroupPut();
        std::cout << "[DEBUG updateHeatmap] 调用beginGroupPut()" << std::endl;

        PVUnionPtr valueUnion = ntArray->getValue();
        PVDoubleArrayPtr doubleArray;

        if (valueUnion) {
            // 检查Union的选择状态
            int selectedIndex = valueUnion->getSelectedIndex();
            std::cout << "[DEBUG updateHeatmap] valueUnion selectedIndex=" << selectedIndex << std::endl;

            if (selectedIndex == epics::pvData::PVUnion::UNDEFINED_INDEX) {
                // Union未初始化，需要先选择类型
                std::cout << "[DEBUG updateHeatmap] Union未初始化，使用select()方法" << std::endl;
                // 使用select方法而不是直接set，这会创建并选择正确的类型
                valueUnion->select<PVDoubleArray>("doubleValue");
                doubleArray = valueUnion->get<PVDoubleArray>();
                std::cout << "[DEBUG updateHeatmap] 通过select()创建doubleArray" << std::endl;
            } else {
                // Union已经有选择，直接获取
                doubleArray = valueUnion->get<PVDoubleArray>();
                if (!doubleArray) {
                    std::cout << "[DEBUG updateHeatmap] Union已选择但不是doubleArray，重新选择" << std::endl;
                    valueUnion->select<PVDoubleArray>("doubleValue");
                    doubleArray = valueUnion->get<PVDoubleArray>();
                }
            }
        }

        if (!doubleArray) {
            std::cerr << "[DEBUG updateHeatmap] 错误: 无法获取或创建doubleArray!" << std::endl;
            this->endGroupPut();
            this->unlock();
            return;
        }

        // 填充数据到doubleArray
        if (data.empty()) {
            doubleArray->setLength(0);
            std::cout << "[DEBUG updateHeatmap] 设置doubleArray长度为0 (空数据)" << std::endl;
        } else {
            shared_vector<double> buffer(data.size());
            std::copy(data.begin(), data.end(), buffer.begin());
            const shared_vector<const double> frozen(freeze(buffer));
            doubleArray->replace(frozen);
            std::cout << "[DEBUG updateHeatmap] 填充doubleArray, 大小=" << data.size() << std::endl;

            // 打印前几个数据点用于调试
            if (data.size() > 0) {
                std::cout << "[DEBUG updateHeatmap] 数据前5个值: ";
                for (size_t i = 0; i < std::min(size_t(5), data.size()); ++i) {
                    std::cout << data[i] << " ";
                }
                std::cout << std::endl;
            }
        }

        auto uncompressedSize = ntArray->getUncompressedDataSize();
        auto compressedSize = ntArray->getCompressedDataSize();
        std::int64_t bytes = static_cast<std::int64_t>(data.size() * sizeof(double));
        if (uncompressedSize) uncompressedSize->put(bytes);
        if (compressedSize) compressedSize->put(bytes);

        PVStructureArrayPtr dimArray = ntArray->getDimension();
        if (dimArray) {
            if (dims.empty()) {
                dimArray->setLength(0);
                std::cout << "[DEBUG updateHeatmap] 设置dimArray长度为0 (空维度)" << std::endl;
            } else {
                shared_vector<PVStructurePtr> dimValues(dims.size());
                StructureConstPtr dimStruct = dimArray->getStructureArray()->getStructure();
                for (size_t i = 0; i < dims.size(); ++i) {
                    PVStructurePtr dim = getPVDataCreate()->createPVStructure(dimStruct);
                    dim->getSubField<PVInt>("size")->put(dims[i]);
                    dim->getSubField<PVInt>("offset")->put(0);
                    dim->getSubField<PVInt>("fullSize")->put(dims[i]);
                    dim->getSubField<PVInt>("binning")->put(1);
                    dim->getSubField<PVBoolean>("reverse")->put(false);
                    dimValues[i] = dim;
                }
                const shared_vector<const PVStructurePtr> frozenDims(freeze(dimValues));
                dimArray->replace(frozenDims);
                std::cout << "[DEBUG updateHeatmap] 设置dimArray, 维度数=" << dims.size() << std::endl;
            }
        }

        PVIntPtr uniqueId = ntArray->getUniqueId();
        if (uniqueId) {
            uniqueId->put(++s_uniqueId);
            std::cout << "[DEBUG updateHeatmap] 设置uniqueId=" << s_uniqueId << std::endl;
        }

        epics::pvData::PVTimeStamp pvTimeStamp;
        if (pvTimeStamp.attach(ntArray->getDataTimeStamp())) {
            epicsTimeStamp ets;
            epicsTimeGetCurrent(&ets);
            epics::pvData::TimeStamp ts(
                static_cast<int64_t>(ets.secPastEpoch) + epics::pvData::posixEpochAtEpicsEpoch,
                static_cast<int32_t>(ets.nsec)
            );
            pvTimeStamp.set(ts);
        }

        // 结束批量修改 - 触发PVAccess通知客户端
        this->endGroupPut();
        std::cout << "[DEBUG updateHeatmap] 调用endGroupPut()" << std::endl;

        PVRecord::process();
        std::cout << "[DEBUG updateHeatmap] 数据更新完成，已调用process()" << std::endl;
    } catch (const std::exception& ex) {
        std::cerr << "[ImagePublisher] Failed to publish image: " << ex.what() << std::endl;
    } catch (...) {
        std::cerr << "[ImagePublisher] Unknown error while publishing image." << std::endl;
    }
    this->unlock();
}
void ImagePublisher::publishAvailableFields(const std::vector<std::string>&) {}
void ImagePublisher::publishCurrentFields(const std::string&, const std::string&, const std::string&) {}
void ImagePublisher::publishMode(int) {}
void ImagePublisher::publishStatus(const std::string&) {}
void ImagePublisher::publishError(const std::string&) {}
