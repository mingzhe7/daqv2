// AvailableFieldsPublisher.h
#pragma once

#include <string>
#include <vector>
#include <pv/pvDatabase.h>
#include <pv/pvData.h>
#include <pv/standardPVField.h>

/**
 * @brief 发布可用字段列表的PVA PVRecord: <prefix>:AvailableFields
 */
class AvailableFieldsPublisher : public epics::pvDatabase::PVRecord
{
public:
    typedef std::tr1::shared_ptr<AvailableFieldsPublisher> shared_pointer;

    static shared_pointer create(const std::string& recordName,
                                 const std::vector<std::string>& fields);

    bool init() override;
    void process() override { epics::pvDatabase::PVRecord::process(); }

    void setFields(const std::vector<std::string>& fields);

private:
    AvailableFieldsPublisher(const std::string& recordName,
                             const epics::pvData::PVStructurePtr& pvStructure);

    epics::pvData::PVStringArrayPtr pvValue_;
};

