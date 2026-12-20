LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := cjai
LOCAL_CPP_EXTENSION := .cpp .cc
LOCAL_SRC_FILES := main.cpp src/ai_controller.cpp src/vehicle_threat.cpp src/crash_diagnostics.cpp src/runtime_log.cpp src/game_backend.cpp src/gang_interaction_policy.cpp ../../shared/aml/mod/logger.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)/../../shared/aml $(LOCAL_PATH)/include
LOCAL_CPPFLAGS += -std=c++17 -fexceptions
LOCAL_CFLAGS += -O2 -DNDEBUG
LOCAL_LDLIBS += -llog

include $(BUILD_SHARED_LIBRARY)
