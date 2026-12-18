# Runtime behavior

cflat uses the platform C library when linked into an executable. The target's
data layout determines the size and alignment of pointers. `int` is always 32
bits.

## Built-in functions

| Signature                 | Behavior                                                                                                              |
| ------------------------- | --------------------------------------------------------------------------------------------------------------------- |
| `int* alloc(int count)`   | Allocates `count` zero-initialized integers. Returns `NULL` if the count is zero or negative, or if allocation fails. |
| `void free(int* address)` | Releases a live allocation by its starting address. `free(NULL)` has no effect.                                       |
| `int getchar(void)`       | Reads one byte from standard input. Returns its unsigned value or a negative value on EOF or error.                   |
| `int putchar(int value)`  | Writes the low 8 bits to standard output. Returns the written byte as an integer or a negative value on error.        |
| `void println(int value)` | Writes a signed decimal integer and a newline to standard output.                                                     |

A call to a `void` builtin can appear as an expression statement. There are no
`void` variables or user-defined functions that return `void`. Example
allocation and cleanup:

```c
int main(void) {
    int *values = alloc(2);
    int status = 1;

    if (values != NULL) {
        *values = 17;
        *(values + 1) = 25;
        println(*values + *(values + 1));
        free(values);
        status = 0;
    }

    return status;
}
```

## Arithmetic and memory

Integer comparisons are signed. Integer division truncates toward zero, and the
remainder has the sign of the dividend when nonzero. Signed overflow, division
or remainder by zero, and division or remainder of the smallest integer by `-1`
have undefined behavior.

Pointer arithmetic and ordering apply within a live allocation or local integer
object, including its one-past position. Pointer subtraction returns a signed
element count that must fit in `int`. Equality and inequality can also compare
pointers to different objects and to `NULL`.

Reading or writing through a null, one-past, dangling, or otherwise invalid
pointer has undefined behavior. A local integer's address is valid only during
its function invocation. Passing an interior pointer, a pointer to a local, or
an already freed allocation to `free` is undefined.

## Linking

The IR backend emits external declarations for the builtins a program uses.
`getchar`, `putchar`, and `free` use the platform C ABI directly. The
[static runtime library](../src/runtime/runtime.c) implements `cflat_alloc` and
`cflat_println`.
