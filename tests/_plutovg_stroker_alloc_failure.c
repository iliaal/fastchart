/* Strokes one path while the n-th buffer growth of the plutovg stroker
 * fails, for every n. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *fault_calloc(size_t count, size_t size);
static void *fault_realloc(void *p, size_t size);
static void fault_free(void *p);

#define calloc fault_calloc
#define realloc fault_realloc
#define free fault_free
#include "plutovg-ft-stroker.c"
#undef calloc
#undef realloc
#undef free
#include "plutovg-private.h"

typedef struct {
    size_t size;
    size_t released;
} block_header;

static int growths, fail_at, stale;

static void *fault_calloc(size_t count, size_t size)
{
    block_header *h = calloc(1, sizeof(*h) + count * size);
    if (!h) abort();
    h->size = count * size;
    return h + 1;
}

/* Released blocks stay allocated and marked, so a second release is counted
 * instead of crashing. */
static void fault_free(void *p)
{
    if (!p) return;
    block_header *h = (block_header *)p - 1;
    if (h->released) stale++;
    h->released = 1;
    memset(p, 0, h->size);
}

static void *fault_realloc(void *p, size_t size)
{
    if (++growths == fail_at) return NULL;
    void *q = fault_calloc(1, size);
    if (p) {
        memcpy(q, p, ((block_header *)p - 1)->size);
        fault_free(p);
    }
    return q;
}

static int stroke(int n)
{
    plutovg_path_t *path = plutovg_path_create();
    for (int i = 0; i < 20; i++) {
        plutovg_path_move_to(path, i * 3.f, 4.f);
        plutovg_path_line_to(path, i * 3.f + 2.f, 4.f);
        plutovg_path_line_to(path, i * 3.f + 2.f, 60.f);
        plutovg_path_close(path);
    }
    plutovg_matrix_t matrix;
    plutovg_matrix_init_identity(&matrix);
    plutovg_stroke_data_t data = {0};
    data.style.width = 1;
    data.style.miter_limit = 4;
    plutovg_span_buffer_t spans;
    plutovg_span_buffer_init(&spans);

    growths = 0;
    fail_at = n;
    plutovg_rasterize(&spans, path, &matrix, NULL, &data, PLUTOVG_FILL_RULE_NON_ZERO);

    int drawn = spans.spans.size;
    plutovg_span_buffer_destroy(&spans);
    plutovg_path_destroy(path);
    return drawn;
}

int main(void)
{
    int full = stroke(0), total = growths, partial = 0;
    for (int n = 1; n <= total; n++) {
        if (stroke(n) != 0) partial++;
    }
    printf("drawn without a failure: %s\n", full > 0 && total > 4 ? "yes" : "no");
    printf("buffers released twice: %d\n", stale);
    printf("strokes drawn after a failure: %d\n", partial);
    return 0;
}
