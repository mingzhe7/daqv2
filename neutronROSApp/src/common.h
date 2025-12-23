#ifndef common_h
#define common_h 1

#define DEVICENUM 1
#define ALIVEINTERVAL 1000000

#define RINGSIZE 100000000
#define POOLSIZE 100
#define POOLLENGTH 2000000
#define QUEUESIZE 100

#define RECVLENGTH 64000
#define MAXEVENTLENGTH 65534

#define RAWBUFFER 100000000
#define EVENTBUFFER 100000000
#define METABUFFER 10000000
#define RAWMERGE 4
#define METARESERVE 20
#define BROKERS "127.0.0.1"
#define RAWTOPIC "Test00-Raw"
#define EVENTTOPIC "Test00-Event"
#define METATOPIC "Test00-Meta"
#define TOPICSET "both"
#define METAON 1

#define ROSDEBUG 1

#endif
