# Use '=' (not '?=') because make predefines CC=cc, which '?=' won't override.
CC      = gcc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wpedantic
PFLAGS  ?= -pthread
LDFLAGS ?=
LDLIBS  ?=

UNAME_S := $(shell uname -s 2>/dev/null)
ifneq (,$(findstring MINGW,$(UNAME_S)))
    LDLIBS += -lws2_32
endif
ifneq (,$(findstring MSYS,$(UNAME_S)))
    LDLIBS += -lws2_32
endif

TARGET  := miniweb
SRCDIR  := src
BUILDDIR:= build
SOURCES := $(wildcard $(SRCDIR)/*.c)
OBJECTS := $(patsubst $(SRCDIR)/%.c,$(BUILDDIR)/%.o,$(SOURCES))
DEPS    := $(OBJECTS:.o=.d)

.PHONY: all debug clean run test help

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(PFLAGS) $(LDLIBS)

$(BUILDDIR)/%.o: $(SRCDIR)/%.c | $(BUILDDIR)
	$(CC) $(CFLAGS) $(PFLAGS) -MMD -MP -c $< -o $@

$(BUILDDIR):
	mkdir -p $(BUILDDIR)

debug: CFLAGS = -std=c11 -O0 -g -Wall -Wextra -Wpedantic -DDEBUG
debug: clean $(TARGET)

run: $(TARGET)
	./$(TARGET) -c ./miniweb.conf

test: $(TARGET)
	./test.sh

clean:
	rm -rf $(BUILDDIR) $(TARGET) miniweb.log

help:
	@echo "make          build miniweb"
	@echo "make debug    build with debug symbols"
	@echo "make run      build and run with miniweb.conf"
	@echo "make test     build and run the curl smoke tests"
	@echo "make clean    remove build artifacts"

-include $(DEPS)
