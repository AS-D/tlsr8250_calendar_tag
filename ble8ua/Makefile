# ble8ua —— 日历价签移植到开源 ble_sdk（16K Deep Retention，目标 8uA）
# 复用 aesl0213c-tlsr8250 项目的 ble_sdk（启动 + link + PM API 全套，不改它一行）
# 工具链用本机 TelinkIoTStudio 的 tc32

TEL_CHIP := -DCHIP_TYPE=CHIP_TYPE_8258
# ble_sdk 绝对路径（git-bash 正斜杠）
TEL_PATH ?= F:/openSource/aesl0213c_src/aesl0213c-tlsr8250-master/examples/ble_sdk
LIBS := -llt_8258

PROJECT_NAME := ble8ua
PROJECT_PATH := .
OUT_PATH := $(PROJECT_PATH)/build

# TC32 工具链加进 PATH
TC32_BIN := /c/TelinkIoTStudio/opt/tc32/bin
export PATH := $(TC32_BIN):$(PATH)

ifneq ($(TEL_PATH)/make/makefile, $(wildcard $(TEL_PATH)/make/makefile))
$(error "TEL_PATH 无效: $(TEL_PATH)")
endif

-include $(TEL_PATH)/make/makefile
