#!/bin/bash

echo "Enabling coredump generation..."
# 1. 允许生成不限大小的 coredump 文件
ulimit -c unlimited

echo "Starting IOC..."
# 2. 直接运行你的 st.cmd 文件
#    假设 st.cmd 和这个脚本在同一个目录下
./st.cmd