#!/bin/sh
#====================
#start multimodule
#source start.sh
#xiaoliang 20200619
#====================
echo "stop"
caput TPX4:ctrl:so STOP
sleep 1
echo "exit"
caput TPX4:ctrl:so EXIT
sleep 1
echo "release"
caput TPX4:ctrl:so RELEASE
sleep 1
