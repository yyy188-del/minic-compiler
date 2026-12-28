# MiniC Teaching Compiler Prototype

A compact C-like compiler prototype implemented in C. Its pipeline is lexical analysis, recursive-descent parsing and AST construction, scope-aware semantic checking, quadruple intermediate-code generation, local optimization, and GNU Intel-syntax x86-64 assembly generation. The implementation is split across stage-oriented C files with shared declarations in `compiler.h`:

- `core.c`: shared state, diagnostics, and source-file loading
- `lexer.c`: tokenization and token cursor
- `parser.c`: recursive-descent parser and AST construction
- `semantic.c`: symbol lookup, scope checks, and AST binding
- `ir.c`: quadruple generation and IR printing
- `optimizer.c`: basic-block optimization
- `backend.c`: x86-64 assembly output
- `main.c`: command-line driver

## Target and build

The selected target is Windows x86-64 with MinGW-w64 GCC. GCC builds the compiler and assembles/links generated `.s` files; it does **not** compile MiniC source files.

```sh
gcc -std=c11 -Wall -Wextra -Werror -O2 core.c lexer.c parser.c semantic.c ir.c optimizer.c backend.c main.c -o minic.exe
python tests/run_tests.py
```

A `Makefile` also provides `make test` on systems with GNU Make. The current Windows environment does not include `make`, so use the direct commands above there.

## Supported subset

- `int` locals, assignment, nested blocks and lexical shadowing
- Integer arithmetic and comparisons
- `if/else`, `while`, and `for (assignment; condition; assignment)`
- `&&`, `||`, and `!`, with branch-based short-circuit evaluation
- `return`, `printf(expression)`, and `scanf(&variable)`
- `//` and `/* ... */` comments

Not supported: functions other than `main`, arrays, pointers, strings, general C library calls, increment/decrement, and `for (int i = ...)` declarations. Integer storage and generated operations are 32-bit. This is a deliberately restricted language, not full C.

## Compiler options

```sh
minic.exe examples/basic.mc --tokens
minic.exe examples/basic.mc --ir                 # optimized quadruples
minic.exe examples/basic.mc --ir-raw             # before optimization
minic.exe examples/basic.mc --asm out.s
minic.exe examples/basic.mc --asm-raw out-raw.s
gcc out.s -o program.exe
program.exe
```

## Optimization status

The optimizer performs local constant/copy propagation, selected constant folding, basic-block value numbering/DAG-style expression sharing, and conservative dead-definition removal. It keeps variable writes that may be live at a block boundary; it removes a variable write when a later write overwrites it before any intervening read, and removes temporary definitions with no later use. Optimization does not perform global dataflow analysis across control-flow edges. The raw modes support differential testing; the suite compares output for runtime-dependent repeated expressions, including a case where an expression's original destination is later overwritten.

This is not a complete implementation of every optimization listed in the assignment: algebraic simplification coverage is limited, and the optimizer does not build a separately exposed graph and reconstruct every basic-block statement from that graph. See [docs/requirements-crosswalk.md](docs/requirements-crosswalk.md) for the detailed requirement mapping and gaps.

## Known limitations

This is a teaching prototype, not a production compiler. Runtime division by zero is not diagnosed statically. The generated assembly and ABI assumptions are specific to the selected MinGW-w64 x86-64 environment. Error handling reports the first error and does not attempt parser recovery.
