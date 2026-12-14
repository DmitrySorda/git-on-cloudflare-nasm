NASM    ?= nasm
LD      ?= ld
PYTHON  ?= python3

BUILD   := build
DIR     := $(BUILD)/.dir
OBJS    := $(BUILD)/crc32.o $(BUILD)/adler32.o $(BUILD)/ofsdelta.o $(BUILD)/sha1.o $(BUILD)/sha256.o $(BUILD)/b64.o $(BUILD)/delta.o $(BUILD)/deflate.o $(BUILD)/huff.o $(BUILD)/pack.o $(BUILD)/inflate.o $(BUILD)/objmodel.o $(BUILD)/refs.o $(BUILD)/odb.o $(BUILD)/packread.o $(BUILD)/deltaapply.o $(BUILD)/odbio.o $(BUILD)/history.o $(BUILD)/idxhash.o $(BUILD)/capi.o
BIN     := $(BUILD)/harness
MINIGIT := $(BUILD)/minigit
PREFIX  ?= /usr/local

.PHONY: all build vectors model test dump packdump deltadump huffdump validate-pack validate-pack-delta validate-deltas validate-huff fuzz coverage gate check-c-call minigit minigit-shared minigit-static verify-minigit bench-minigit install uninstall clean analyze analyze-install accept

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

$(BUILD)/sha256.o: src/sha256.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/b64.o: src/b64.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/deflate.o: src/deflate.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/delta.o: src/delta.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/huff.o: src/huff.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/pack.o: src/pack.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/inflate.o: src/inflate.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/objmodel.o: src/objmodel.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/refs.o: src/refs.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/odb.o: src/odb.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/packread.o: src/packread.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/deltaapply.o: src/deltaapply.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/odbio.o: src/odbio.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/history.o: src/history.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/idxhash.o: src/idxhash.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/capi.o: src/capi.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/dump.o: tests/dump.asm vectors | $(DIR)
	$(NASM) -I$(BUILD)/ -f elf64 -o $@ $<

$(BUILD)/harness.o: tests/harness.asm vectors | $(DIR)
	$(NASM) -I$(BUILD)/ -f elf64 -o $@ $<

build: $(BIN)

$(BIN): $(BUILD)/harness.o $(OBJS)
	$(LD) -o $@ $^

dump: $(BUILD)/dump

packdump: $(BUILD)/packdump

$(BUILD)/packdump.o: tests/packdump.asm vectors | $(DIR)
	$(NASM) -I$(BUILD)/ -f elf64 -o $@ $<

$(BUILD)/packdump: $(BUILD)/packdump.o $(OBJS)
	$(LD) -o $@ $^

$(BUILD)/deltadump.o: tests/deltadump.asm vectors | $(DIR)
	$(NASM) -I$(BUILD)/ -f elf64 -o $@ $<

$(BUILD)/deltadump: $(BUILD)/deltadump.o $(OBJS)
	$(LD) -o $@ $^

deltadump: $(BUILD)/deltadump

$(BUILD)/deltapackdump.o: tests/deltapackdump.asm vectors | $(DIR)
	$(NASM) -I$(BUILD)/ -f elf64 -o $@ $<

$(BUILD)/deltapackdump: $(BUILD)/deltapackdump.o $(OBJS)
	$(LD) -o $@ $^

validate-pack-delta: $(BUILD)/deltapackdump
	$(BUILD)/deltapackdump > $(BUILD)/delta.pack
	$(PYTHON) tools/check_pack_delta.py --in $(BUILD)/delta.pack

$(BUILD)/huffdump.o: tests/huffdump.asm vectors | $(DIR)
	$(NASM) -I$(BUILD)/ -f elf64 -o $@ $<

$(BUILD)/huffdump: $(BUILD)/huffdump.o $(OBJS)
	$(LD) -o $@ $^

huffdump: $(BUILD)/huffdump

validate-huff: huffdump
	$(BUILD)/huffdump > $(BUILD)/huff.bin
	$(PYTHON) tools/check_huff.py --in $(BUILD)/huff.bin

$(BUILD)/inffuzz.o: tests/inffuzz.asm | $(DIR)
	$(NASM) -f elf64 -o $@ $<

$(BUILD)/inffuzz: $(BUILD)/inffuzz.o $(OBJS)
	$(LD) -o $@ $^

fuzz: $(BUILD)/inffuzz
	$(PYTHON) tools/fuzz_inflate.py

validate-deltas: deltadump
	$(BUILD)/deltadump > $(BUILD)/deltas.bin
	$(PYTHON) tools/check_delta.py --in $(BUILD)/deltas.bin

validate-pack: packdump
	$(BUILD)/packdump > $(BUILD)/ours.pack
	$(PYTHON) tools/vectors.py --out $(BUILD)/regen.inc --pack-out $(BUILD)/expected.pack >/dev/null
	TMP=$$(mktemp -d) && git -C $$TMP init -q && git -C $$TMP index-pack --stdin < $(BUILD)/ours.pack >/dev/null && rm -rf $$TMP
	@echo "PASS: git принял собранный пак"

$(BUILD)/dump: $(BUILD)/dump.o $(OBJS)
	$(LD) -o $@ $^

model: | $(DIR)
	$(PYTHON) tools/model_check.py

test: build
	@set -e; $(BIN); echo "векторы: все проверки совпали, код выхода 0"

CC      ?= gcc
CFLAGS  ?= -O2 -fno-stack-protector -fno-pie -no-pie -Wall -Wextra

