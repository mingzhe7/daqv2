#ifndef metaProducer_h 
#define metaProducer_h 1
/**
 *  Filename: metaProducer.h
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
#include "MetaData_generated.h"

class metaStruct {
    public:
        metaStruct();
        ~metaStruct();
        int clear();
        uint32_t packID;
        uint64_t pID;
        uint32_t devID;
        std::string devName;
        uint32_t size;
        std::vector<double> *pValue; //double correspond to 64bit in both IA32 and AMD64 arch
        std::vector<uint64_t> *pNano;
        std::vector<uint64_t> *pSec;
        std::vector<int32_t> *pValid;
        uint32_t runNumber;
};

class metaProducer {
    public:
        metaProducer(ringPointer* p);
        virtual ~metaProducer();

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
                        std::cout << "% meta Message delivery failed: " << message.errstr() << std::endl;
                    }
                    else {
                        //std::cout << "% meta Message delivered to topic " << message.topic_name() << " [" << message.partition() << "] at offset " << message.offset() << std::endl;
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
        uint32_t packID, deviceID, size, runNumber;
        std::string deviceName;
        std::vector<double> *pV;
        std::vector<uint64_t> *pN, *pS;
        std::vector<int32_t> *pValid;
        volatile bool runCtrl;
        std::thread *t0;

        config::configManager *pConfig;
        std::string tmpString;
        int tmpInt;
        double tmpFloat;
};

#endif
