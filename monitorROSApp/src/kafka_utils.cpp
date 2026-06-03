/**
 * Filename: kafka_utils.cpp
 * Desc: 实现 Kafka 工具和对象的具体逻辑。
 */
#include "kafka_utils.h"

void GlobalDeliveryReportCb::dr_cb(RdKafka::Message &message) {
    (void)message;
}

GlobalDeliveryReportCb ex_dr_cb;

void SilentKafkaEventCb::event_cb(RdKafka::Event& event) {
    (void)event;
}

SilentKafkaEventCb silent_kafka_event_cb;
