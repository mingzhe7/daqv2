#ifndef eventProducer_h 
#define eventProducer_h 1
/**
 *  Filename: eventProducer.h
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */

#include <iostream>
#include <string>
#include <thread>

#if _AIX
#include <unistd.h>
#endif

#include "ringPointer.h"
#include "configManager.h"
#include "librdkafka/rdkafkacpp.h"
#include "flatbuffers/flatbuffers.h"
#include "EventData_generated.h"

class eventStruct {
    public:
        eventStruct();
        ~eventStruct();
        int clear();
        uint64_t pID;
        std::vector<uint32_t> *pTOF;
        std::vector<uint32_t> *pPOS;
        uint32_t size;
        uint32_t devId;
        std::string devName;
};

class eventProducer {
    public:
        eventProducer(ringPointer* p);
        virtual ~eventProducer();

        int init();
        int release();
        int configure();
        int exit();
        int start();
        int stop();

    private:
        int run();
        int sendMessage();
        int done();

    public:
        class ExampleDeliveryReportCb : public RdKafka::DeliveryReportCb {
            public:
                void dr_cb (RdKafka::Message &message) {
                    // If message.err() is non-zero the message delivery failed permanently for the message.
                    if (message.err()) {
                        std::cout << "% event Message delivery failed: " << message.errstr() << std::endl;
                    }
                    else {
                        //std::cout << "% event Message delivered to topic " << message.topic_name() << " [" << message.partition() << "] at offset " << message.offset() << std::endl;
                    }
                }
        };

    private:
        std::string brokers;
        std::string topic;
        RdKafka::Conf *conf;
        ExampleDeliveryReportCb ex_dr_cb;
        RdKafka::Producer *producer;
        flatbuffers::FlatBufferBuilder *builder;
        std::string errstr;

        ringPointer *pPointer;
        void **pMessage;
        uint64_t key, *pID, pulseID;
        std::vector<uint32_t> *pTOF, *pPOS;
        uint32_t size, devId;
        std::string devName;
        volatile bool runCtrl;
        std::thread *t0;

        config::configManager *pConfig;
        std::string tmpString;
        int tmpInt;
        double tmpFloat;
};

#endif
