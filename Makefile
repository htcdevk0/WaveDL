APP := wavedl

SRC_DIR := src
INC_DIR := include
BUILD_DIR := build

SRC := $(wildcard $(SRC_DIR)/*.c)
OBJ := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(SRC))

CC := gcc

CFLAGS := -Wall -Wextra -O2 -I$(INC_DIR) $(shell pkg-config --cflags gtk4)
LDFLAGS := $(shell pkg-config --libs gtk4) -lcjson

TARGET := $(BUILD_DIR)/$(APP)

all: $(TARGET)

$(TARGET): $(OBJ)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(OBJ) -o $@ $(LDFLAGS)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD_DIR)

run: $(TARGET)
	./$(TARGET)

install: $(TARGET)
	install -Dm755 $(TARGET) /usr/local/bin/$(APP)

uninstall:
	rm -f /usr/local/bin/$(APP)

.PHONY: all clean run install uninstall