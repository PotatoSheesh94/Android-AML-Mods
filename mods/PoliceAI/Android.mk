LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := policeai
LOCAL_CPP_EXTENSION := .cpp .cc
LOCAL_SRC_FILES := main.cpp police_crash_logger.cpp ../../shared/aml/mod/logger.cpp ../../shared/aml/mod/config.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)/../../shared/aml $(LOCAL_PATH)/include
LOCAL_CPPFLAGS += -std=c++17 -fexceptions
LOCAL_CFLAGS += -O2 -DNDEBUG
LOCAL_LDLIBS += -llog -ldl

include $(BUILD_SHARED_LIBRARY)
