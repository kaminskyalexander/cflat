<h1 align="center">
  <img src="docs/cflat_logo.svg" width="112" alt="C&#9837;">
</h1>

<p align="center">
  <strong>C&#9837;</strong> is a small subset of C created with the goal of learning how compilers work.
</p>

<p align="center">
  The C&#9837; compiler is written in C++23 and emits LLVM IR or x86-64 Machine IR.
</p>

<p align="center">
  <a href="docs/language.md">Language specification</a> &middot;
  <a href="docs/runtime.md">Runtime behavior</a> &middot;
  <a href="data/cflat.td">TableGen grammar</a>
</p>

## Compiler architecture

<p align="center">
  <img src="docs/architecture.svg">
</p>

## Examples

### LLVM IR

Compile the program from the diagram to LLVM IR and run it with LLVM’s `lli`.

```sh
cat > build/main.cf <<'EOF'
int main() {
    int x = 6;
    return x * 7;
}
EOF

./build/cflat build/main.cf > build/main.ll
lli build/main.ll
echo $?
```

```text
42
```

### Machine IR targeting x86-64 Linux

This version calls `println` from the [C&#9837; runtime](src/runtime/runtime.c)
to print the result. Use `llc` to compile the optimized MIR
to an object file and `ld` to link it with the runtime and libc. The paths to
the dynamic loader and `crt1.o` may vary by Linux distribution.

```sh
cat > build/print.cf <<'EOF'
int main() {
    int x = 6;
    println(x * 7);
    return 0;
}
EOF

./build/cflat --emit-mir -O build/print.cf > build/print.mir
llc -start-after=finalize-isel -filetype=obj build/print.mir -o build/print.o
ld -I/lib64/ld-linux-x86-64.so.2 /usr/lib64/crt1.o \
    build/print.o build/runtime/libcflat_runtime.a -lc -o build/print
./build/print
```

```text
42
```

## Build and run

Requirements:
- A C and C++ toolchain with C++23 support
- CMake 3.25 or newer
- A build tool such as Ninja or Make
- LLVM 23 headers, libraries (including X86), and CMake package files

```sh
cmake -S . -B build
cmake --build build
./build/cflat path/to/source.cf
```

> [!TIP]
> If CMake cannot find LLVM 23, add `-DLLVM_DIR=/path/to/llvm/lib/cmake/llvm`
> to the configure command. `llvm-config --cmakedir` from the desired LLVM
> installation prints that directory.

## Correctness tests

The [unit tests](unittests) use GoogleTest. The [regression tests](test) require
LLVM lit, FileCheck, and `llc`. On native x86-64 Linux, [integration tests](test/integration)
also require `ld` and glibc development files.

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

## Benchmarks

The [benchmarks](benchmarks) require Google Benchmark.

```sh
cmake -S . -B build/benchmarks \
    -DCMAKE_BUILD_TYPE=Release -DCFLAT_BUILD_BENCHMARKS=ON
cmake --build build/benchmarks --target cflat_benchmarks
./build/benchmarks/cflat_benchmarks --benchmark_repetitions=5
```
