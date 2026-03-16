# ──────────────────────────────────────────────────────────────────
#  NEO Database Engine — Build System
# ──────────────────────────────────────────────────────────────────

CC       = gcc
CFLAGS   = -Wall -Wextra -Wpedantic -std=c11 -O2 -g
CFLAGS  += -Iinclude
LDFLAGS  = -lm

SRC_DIR  = src
INC_DIR  = include
BUILD    = build

SRCS     = $(SRC_DIR)/neo.c     \
           $(SRC_DIR)/arena.c   \
           $(SRC_DIR)/lexer.c   \
           $(SRC_DIR)/ast.c     \
           $(SRC_DIR)/parser.c  \
           $(SRC_DIR)/schema.c  \
           $(SRC_DIR)/storage.c \
           $(SRC_DIR)/protocol.c \
           $(SRC_DIR)/executor.c \
           $(SRC_DIR)/security.c \
           $(SRC_DIR)/main.c

OBJS     = $(patsubst $(SRC_DIR)/%.c,$(BUILD)/%.o,$(SRCS))
TARGET   = $(BUILD)/neo

.PHONY: all clean run test

all: $(TARGET)

$(TARGET): $(OBJS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@echo ""
	@echo "  Build complete: $(TARGET)"
	@echo ""

$(BUILD)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -rf $(BUILD) neo_data

run: $(TARGET)
	./$(TARGET)

test: $(TARGET)
	@echo "Running examples..."
	./$(TARGET) examples/demo.neo

install: $(TARGET)
	cp $(TARGET) /usr/local/bin/neo

# ── Dependencies ─────────────────────────────────────────────────
$(BUILD)/neo.o:      $(INC_DIR)/neo.h
$(BUILD)/arena.o:    $(INC_DIR)/arena.h $(INC_DIR)/neo.h
$(BUILD)/lexer.o:    $(INC_DIR)/lexer.h $(INC_DIR)/neo.h
$(BUILD)/ast.o:      $(INC_DIR)/ast.h $(INC_DIR)/neo.h
$(BUILD)/parser.o:   $(INC_DIR)/parser.h $(INC_DIR)/ast.h $(INC_DIR)/lexer.h $(INC_DIR)/neo.h
$(BUILD)/schema.o:   $(INC_DIR)/schema.h $(INC_DIR)/ast.h $(INC_DIR)/neo.h
$(BUILD)/storage.o:  $(INC_DIR)/storage.h $(INC_DIR)/schema.h $(INC_DIR)/neo.h
$(BUILD)/protocol.o: $(INC_DIR)/protocol.h $(INC_DIR)/neo.h
$(BUILD)/executor.o: $(INC_DIR)/executor.h $(INC_DIR)/schema.h $(INC_DIR)/storage.h $(INC_DIR)/ast.h $(INC_DIR)/neo.h $(INC_DIR)/security.h
$(BUILD)/security.o: $(INC_DIR)/security.h $(INC_DIR)/executor.h $(INC_DIR)/neo.h
$(BUILD)/main.o:     $(INC_DIR)/neo.h $(INC_DIR)/arena.h $(INC_DIR)/lexer.h $(INC_DIR)/ast.h $(INC_DIR)/parser.h $(INC_DIR)/schema.h $(INC_DIR)/storage.h $(INC_DIR)/protocol.h $(INC_DIR)/executor.h $(INC_DIR)/security.h
