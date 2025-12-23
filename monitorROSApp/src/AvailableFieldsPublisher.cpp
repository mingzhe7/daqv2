// AvailableFieldsPublisher.cpp
#include "AvailableFieldsPublisher.h"

AvailableFieldsPublisher::AvailableFieldsPublisher(const std::string& recordName,
                                                   const epics::pvData::PVStructurePtr& pvStructure)
    : epics::pvDatabase::PVRecord(recordName, pvStructure)
{
    pvValue_ = pvStructure->getSubField<epics::pvData::PVStringArray>("value");
}

AvailableFieldsPublisher::shared_pointer
AvailableFieldsPublisher::create(const std::string& recordName,
                                 const std::vector<std::string>& fields)
{
    using namespace epics::pvData;

    auto structure = getStandardPVField()->scalarArray(pvString, "");
    PVStructurePtr pvStructure = getPVDataCreate()->createPVStructure(structure);

    shared_pointer record(new AvailableFieldsPublisher(recordName, pvStructure));
    if (!record->init()) {
        record.reset();
        return record;
    }

    record->setFields(fields);
    return record;
}

bool AvailableFieldsPublisher::init()
{
    initPVRecord();
    return (getPVRecordStructure() != nullptr);
}

void AvailableFieldsPublisher::setFields(const std::vector<std::string>& fields)
{
    if (!pvValue_) return;

    epics::pvData::PVStringArray::svector arr(fields.size());
    for (size_t i = 0; i < fields.size(); ++i) {
        arr[i] = fields[i];
    }

    lock();
    try {
        beginGroupPut();
        pvValue_->replace(freeze(arr));
        endGroupPut();
        unlock();
    } catch (...) {
        unlock();
        throw;
    }

    process();
}

