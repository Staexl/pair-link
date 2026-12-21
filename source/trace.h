#pragma once
#include "logic.h"

// Event labels are short application constants. A null or empty label
// records a sample only when something changed since the last sample.
void trace_record(uint64_t ms, const char *event, const Snapshot *s, const Trial *t);
bool trace_save(const char *directory);
