#!/bin/sh
#====================
#start multimodule
#source start.sh
#xiaoliang 20200619
#====================
echo "init"
caput TPX4:ctrl:so INIT
sleep 1
echo "conf"
caput TPX4:ctrl:so CONF
sleep 1
echo "start"
caput TPX4:ctrl:so START
sleep 1
