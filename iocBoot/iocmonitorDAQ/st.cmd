#!../../bin/linux-aarch64/monitorROS

## You may have to change monitorROS to something else
## everywhere it appears in this file

< envPaths

#####################################################
## pvAccess Server Configuration for GUI Connection
#####################################################
# Set PV prefix to match GUI configuration (tpx4gui.json)
epicsEnvSet("PV_PREFIX", "TPX4")

# Configure pvAccess network settings
epicsEnvSet("EPICS_PVA_SERVER_PORT", "5075")
epicsEnvSet("EPICS_PVA_BROADCAST_PORT", "5076")
epicsEnvSet("EPICS_PVA_AUTO_ADDR_LIST", "YES")
epicsEnvSet("EPICS_PVA_ADDR_LIST", "")

# Enable pvAccess server debug (optional, comment out in production)
#epicsEnvSet("EPICS_PVA_DEBUG", "1")

# NOTE: Do NOT set EPICS_PVAS_PROVIDER_NAMES before iocInit!
# It will try to initialize providers that haven't been registered yet.
# QSRV automatically registers providers during iocInit.
#epicsEnvSet("EPICS_PVAS_PROVIDER_NAMES", "qsrv,local")

# pvAccess Server (PVAS) settings - server side
epicsEnvSet("EPICS_PVAS_SERVER_PORT", "5075")
epicsEnvSet("EPICS_PVAS_BROADCAST_PORT", "5076")
# Bind to loopback by default; change to your host IP to allow remote
epicsEnvSet("EPICS_PVAS_INTF_ADDR_LIST", "0.0.0.0")
epicsEnvSet("EPICS_PVAS_AUTO_BEACON_ADDR_LIST", "YES")
#epicsEnvSet("EPICS_PVAS_DEBUG", "1")
cd ${TOP}

## Register all support components
dbLoadDatabase "dbd/monitorROS.dbd"
monitorROS_registerRecordDeviceDriver pdbbase

# Init asynROSDriver before PV record instances
cd ${TOP}/iocBoot/${IOC}
monitorROSConfigure("monitorROSDriver", 1, "config.json")
cd ${TOP}

## Load record instances
#dbLoadRecords("db/xxx.db","user=egcsHost")

# Load neutron data records (existing)
dbLoadRecords("db/neutrons.db","P=monitorCUDA,PORT=monitorROSDriver,ADDR=0,TIMEOUT=10")

# Load monitor/control records for GUI connection
# Using PV_PREFIX variable to match GUI configuration
dbLoadRecords("db/monitor.db","P=${PV_PREFIX},PORT=monitorROSDriver,ADDR=0,TIMEOUT=10")

# Load heatmap PVs if needed
#dbLoadRecords("db/heatmap_pvs.db","P=${PV_PREFIX}")

# Load command interface (CA record for reliable command input)
dbLoadRecords("db/command.db","P=${PV_PREFIX}")

#####################################################
## Initialize IOC FIRST
#####################################################
cd ${TOP}/iocBoot/${IOC}
iocInit

#####################################################
## Wait for IOC to fully initialize
#####################################################
# Give the IOC time to complete initialization
epicsThreadSleep(1)

#####################################################
## Start pvAccess Server
#####################################################
# QSRV exposes the startPVAServer command; call it explicitly so the
# pvAccess listener comes up on EPICS_PVA_SERVER_PORT (default 5075).
startPVAServer

#####################################################
## Wait for pvAccess Server to be ready
#####################################################
# Give pvAccess server time to start listening
epicsThreadSleep(1)

#####################################################
## Register PVDatabase records AFTER everything is initialized
#####################################################
# NOTE: This is the correct order. registerDaqApplication is called AFTER
# iocInit and startPVAServer to ensure all systems are fully ready before
# exposing PVs to clients. This prevents race conditions and null pointer crashes.
registerDaqApplication("${PV_PREFIX}")

#####################################################
## Initialize rosMonitor / rbcp UDP control path
#####################################################
# This prepares rbcpConfig's UDP sender before GUI sequence commands arrive.
#init("config.json")

## Start any sequence programs
#seq sncxxx,"user=egcsHost"
dbl
