TOP=../..

SRC_DIR_NR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
TOP_ABS_NR := $(abspath $(SRC_DIR_NR)/../..)

all: cudaRing1D rosBase
install: cudaRing1D

cudaRing1D: $(SRC_DIR_NR)/cudaRing1D.cu
	nvcc -g -Xcompiler -fPIC -shared -o $(SRC_DIR_NR)/libcudaRing1D.so $(SRC_DIR_NR)/cudaRing1D.cu
	cp -f $(SRC_DIR_NR)/libcudaRing1D.so $(TOP_ABS_NR)/lib/linux-aarch64/
	rm -f $(SRC_DIR_NR)/libcudaRing1D.so


rosBase:

include $(TOP)/configure/CONFIG
#----------------------------------------
#  ADD MACRO DEFINITIONS AFTER THIS LINE
#=============================
#	nvcc -Xcompiler -fPIC -shared -o libcudaRing1D.so cudaRing1D.cu
#nvcc -g -G -O0 -Xcompiler -fPIC -shared -o libcudaRing1D.so cudaRing1D.cu
#=============================

# neutronROS.dbd will be created and installed
DBD += neutronROS.dbd

# neutronROS.dbd will be made up from these files:
neutronROS_DBD += base.dbd

# Include dbd files from all support applications:
#neutronROS_DBD += xxx.dbd
neutronROS_DBD += asyn.dbd
##neutronROS_DBD += asynROSDriver.dbd

#=============================

# Build IOC Liberay
LIBRARY_IOC = neutronROSSupport

# add include files
INC += asynServer.h
INC += smBase.h
INC += rosDevice.h
INC += configManager.h
INC += jsonDocument.h
INC += rbcpConfigBase.h
INC += dataPackerBase.h
INC += eventBuilderBase.h
INC += dataRing.h
INC += ringBuffer.h
INC += ringPointer.h
INC += semaphore.h
# INC += eventProducer.h
INC += EventData_generated.h
# INC += rawProducer.h
INC += RawData_generated.h
INC += metaProducer.h
INC += MetaData_generated.h
INC += common.h
INC += cudaRing.hpp
INC += cudaRing.hpp

#INC += cudaRing.inl
INC += cudaRing1D.h
INC += baseProducer.h
INC += baseDataStructs.h

# Add all the support libraries needed by this IOC
#neutronROSSupport_LIBS += epicsBase
neutronROSSupport_LIBS += asyn
neutronROSSupport_LIBS += $(EPICS_BASE_IOC_LIBS)
neutronROSSupport_LIBS += rdkafka++
# CUDA 自定义共享库通过 SYS_LIBS 链接，避免 EPICS 查找 .a 静态库
neutronROSSupport_SYS_LIBS += cudaRing1D
neutronROSSupport_SYS_LIBS += cudart

#neutronROSSupport_SRCS += asynROSRegister.cpp
neutronROSSupport_SRCS += asynServer.cpp
neutronROSSupport_SRCS += configManager.cpp
neutronROSSupport_SRCS += jsonDocument.cpp
neutronROSSupport_SRCS += smBase.cpp
neutronROSSupport_SRCS += rosDevice.cpp
neutronROSSupport_SRCS += rbcpConfigBase.cpp
neutronROSSupport_SRCS += dataPackerBase.cpp
neutronROSSupport_SRCS += eventBuilderBase.cpp
# neutronROSSupport_SRCS += baseProducer.cpp

# neutronROSSupport_SRCS += baseProducer.cpp
neutronROSSupport_SRCS += ringBuffer.cpp
neutronROSSupport_SRCS += ringPool.cpp
neutronROSSupport_SRCS += dataRing.cpp
neutronROSSupport_SRCS += dataPool.cpp
neutronROSSupport_SRCS += ringPointer.cpp
neutronROSSupport_SRCS += semaphore.cpp
# neutronROSSupport_SRCS += baseDVataStructs.cpp
# neutronROSSupport_SRCS += eventProducer.cpp
# neutronROSSupport_SRCS += metaProducer.cpp

#neutronROSSupport_SRCS += neutronROSRegister.cpp

#=============================


#----------------------------------------
#  ADD RULES AFTER THIS LINE
# USR_CXXFLAGS += -std=c++17
# USR_CXXFLAGS += -fPIC -pthread
# USR_LDFLAGS += -pthread

USR_CXXFLAGS += -std=c++17 -g -O0 -fPIC -pthread
USR_LDFLAGS += -L$/lib64
USR_LDFLAGS += -L/usr/local/cuda/lib64
# 关闭优化并添加调试符号
include $(TOP)/configure/RULES

