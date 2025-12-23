/**
 * Filename: kafka_utils.cpp
 * Desc: 实现 Kafka 工具和对象的具体逻辑。
 */
#include "kafka_utils.h"

void GlobalDeliveryReportCb::dr_cb(RdKafka::Message &message) {
    if (message.err()) {
        std::cerr << "% Global CB: Message delivery failed for topic " 
                  << message.topic_name() << ": " 
                  << message.errstr() << std::endl;
    }
    //发送成功
    // else {
    //     std::cout << "% Global CB: Message delivered successfully to offset "
    //               << message.offset() << std::endl;
    // }
}

GlobalDeliveryReportCb ex_dr_cb;