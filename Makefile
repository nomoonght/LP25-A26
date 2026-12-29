CC = gcc
CFLAGS = -Wall
CPPFLAGS = -Iinclude
BIN_DIR = bin

rwildcard = $(foreach d,$(wildcard $(1)*/),$(call rwildcard,$d,$2)) $(wildcard $(1)$2)

CLIENT_SOURCES := $(call rwildcard,src/client/,*.c)
UI_SOURCES := $(call rwildcard,src/ui/,*.c)
SERVER_SOURCES := $(call rwildcard,src/server/,*.c)
TRANSFER_SOURCES := src/transfert.c src/compress.c
CLIENT_INPUTS := $(CLIENT_SOURCES) $(UI_SOURCES) $(TRANSFER_SOURCES)
SERVER_INPUTS := $(SERVER_SOURCES) $(TRANSFER_SOURCES)
CLIENT_LDLIBS = -lncursesw

.PHONY: all clean

all: $(BIN_DIR)/client $(BIN_DIR)/server

$(BIN_DIR):
	mkdir -p $@

$(BIN_DIR)/client: $(CLIENT_INPUTS) include/ui.h include/transfert.h | $(BIN_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(CLIENT_INPUTS) $(CLIENT_LDLIBS)

$(BIN_DIR)/server: $(SERVER_INPUTS) include/transfert.h | $(BIN_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SERVER_INPUTS)

clean:
	rm -rf $(BIN_DIR)
