INCLUDE_PATHS += -I$(PROJECT_PATH)/src
OUT_DIR += /src

OBJS += \
$(OUT_PATH)/src/app.o \
$(OUT_PATH)/src/main.o \
$(OUT_PATH)/src/epd_ssd1680.o \
$(OUT_PATH)/src/display.o \
$(OUT_PATH)/src/calendar.o \
$(OUT_PATH)/src/gfx.o \
$(OUT_PATH)/src/font_u8g2.o \
$(OUT_PATH)/src/u8g2_font.o \
$(OUT_PATH)/src/lunar.o \
$(OUT_PATH)/src/app_time.o

$(OUT_PATH)/src/%.o: ./src/%.c
	@echo 'Building file: $<'
	@tc32-elf-gcc $(GCC_FLAGS) $(INCLUDE_PATHS) -c -o"$@" "$<"
