/*
 * librdkafka - Apache Kafka C library
 *
 * Copyright (c) 2019, Magnus Edenhill
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

/**
 * Apache Kafka producer
 * using the Kafka driver from librdkafka
 * (https://github.com/edenhill/librdkafka)
 */

/*
 * Typical include path in a real application would be
 * #include <librdkafka/rdkafkacpp.h>
 */
#include "common.h"
#include "metaProducer.h"

using namespace Data::Detector;
using namespace std;

metaStruct::metaStruct() {
    pValue = new std::vector<double>(METARESERVE);
    pNano = new std::vector<uint64_t>(METARESERVE);
    pSec = new std::vector<uint64_t>(METARESERVE);
    pValid = new std::vector<int32_t>(METARESERVE);
}

metaStruct::~metaStruct() {
}

int metaStruct::clear() {
    pValue->clear();
    pNano->clear();
    pSec->clear();
    pValid->clear();
    return 0;
}

metaProducer::metaProducer(ringPointer* p) {
    pPointer = p;
    runCtrl = false;
    pConfig = config::configManager::getInstance();
    key = 0;
}

metaProducer::~metaProducer() {
}

int metaProducer::init() {
    builder = new flatbuffers::FlatBufferBuilder(METABUFFER);
    return 0;
}

int metaProducer::release() {
    delete builder;
    return 0;
}

int metaProducer::configure() {
    tmpString = "";
    pConfig->getParamString(0, "BrokerIP", tmpString);
    cout << "metaProducer param Brokers: " << tmpString << endl;
    if(tmpString != "")
        brokers = tmpString;
    else
        brokers = BROKERS;

    tmpString = "";
    pConfig->getParamString(0, "MetaTopic", tmpString);
    cout << "metaProducer param MetaTopic: " << tmpString << endl;
    if(tmpString != "")
        topic = tmpString;
    else
        topic = METATOPIC;

    conf = RdKafka::Conf::create(RdKafka::Conf::CONF_GLOBAL);
    if(conf->set("bootstrap.servers", brokers, errstr) != RdKafka::Conf::CONF_OK) {
        std::cerr << errstr << std::endl;
        return -1;
    }

    if(conf->set("dr_cb", &ex_dr_cb, errstr) != RdKafka::Conf::CONF_OK) {
        std::cerr << errstr << std::endl;
        return -1;
    }

    // for producer individual topic/partition limit, set to 10MB
    if(conf->set("message.max.bytes", "10000000", errstr) != RdKafka::Conf::CONF_OK) {
        std::cerr << errstr << std::endl;
        return -1;
    }

    // for producer all shared topic/partition total size limit
    //if(conf->set("queue.buffering.max.messages", "1000", errstr) != RdKafka::Conf::CONF_OK) {
    //    std::cerr << errstr << std::endl;
    //    return -1;
    //}

    producer = RdKafka::Producer::create(conf, errstr);
    if(!producer) {
        std::cerr << "Failed to create producer: " << errstr << std::endl;
        return -1;
    }

    return 0;
}

int metaProducer::exit() {
    delete producer;
    delete conf;
    return 0;
}

int metaProducer::start() {
    runCtrl = true;
    t0 = new thread(&metaProducer::run, this);
    cout << "metaProducer start." << endl;
    return 0;
}

int metaProducer::stop() {
    runCtrl = false;
    t0->join();
    done();
    cout << "metaProducer stop." << endl;
    return 0;
}

