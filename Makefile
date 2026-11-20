NASM    ?= nasm
LD      ?= ld
PYTHON  ?= python3

BUILD   := build
OBJS    := $(BUILD)/crc32.o $(BUILD)/adler32.o
BIN     := $(BUILD)/harness

.PHONY: all build vectors model test coverage gate clean

all: build

$(BUILD):
	mkdir -p $(BUILD)

vectors: | $(BUILD)
	$(PYTHON) tools/vectors.py --out $(BUILD)/vectors.inc

$(BUILD)/crc32.o: src/crc32.asm | $(BUILD)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/adler32.o: src/adler32.asm | $(BUILD)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/harness.o: tests/harness.asm vectors | $(BUILD)
	$(NASM) -I$(BUILD)/ -f elf64 -o $@ $<

build: $(BIN)

$(BIN): $(BUILD)/harness.o $(OBJS)
	$(LD) -o $@ $^

model:
	$(PYTHON) tools/model_check.py

test: build
	@set -e; $(BIN); echo "векторы: все проверки совпали, код выхода 0"

coverage: build
	$(PYTHON) tools/coverage.py $(BIN)

gate: build
	$(PYTHON) tools/coverage.py $(BIN) --gate

clean:
	rm -rf $(BUILD) reports
