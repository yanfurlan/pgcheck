#ifndef PGCHECK_OUTPUT_H
#define PGCHECK_OUTPUT_H

#include <libpq-fe.h>
#include <stdio.h>
#include "checks.h"

typedef enum { FMT_TEXT, FMT_JSON } format_t;

typedef struct {
    FILE    *out;
    format_t fmt;
    int      color;
    int      first_check; /* controla virgulas no JSON */
} reporter_t;

void report_begin(reporter_t *r, const char *dbname, const char *server_version);
void report_check(reporter_t *r, const check_def_t *c, severity_t sev, PGresult *res);
void report_skipped(reporter_t *r, const check_def_t *c, const char *reason);
void report_error(reporter_t *r, const check_def_t *c, const char *msg);
void report_end(reporter_t *r, severity_t worst, int warn, int crit, int errors);

#endif
