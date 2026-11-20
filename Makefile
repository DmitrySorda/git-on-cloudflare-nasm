NASM    ?= nasm
LD      ?= ld
PYTHON  ?= python3

BUILD   := build
DIR     := $(BUILD)/.dir
OBJS    := $(BUILD)/crc32.o $(BUILD)/adler32.o $(BUILD)/ofsdelta.o $(BUILD)/sha1.o
BIN     := $(BUILD)/harness

.PHONY: all build vectors model test dump coverage gate clean

all: build

$(DIR):
	mkdir -p $(BUILD)
	touch $@

vectors: | $(DIR)
	$(PYTHON) tools/vectors.py --out $(BUILD)/vectors.inc

$(BUILD)/crc32.o: src/crc32.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/adler32.o: src/adler32.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/ofsdelta.o: src/ofsdelta.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/sha1.o: src/sha1.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/dump.o: tests/dump.asm vectors | $(DIR)
	$(NASM) -I$(BUILD)/ -f elf64 -o $@ $<

$(BUILD)/harness.o: tests/harness.asm vectors | $(DIR)
	$(NASM) -I$(BUILD)/ -f elf64 -o $@ $<

build: $(BIN)

$(BIN): $(BUILD)/harness.o $(OBJS)
	$(LD) -o $@ $^

dump: $(BUILD)/dump

$(BUILD)/dump: $(BUILD)/dump.o $(OBJS)
	$(LD) -o $@ $^

model: | $(DIR)
	$(PYTHON) tools/model_check.py

test: build
	@set -e; $(BIN); echo "векторы: все проверки совпали, код выхода 0"

coverage: build
	$(PYTHON) tools/coverage.py $(BIN)

gate: build
	$(PYTHON) tools/coverage.py $(BIN) --gate

clean:
	rm -rf $(BUILD) reports