int metaProducer::run() {

    while(runCtrl) {
        // only this thread and one other writing thread modify the usedSize
        pMessage = pPointer->getReadPointer();
        if(pMessage == NULL) {
            //cout << "metaProducer getReadPtr NULL. " << endl;
            pPointer->wait(20000);
            continue;
        }
        else {
            //cout << "metaProducer getReadPtr. " << endl;
            packID = ((metaStruct*)(*pMessage))->packID;
            pulseID = ((metaStruct*)(*pMessage))->pID;
            deviceID = ((metaStruct*)(*pMessage))->devID;
            deviceName = ((metaStruct*)(*pMessage))->devName;
            pV = (std::vector<double> *)(((metaStruct*)(*pMessage))->pValue);
            pN = (std::vector<uint64_t> *)(((metaStruct*)(*pMessage))->pNano);
            pS = (std::vector<uint64_t> *)(((metaStruct*)(*pMessage))->pSec);
            pValid = (std::vector<int32_t> *)(((metaStruct*)(*pMessage))->pValid);
            size = ((metaStruct*)(*pMessage))->size;
            runNumber = ((metaStruct*)(*pMessage))->runNumber;
            //size = pV->size();
            auto o_MetaData = CreateMetaDataDirect(*builder, pulseID, deviceID, deviceName.c_str(), pV, pN, pS, packID, pValid, size, runNumber); // follow the order in schema
            builder->Finish(o_MetaData);
            //(metaStruct*)(*pMessage)->clear();
            pPointer->afterRead();
            sendMessage();
        }
    }
    return 0;
}

int metaProducer::sendMessage() {
    /*
     * Send/Produce message.
     * This is an asynchronous call, on success it will only
     * enqueue the message on the internal producer queue.
     * The actual delivery attempts to the broker are handled
     * by background threads.
     * The previously registered delivery report callback
     * is used to signal back to the application when the message
     * has been delivered (or failed permanently after retries).
     */
    retry:
        RdKafka::ErrorCode err =
            producer->produce(
                    /* Topic name */
                    topic,
                    /* Any Partition: the builtin partitioner will be
                     * used to assign the message to a topic based
                     * on the message key, or random partition if
                     * the key is not set. */
                    RdKafka::Topic::PARTITION_UA,
                    /* Make a copy of the value */
                    RdKafka::Producer::RK_MSG_COPY /* Copy payload */,
                    /* Value */
                    //const_cast<char *>(line.c_str()), line.size(),
                    builder->GetBufferPointer(), builder->GetSize(),
                    /* Key */
                    &key, 8,
                    //NULL, 0,
                    /* Timestamp (defaults to current time) */
                    0,
                    /* Message headers, if any */
                    NULL,
                    /* Per-message opaque value passed to
                     * delivery report */
                    NULL);

        if(err != RdKafka::ERR_NO_ERROR) {
            std::cerr << "% Failed to produce to topic " << topic << ": " << RdKafka::err2str(err) << std::endl;
            if(err == RdKafka::ERR__QUEUE_FULL) {
                /* If the internal queue is full, wait for
                 * messages to be delivered and then retry.
                 * The internal queue represents both
                 * messages to be sent and messages that have
                 * been sent or failed, awaiting their
                 * delivery report callback to be called.
                 *
                 * The internal queue is limited by the
                 * configuration property
                 * queue.buffering.max.messages */
                producer->poll(1000/*block for max 1000ms*/);
                goto retry;
            }
    
        } else {
            //std::cerr << "% Enqueued message (" << builder->GetSize() << " bytes) " << "for topic " << topic << std::endl;
        }

    /* A producer application should continually serve
     * the delivery report queue by calling poll()
     * at frequent intervals.
     * Either put the poll call in your main loop, or in a
     * dedicated thread, or call it after every produce() call.
     * Just make sure that poll() is still called
     * during periods where you are not producing any messages
     * to make sure previously produced messages have their
     * delivery report callback served (and any other callbacks
     * you register). */
    producer->poll(0);
    builder->Clear();
    return 0;
}

int metaProducer::done() {
    /* Wait for final messages to be delivered or fail.
     * flush() is an abstraction over poll() which
     * waits for all messages to be delivered. */
    std::cerr << "% Flushing final meta messages..." << std::endl;
    producer->flush(2000 /* wait for max 2 seconds */);

    if(producer->outq_len() > 0) {
        std::cerr << "% " << producer->outq_len() << " message(s) were not delivered" << std::endl;
    }

    return 0;
}
