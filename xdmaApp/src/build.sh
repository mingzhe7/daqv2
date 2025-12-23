#!/bin/bash
SH_FILE_DIR=$(cd $(dirname $0); pwd)
cd $SH_FILE_DIR

BUILD_DIR=build
mkdir $BUILD_DIR
cd $BUILD_DIR

cmake ..
make
