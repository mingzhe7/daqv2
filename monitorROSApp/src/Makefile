TOP=../..

# Make this Makefile usable both from the source dir and from EPICS O.<arch> dirs
# (EPICS runs: make -C O.<arch> -f ../Makefile ...)
SRC_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
TOP_ABS := $(abspath $(SRC_DIR)/../..)
CUDA_INC := $(TOP_ABS)/include
CUDA_LIB_DIR := $(TOP_ABS)/lib/linux-aarch64

CUDA_LIB_cudaRingPD := $(SRC_DIR)/libcudaRingPD.so
CUDA_LIB_eventBuilder_kernel := $(SRC_DIR)/libeventBuilder_kernel.so
CUDA_LIB_heatmapProcessor := $(SRC_DIR)/libheatmapProcessor.so
CUDA_LIB_GlobalGpuHashTable := $(SRC_DIR)/libGlobalGpuHashTable.so
CUDA_LIB_DirectHistogram := $(SRC_DIR)/libDirectHistogram.so

# Jetson AGX Orin 需要 sm_87。
NVCC_FLAGS := -arch=sm_87 -Xcompiler -fPIC -shared
NVCC_FLAGS_DIRECT := -arch=sm_87 -Xcompiler -fPIC -shared

#	nvcc -Xcompiler -fPIC -shared -I ../../include -o libeventBuilder_kernel.so eventBuilder_kernel.cu
all: cudaRingPD eventBuilder_kernel heatmapProcessor GlobalGpuHashTable DirectHistogram rosApp

# Ensure custom CUDA shared libraries are rebuilt during EPICS "install"
install: cudaRingPD eventBuilder_kernel heatmapProcessor GlobalGpuHashTable DirectHistogram

cudaRingPD: $(CUDA_LIB_cudaRingPD)
eventBuilder_kernel: $(CUDA_LIB_eventBuilder_kernel)
heatmapProcessor: $(CUDA_LIB_heatmapProcessor)
GlobalGpuHashTable: $(CUDA_LIB_GlobalGpuHashTable)
DirectHistogram: $(CUDA_LIB_DirectHistogram)

$(CUDA_LIB_cudaRingPD): $(SRC_DIR)/cudaRingPD.cu
	nvcc $(NVCC_FLAGS) -I $(CUDA_INC) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

$(CUDA_LIB_eventBuilder_kernel): $(SRC_DIR)/eventBuilder_kernel.cu
	nvcc $(NVCC_FLAGS) -I $(CUDA_INC) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

$(CUDA_LIB_heatmapProcessor): $(SRC_DIR)/heatmapProcessor.cu
	nvcc $(NVCC_FLAGS) -I $(CUDA_INC) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

$(CUDA_LIB_GlobalGpuHashTable): $(SRC_DIR)/GlobalGpuHashTable.cu
	nvcc $(NVCC_FLAGS) -I $(CUDA_INC) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

$(CUDA_LIB_DirectHistogram): $(SRC_DIR)/DirectHistogram.cu $(SRC_DIR)/DirectHistogram.h
	nvcc $(NVCC_FLAGS_DIRECT) -I $(CUDA_INC) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

rosApp:

# ---- 聚类模块（libpixelCluster.so，Step 7 接入 all/install）----
CUDA_LIB_pixelCluster := $(SRC_DIR)/libpixelCluster.so
pixelCluster: $(CUDA_LIB_pixelCluster)
$(CUDA_LIB_pixelCluster): $(SRC_DIR)/pixelCluster.cu $(SRC_DIR)/pixelCluster.h \
                          $(SRC_DIR)/pixelClusterCommon.cuh $(SRC_DIR)/tpx4Parse.cuh
	nvcc $(NVCC_FLAGS) -I $(CUDA_INC) -I $(SRC_DIR) -o $@ $<
	cp -f $@ $(CUDA_LIB_DIR)/

# ---- 聚类模块测试（不进 all/install）----
# 用法：make -f Makefile test_clusterGolden && ./test_clusterGolden（纯 CPU）
#       make -f Makefile test_pixelClusterL1 && ./test_pixelClusterL1（需 GPU）
CLUSTER_GOLDEN_SRCS := $(SRC_DIR)/clusterGolden.cpp $(SRC_DIR)/clusterSynthData.cpp \
                       $(SRC_DIR)/test_clusterGolden.cpp
test_clusterGolden: $(CLUSTER_GOLDEN_SRCS) $(SRC_DIR)/clusterGolden.h $(SRC_DIR)/clusterSynthData.h
	g++ -std=c++17 -O2 -Wall -Wextra -I $(SRC_DIR) -o $@ $(CLUSTER_GOLDEN_SRCS)

test_pixelClusterL2: $(SRC_DIR)/test_pixelClusterL2.cu $(SRC_DIR)/pixelCluster.cu \
                     $(SRC_DIR)/pixelCluster.h $(SRC_DIR)/pixelClusterCommon.cuh \
                     $(SRC_DIR)/tpx4Parse.cuh
	nvcc -arch=sm_87 -std=c++17 -I $(CUDA_INC) -I $(SRC_DIR) -o $@ \
	    $(SRC_DIR)/test_pixelClusterL2.cu $(SRC_DIR)/pixelCluster.cu

