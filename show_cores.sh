#!/bin/bash
echo "最近的 core dump 文件："
ls -lht /tmp/core-* 2>/dev/null | head -10 || echo "未找到 core dump 文件"
