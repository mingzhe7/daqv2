/**
 * Filename: kafka_utils.h
 * Desc: 定义全局共享的 Kafka 工具和对象。
 */
#ifndef KAFKA_UTILS_H
#define KAFKA_UTILS_H

#include "librdkafka/rdkafkacpp.h"
#include <iostream>

class GlobalDeliveryReportCb : public RdKafka::DeliveryReportCb {
public:
    /**
     * @brief 这是回调函数，当消息成功送达或最终失败时被 Kafka 后台线程调用。
     * @param message 包含送达状态信息的消息对象。
     */
    void dr_cb(RdKafka::Message &message) override;
};

extern GlobalDeliveryReportCb ex_dr_cb;

class SilentKafkaEventCb : public RdKafka::EventCb {
public:
    void event_cb(RdKafka::Event& event) override;
};

extern SilentKafkaEventCb silent_kafka_event_cb;

#endif // KAFKA_UTILS_H