test_pixelClusterL3: $(SRC_DIR)/test_pixelClusterL3.cu $(SRC_DIR)/pixelCluster.cu \
                     $(SRC_DIR)/clusterGolden.cpp $(SRC_DIR)/clusterSynthData.cpp \
                     $(SRC_DIR)/pixelCluster.h $(SRC_DIR)/clusterGolden.h \
                     $(SRC_DIR)/clusterSynthData.h $(SRC_DIR)/clusterTestHarness.h
	nvcc -arch=sm_87 -std=c++17 -I $(CUDA_INC) -I $(SRC_DIR) -o $@ \
	    $(SRC_DIR)/test_pixelClusterL3.cu $(SRC_DIR)/pixelCluster.cu \
	    $(SRC_DIR)/clusterGolden.cpp $(SRC_DIR)/clusterSynthData.cpp

test_pixelClusterL4: $(SRC_DIR)/test_pixelClusterL4.cu $(SRC_DIR)/pixelCluster.cu \
                     $(SRC_DIR)/clusterGolden.cpp $(SRC_DIR)/clusterSynthData.cpp \
                     $(SRC_DIR)/pixelCluster.h $(SRC_DIR)/clusterGolden.h \
                     $(SRC_DIR)/clusterSynthData.h $(SRC_DIR)/clusterTestHarness.h
	nvcc -arch=sm_87 -std=c++17 -I $(CUDA_INC) -I $(SRC_DIR) -o $@ \
	    $(SRC_DIR)/test_pixelClusterL4.cu $(SRC_DIR)/pixelCluster.cu \
	    $(SRC_DIR)/clusterGolden.cpp $(SRC_DIR)/clusterSynthData.cpp

test_pixelClusterL5: $(SRC_DIR)/test_pixelClusterL5.cu $(SRC_DIR)/pixelCluster.cu \
                     $(SRC_DIR)/clusterGolden.cpp $(SRC_DIR)/clusterSynthData.cpp \
                     $(SRC_DIR)/pixelCluster.h $(SRC_DIR)/clusterGolden.h \
                     $(SRC_DIR)/clusterSynthData.h $(SRC_DIR)/ParsedData.h
	nvcc -arch=sm_87 -std=c++17 -I $(CUDA_INC) -I $(SRC_DIR) -o $@ \
	    $(SRC_DIR)/test_pixelClusterL5.cu $(SRC_DIR)/pixelCluster.cu \
	    $(SRC_DIR)/clusterGolden.cpp $(SRC_DIR)/clusterSynthData.cpp

show_pixelClusterL5_output: $(SRC_DIR)/show_pixelClusterL5_output.cu \
                            $(SRC_DIR)/pixelCluster.cu \
                            $(SRC_DIR)/pixelCluster.h $(SRC_DIR)/ParsedData.h
	nvcc -arch=sm_87 -std=c++17 -I $(CUDA_INC) -I $(SRC_DIR) -o $@ \
	    $(SRC_DIR)/show_pixelClusterL5_output.cu $(SRC_DIR)/pixelCluster.cu

test_pixelClusterL1: $(SRC_DIR)/test_pixelClusterL1.cu $(SRC_DIR)/pixelCluster.cu \
                     $(SRC_DIR)/pixelCluster.h $(SRC_DIR)/pixelClusterCommon.cuh \
                     $(SRC_DIR)/tpx4Parse.cuh $(SRC_DIR)/clusterRawTestUtil.h \
                     $(SRC_DIR)/eventBuilder_kernel.cu
	nvcc -arch=sm_87 -std=c++17 -I $(CUDA_INC) -I $(SRC_DIR) -o $@ \
	    $(SRC_DIR)/test_pixelClusterL1.cu $(SRC_DIR)/pixelCluster.cu \
	    $(SRC_DIR)/eventBuilder_kernel.cu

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
# CUDA 自定义共享库通过 SYS_LIBS 链接，避免 EPICS 查找 .a 静态库
monitorROS_SYS_LIBS += cudaRingPD
monitorROS_SYS_LIBS += cudaRing1D
monitorROS_SYS_LIBS += eventBuilder_kernel
monitorROS_SYS_LIBS += heatmapProcessor
monitorROS_SYS_LIBS += GlobalGpuHashTable
monitorROS_SYS_LIBS += DirectHistogram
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
monitorROS_SRCS += UDPClient.cpp
monitorROS_SRCS += udpDataPacker.cpp
monitorROS_SRCS += DataDispatcher.cpp
monitorROS_SRCS += HeatmapController.cpp
monitorROS_SRCS += HeatmapConfigHandler.cpp
monitorROS_SRCS += AvailableFieldsPublisher.cpp
monitorROS_SRCS += FieldMapper.cpp
monitorROS_SRCS += rawProducer.cpp
monitorROS_SRCS += eventProducer.cpp
monitorROS_SRCS += eventStruct.cpp
monitorROS_SRCS += ImagePublisher.cpp
monitorROS_SRCS += PVRecordWithCallback.cpp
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
USR_LDFLAGS += -L$(TOP)/lib/linux-aarch64 -Wl,-rpath,$(abspath $(TOP)/lib/linux-aarch64)
#USR_LDFLAGS += $(shell python3-config --ldflags --embed)
