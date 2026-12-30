// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    unsigned intervals, over33ms, over50ms, duplicates;
    double medianMs, p95Ms, p99Ms, maximumMs, fps;
} MastFrameTiming;
static inline int mast_frame_time_order(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
// Presentation callbacks may arrive out of order. Sort timestamps before
// calculating intervals, omit duplicates, and never count display-link ticks.
static inline MastFrameTiming mast_frame_timing(const double *times, unsigned count) {
    MastFrameTiming result = {0};
    if (count < 2) return result;
    double *sorted = malloc(count * sizeof *sorted);
    if (!sorted) return result;
    unsigned n = 0;
    for (unsigned i = 0; i < count; ++i) if (isfinite(times[i]) && times[i] > 0) sorted[n++] = times[i];
    qsort(sorted, n, sizeof *sorted, mast_frame_time_order);
    double first = n ? sorted[0] : 0, last = first;
    for (unsigned i = 1; i < n; ++i) {
        double time = sorted[i], delta = (time - last) * 1000;
        if (delta <= 0) { result.duplicates++; continue; }
        sorted[result.intervals++] = delta;
        if (delta > 1000.0 / 30 + 0.01) result.over33ms++;
        if (delta > 50.01) result.over50ms++;
        last = time;
    }
    if (result.intervals) {
        qsort(sorted, result.intervals, sizeof *sorted, mast_frame_time_order);
        result.medianMs = sorted[(unsigned)ceil(result.intervals * .50) - 1];
        result.p95Ms = sorted[(unsigned)ceil(result.intervals * .95) - 1];
        result.p99Ms = sorted[(unsigned)ceil(result.intervals * .99) - 1];
        result.maximumMs = sorted[result.intervals - 1];
        result.fps = result.intervals / (last - first);
    }
    free(sorted);
    return result;
}
