#
# Filename: guiSupportApp/src/Makefile
# Final Corrected Version - Using VPATH
#
TOP=../..
include $(TOP)/configure/CONFIG
#----------------------------------------

# 1. 定义库的名称
#=============================
LIBRARY_IOC += guiSupport

# 2. ### 核心修正 ###
#    使用 VPATH 告诉 make 去哪些子目录寻找源文件
#====================================================
VPATH += $(APP_TOP)/src/vendor/glad/src
VPATH += $(APP_TOP)/src/imgui_support

# 3. ### 核心修正 ###
#    现在我们只需要列出文件名即可，不要带路径
#====================================================
LIB_SRCS += glad.c
LIB_SRCS += imgui.cpp
LIB_SRCS += imgui_draw.cpp
LIB_SRCS += imgui_widgets.cpp
LIB_SRCS += imgui_tables.cpp
LIB_SRCS += implot.cpp
LIB_SRCS += implot_items.cpp
LIB_SRCS += imgui_impl_glfw.cpp
LIB_SRCS += imgui_impl_opengl3.cpp


# 4. 包含路径保持不变，它们对于编译器仍然是必需的
#==============================================================
USR_INCLUDES += -I$(APP_TOP)/src/vendor/glad/include
USR_INCLUDES += -I$(APP_TOP)/src/imgui_support


# 5. 库的依赖关系保持不变
#==============================
guiSupport_LIBS += $(EPICS_BASE_IOC_LIBS)

#===========================
include $(TOP)/configure/RULES
#----------------------------------------