# -*- coding:utf-8 -*-
#  Filename: testdraw.py
#      Desc: TODO (some description)
#    Author: Haiyun Teng, haiyun.teng@gmail.com
#   Company: CSNS

import matplotlib.pyplot as plt

print("Python script started.")

# 创建一些简单数据
plt.plot([1, 2, 3, 4], [1, 4, 9, 16])
plt.title("Python Direct Plot Test")

print("Calling plt.show()... This should display a window.")

# 显示图形（这是一个阻塞调用）
plt.show()

print("Plot window closed. Script finished.")
