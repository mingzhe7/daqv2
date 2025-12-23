# SPDX-FileCopyrightText: 2003 Argonne National Laboratory
#
# SPDX-License-Identifier: EPICS

TOP=../..

include $(TOP)/configure/CONFIG
#----------------------------------------
#  ADD MACRO DEFINITIONS AFTER THIS LINE
#=============================

#==================================================
# build a support library

LIBRARY_IOC += xdma

INC += xdma_api2.h

# xxxRecord.h will be created from xxxRecord.dbd
#DBDINC += xxxRecord
# install xdma.dbd into <top>/dbd
#DBD += xdma.dbd

# specify all source files to be compiled and added to the library
#xdma_SRCS += xxx
xdma_SRCS += uxi_xdma.cpp
xdma_SRCS += xdma_api2.cpp
xdma_SRCS += xdma_api2_hub.cpp
xdma_SRCS += xdma_api2_ip.cpp
xdma_SRCS += xdma_api2_platform.cpp
xdma_SRCS += xdma_api2_tool.cpp
xdma_SRCS += xdma_driver_core.cpp

xdma_LIBS += $(EPICS_BASE_IOC_LIBS)

#===========================

include $(TOP)/configure/RULES
#----------------------------------------
#  ADD RULES AFTER THIS LINE

