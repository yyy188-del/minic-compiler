CC = gcc
CFLAGS ?= -std=c11 -Wall -Wextra -O2
PYTHON ?= python
SOURCES = core.c lexer.c parser.c semantic.c ir.c optimizer.c backend.c main.c

.PHONY: all test run-basic clean

all: minic.exe

minic.exe: $(SOURCES) compiler.h
	$(CC) $(CFLAGS) $(SOURCES) -o minic.exe

test: minic.exe
	$(PYTHON) tests/run_tests.py

# 两次翻译的输入不同：minic.exe 把 MiniC 变成汇编，GCC 再把汇编链接成可执行程序。
run-basic: minic.exe
	./minic.exe examples/basic.mc --asm out.s
	$(CC) out.s -o basic.exe
	./basic.exe

clean:
	-del /Q minic.exe out.s basic.exe 2>NUL
