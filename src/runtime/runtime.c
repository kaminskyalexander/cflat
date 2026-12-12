#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

int32_t* cflat_alloc(int32_t count) {
    if (count <= 0)
        return NULL;
    return calloc((size_t)count, sizeof(int32_t));
}

void cflat_println(int32_t value) {
    printf("%" PRId32 "\n", value);
}