# Вызов ядра из C: ссылочные объектники подключаются к программе на C и
# доказывают, что структура запроса и callback'и — System V AMD64.
$(BUILD)/call_from_c: tests/call_from_c.c $(OBJS) | $(DIR)
	$(CC) $(CFLAGS) -o $@ tests/call_from_c.c $(OBJS)

check-c-call: $(BUILD)/call_from_c
	$(BUILD)/call_from_c

# Шаблоны init (срез 30, долг C-6): содержимое hooks/<имя>.sample,
# description и info/exclude берётся у НАСТОЯЩИХ шаблонов git и вшивается в
# драйвер байт в байт — жёсткой привязки к /usr/share в коде нет (каталог
# ищется tools/gen_templates.py по GIT_TEMPLATE_DIR, $(git --exec-path)/.. и
# стандартным местам). Шаблонов на машине нет — генерируются прежние
# заглушки, сборка не падает, отметка в шапке файла.
TEMPLATES := minigit/templates.h

$(TEMPLATES): tools/gen_templates.py | $(DIR)
	$(PYTHON) tools/gen_templates.py --out $@

# Мини-git: программа на C поверх ядра (minigit/). Ядро подключается теми
# же ссылочными объектниками, что и в check-c-call; ABI — System V AMD64.
$(MINIGIT): minigit/minigit.c minigit/kernel.h $(TEMPLATES) $(OBJS) Makefile \
             | $(DIR)
	$(CC) $(CFLAGS) -o $@ minigit/minigit.c $(OBJS)

minigit: $(MINIGIT)

# Срез 34 (долг A-3): линковка драйвера.
#
# «make minigit» собирает драйвер ДИНАМИЧЕСКИ (голая CC-команда без -static) —
# так он и собирался; PIE невозможен, пока ядро собрано NASM-ом без PIC
# (ld: «relocation R_X86_64_32S against .bss can not be used when making a
# PIE object», проба build/s34probe_pie.log).
#
# minigit-shared — ЯВНАЯ динамическая линковка: флаги фиксированы, -static из
# окружения или LDFLAGS не наследуется (мобильные кросс-сборки, где NDK по
# умолчанию даёт статический ELF и «TLS segment underaligned»). Готовый файл:
# build/minigit-shared.
#
# minigit-static — статический glibc-ELF для сверки: линковка предупреждает
# «Using 'getpwuid' in statically linked applications requires at runtime the
# shared libraries…» (проба build/s34probe_static.log), а getpwuid в статике
# без libnss может и не ответить — поэтому рабочая сборка динамическая.
SHARED_CFLAGS ?= -O2 -fno-stack-protector -fno-pie -no-pie -Wall -Wextra
STATIC_CFLAGS ?= -O2 -fno-stack-protector -fno-pie -no-pie -static -Wall -Wextra
MINIGIT_SHARED := $(BUILD)/minigit-shared
MINIGIT_STATIC := $(BUILD)/minigit-static

$(MINIGIT_SHARED): minigit/minigit.c minigit/kernel.h $(TEMPLATES) $(OBJS) \
                   Makefile | $(DIR)
	$(CC) $(SHARED_CFLAGS) -o $@ minigit/minigit.c $(OBJS)

minigit-shared: $(MINIGIT_SHARED)

$(MINIGIT_STATIC): minigit/minigit.c minigit/kernel.h $(TEMPLATES) $(OBJS) \
                   Makefile | $(DIR)
	$(CC) $(STATIC_CFLAGS) -o $@ minigit/minigit.c $(OBJS)

minigit-static: $(MINIGIT_STATIC)

# Стенд «мы против git»: git нужен только здесь, программа его не зовёт.
verify-minigit: $(MINIGIT)
	./minigit/verify.sh $(MINIGIT)

# Показатель «быстрее git»: таблица наш/git на трёх фикстурах и бюджеты
# (точечные команды 2.0x, --batch-check 2.5x, --batch 3.5x); провал — код 1.
bench-minigit: $(MINIGIT)
	$(PYTHON) tools/bench_read.py --binary $(MINIGIT) --json $(BUILD)/bench_minigit.json

# Установка в систему: make install [PREFIX=$HOME/.local] [DESTDIR=...]
install: minigit
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 $(MINIGIT) $(DESTDIR)$(PREFIX)/bin/minigit
	@printf 'установлено: %s (%s байт)\n' '$(DESTDIR)$(PREFIX)/bin/minigit' "$$(wc -c < $(MINIGIT))"

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/minigit

coverage: build
	$(PYTHON) tools/coverage.py $(BIN)

# Срез 42: разбор кода (все доступные анализаторы; см. tools/analyzers.sh --list).
# Ставит недостающие инструменты без root в build/analyzers (pip-venv + dpkg-deb -x).
analyze-install:
	bash tools/analyzers-install.sh

# ОБЯЗАТЕЛЬНАЯ проверка каждого среза: gcc-warn, gcc -fanalyzer, cppcheck, clang --analyze,
# flawfinder, nasm -w+all, shellcheck/checkbashisms, py_compile/ruff, git diff --check/fsck,
# ASan+UBSan и valgrind на smoke-прогоне всех команд. Отчёт — build/analyze/report.md.
# Каждый инструмент идёт через tools/memguard.sh (ulimit -v, timeout, пиковый RSS).
analyze:
	bash tools/analyzers.sh

# Полная приёмка среза: стенд «мы против git», тесты ядра, ABI, бюджеты, разбор кода.
accept: test check-c-call verify-minigit bench-minigit analyze

gate: build
	$(PYTHON) tools/coverage.py $(BIN) --gate

clean:
	rm -rf $(BUILD) reports