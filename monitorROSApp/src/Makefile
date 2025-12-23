TOP=../..

# Make this Makefile usable both from the source dir and from EPICS O.<arch> dirs
# (EPICS runs: make -C O.<arch> -f ../Makefile ...)
SRC_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
TOP_ABS := $(abspath $(SRC_DIR)/../..)
CUDA_INC := $(TOP_ABS)/include
CUDA_LIB_DIR := $(TOP_ABS)/lib/linux-aarch64

CUDA_LIB_cudaRingPD := $(SRC_DIR)/libcudaRingPD.so
CUDA_LIB_eventBuilder_kernel := $(SRC_DIR)/libeventBuilder_kernel.so
CUDA_LIB_eventBuilder_kernel_warp_opt := $(SRC_DIR)/libeventBuilder_kernel_warp_opt.so
CUDA_LIB_heatmapProcessor := $(SRC_DIR)/libheatmapProcessor.so
CUDA_LIB_GlobalGpuHashTable := $(SRC_DIR)/libGlobalGpuHashTable.so
#	nvcc -Xcompiler -fPIC -shared -I ../../include -o libeventBuilder_kernel.so eventBuilder_kernel.cu
all: cudaRingPD eventBuilder_kernel eventBuilder_kernel_warp_opt heatmapProcessor GlobalGpuHashTable rosApp

# Ensure custom CUDA shared libraries are rebuilt during EPICS "install"
install: cudaRingPD eventBuilder_kernel eventBuilder_kernel_warp_opt heatmapProcessor GlobalGpuHashTable

cudaRingPD: $(CUDA_LIB_cudaRingPD)
eventBuilder_kernel: $(CUDA_LIB_eventBuilder_kernel)
eventBuilder_kernel_warp_opt: $(CUDA_LIB_eventBuilder_kernel_warp_opt)
heatmapProcessor: $(CUDA_LIB_heatmapProcessor)
GlobalGpuHashTable: $(CUDA_LIB_GlobalGpuHashTable)

$(CUDA_LIB_cudaRingPD): $(SRC_DIR)/cudaRingPD.cu
	nvcc -Xcompiler -fPIC -shared -I $(CUDA_INC) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

$(CUDA_LIB_eventBuilder_kernel): $(SRC_DIR)/eventBuilder_kernel.cu
	nvcc -Xcompiler -fPIC -shared -I $(CUDA_INC) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

$(CUDA_LIB_eventBuilder_kernel_warp_opt): $(SRC_DIR)/eventBuilder_kernel_warp_opt.cu
	nvcc -Xcompiler -fPIC -shared -I $(CUDA_INC) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

$(CUDA_LIB_heatmapProcessor): $(SRC_DIR)/heatmapProcessor.cu
	nvcc -Xcompiler -fPIC -shared -I $(CUDA_INC) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

$(CUDA_LIB_GlobalGpuHashTable): $(SRC_DIR)/GlobalGpuHashTable.cu
	nvcc -Xcompiler -fPIC -shared -I $(CUDA_INC) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

rosApp:

include $(TOP)/configure/CONFIG
#----------------------------------------
#  ADD MACRO DEFINITIONS AFTER THIS LINE
#=============================

#=============================
# Build the IOC application

PROD_IOC = monitorROS
# monitorROS.dbd will be created and installed
DBD += monitorROS.dbd

# monitorROS.dbd will be made up from these files:
#monitorROS_DBD += base.dbd

# Include dbd files from all support applications:
#monitorROS_DBD += xxx.dbd
monitorROS_DBD += neutronROS.dbd
monitorROS_DBD += monitorROSDriver.dbd
monitorROS_DBD += qsrv.dbd
monitorROS_DBD += PVAServerRegister.dbd
monitorROS_DBD += registerChannelProviderLocal.dbd
# Add all the support libraries needed by this IOC
#monitorROS_LIBS += xxx
monitorROS_LIBS += neutronROSSupport
monitorROS_LIBS += xdma
monitorROS_LIBS += cudaRingPD
monitorROS_LIBS += cudaRing1D
monitorROS_LIBS += eventBuilder_kernel_warp_opt
monitorROS_LIBS += heatmapProcessor
monitorROS_LIBS += GlobalGpuHashTable
# GUI stripped: no guiSupport
monitorROS_LIBS += pvDatabase
monitorROS_LIBS += nt
monitorROS_LIBS += pvAccess
monitorROS_LIBS += pvData
monitorROS_LIBS += qsrv
monitorROS_LIBS += pvAccessIOC



# monitorROS_registerRecordDeviceDriver.cpp derives from monitorROS.dbd
monitorROS_SRCS += monitorROS_registerRecordDeviceDriver.cpp

# Build the main IOC entry point on workstation OSs.
monitorROS_SRCS_DEFAULT += monitorROSMain.cpp
monitorROS_SRCS_vxWorks += -nil-

# Add support from base/src/vxWorks if needed
#monitorROS_OBJS_vxWorks += $(EPICS_BASE_BIN)/vxComLibrary

# Finally link to the EPICS Base libraries
monitorROS_LIBS += $(EPICS_BASE_IOC_LIBS)
monitorROS_LIBS += asyn
monitorROS_LIBS += rdkafka++
monitorROS_LIBS += rdkafka
monitorROS_LIBS += cudart
monitorROS_LIBS += python3.10


# GUI stripped: no system GUI libs
monitorROS_SRCS += monitorROSRegister.cpp
monitorROS_SRCS += asynMonitor.cpp
monitorROS_SRCS += rosMonitor.cpp
monitorROS_SRCS += dataPacker.cpp
monitorROS_SRCS += eventBuild.cpp
monitorROS_SRCS += rbcpConfig.cpp
monitorROS_SRCS += DMAClient.cpp
monitorROS_SRCS += DmaControl.cpp
monitorROS_SRCS += cmdPacker.cpp
monitorROS_SRCS += UdpSocket.cpp
monitorROS_SRCS += DataDispatcher.cpp
monitorROS_SRCS += HeatmapController.cpp
monitorROS_SRCS += HeatmapConfigHandler.cpp
monitorROS_SRCS += AvailableFieldsPublisher.cpp
monitorROS_SRCS += FieldMapper.cpp
monitorROS_SRCS += rawProducer.cpp
monitorROS_SRCS += eventProducer.cpp
monitorROS_SRCS += eventStruct.cpp
monitorROS_SRCS += ImagePublisher.cpp
monitorROS_SRCS += kafka_utils.cpp
monitorROS_SRCS += ConfigParser.cpp
#monitorROS_SRCS += test_configparser.cpp


#monitorROS_SRCS += udpEventProducer.cpp
# monitorROS_SRCS += ToJson.cpp
# GUI stripped: no GuiManager.cpp
monitorROS_SRCS += ioc_registrar_new.cpp

#===========================

include $(TOP)/configure/RULES
#----------------------------------------
#  ADD RULES AFTER THIS LINE
# USR_CXXFLAGS += -std=c++17
# USR_CXXFLAGS += -pthread
USR_CXXFLAGS += -std=c++17 -g -O0 -fPIC -pthread
# monitorROS_CXXFLAGS += -std=c++17
# monitorROS_CXXFLAGS += -g -O0 -pthread
# GUI stripped: no imgui include paths
USR_CXXFLAGS +=-I${TOP}/include/
USR_CXXFLAGS += $(shell python3-config --cflags )
USR_CXXFLAGS +=-I${TOP}/include/
USR_CXXFLAGS += $(shell python3-config --cflags )
USR_LDFLAGS += -pthread
#USR_LDFLAGS += $(shell python3-config --ldflags --embed)
