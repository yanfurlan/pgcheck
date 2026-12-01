#include "output.h"
#include <stdlib.h>
#include <string.h>

/* ---------- helpers ---------- */

static const char *color_for(const reporter_t *r, severity_t s) {
    if (!r->color) return "";
    switch (s) {
        case SEV_OK:   return "\x1b[32m";
        case SEV_WARN: return "\x1b[33m";
        case SEV_CRIT: return "\x1b[31;1m";
        case SEV_INFO: return "\x1b[36m";
    }
    return "";
}
static const char *reset(const reporter_t *r) { return r->color ? "\x1b[0m" : ""; }

static void json_str(FILE *f, const char *s) {
    fputc('"', f);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
            case '"':  fputs("\\\"", f); break;
            case '\\': fputs("\\\\", f); break;
            case '\n': fputs("\\n", f);  break;
            case '\r': fputs("\\r", f);  break;
            case '\t': fputs("\\t", f);  break;
            default:
                if (*p < 0x20) fprintf(f, "\\u%04x", *p);
                else fputc(*p, f);
        }
    }
    fputc('"', f);
}

/* Conta caracteres UTF-8 (nao bytes) para alinhar colunas corretamente. */
static size_t utf8_len(const char *s) {
    size_t n = 0;
    for (; *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++;
    return n;
}

/* ---------- begin / end ---------- */

void report_begin(reporter_t *r, const char *dbname, const char *server_version) {
    r->first_check = 1;
    if (r->fmt == FMT_JSON) {
        fputs("{\n  \"database\": ", r->out);   json_str(r->out, dbname);
        fputs(",\n  \"server_version\": ", r->out); json_str(r->out, server_version);
        fputs(",\n  \"checks\": [", r->out);
    } else {
        fprintf(r->out, "pgcheck - banco '%s' (PostgreSQL %s)\n", dbname, server_version);
        fputs("==========================================================\n", r->out);
    }
}

void report_end(reporter_t *r, severity_t worst, int warn, int crit, int errors) {
    const char *status = (worst == SEV_OK && errors) ? "UNKNOWN" : severity_name(worst);
    if (r->fmt == FMT_JSON) {
        fprintf(r->out, "\n  ],\n  \"summary\": {\"status\": \"%s\", \"warnings\": %d, \"criticals\": %d, \"errors\": %d}\n}\n",
                status, warn, crit, errors);
    } else {
        fputs("==========================================================\n", r->out);
        fprintf(r->out, "%sRESULTADO: %s%s  (%d warning, %d critical, %d erro)\n",
                color_for(r, errors && worst == SEV_OK ? SEV_WARN : worst), status, reset(r), warn, crit, errors);
    }
}

/* ---------- per-check ---------- */

static void json_header(reporter_t *r, const check_def_t *c, const char *status) {
    fputs(r->first_check ? "\n    {" : ",\n    {", r->out);
    r->first_check = 0;
    fputs("\"name\": ", r->out);        json_str(r->out, c->name);
    fputs(", \"description\": ", r->out); json_str(r->out, c->description);
    fputs(", \"status\": ", r->out);    json_str(r->out, status);
}

void report_skipped(reporter_t *r, const check_def_t *c, const char *reason) {
    if (r->fmt == FMT_JSON) {
        json_header(r, c, "SKIPPED");
        fputs(", \"reason\": ", r->out); json_str(r->out, reason);
        fputc('}', r->out);
    } else {
        fprintf(r->out, "\n[SKIP] %s - %s\n", c->name, reason);
    }
}

void report_error(reporter_t *r, const check_def_t *c, const char *msg) {
    if (r->fmt == FMT_JSON) {
        json_header(r, c, "ERROR");
        fputs(", \"error\": ", r->out); json_str(r->out, msg);
        fputc('}', r->out);
    } else {
        fprintf(r->out, "\n[ERRO] %s - %s", c->name, msg);
        if (msg[0] && msg[strlen(msg) - 1] != '\n') fputc('\n', r->out);
    }
}

static void text_table(reporter_t *r, PGresult *res) {
    int nr = PQntuples(res), nc = PQnfields(res);
    size_t *w = calloc((size_t)nc, sizeof *w);
    if (!w) return;

    for (int j = 0; j < nc; j++) w[j] = utf8_len(PQfname(res, j));
    for (int i = 0; i < nr; i++)
        for (int j = 0; j < nc; j++) {
            size_t l = PQgetisnull(res, i, j) ? 4 : utf8_len(PQgetvalue(res, i, j));
            if (l > w[j]) w[j] = l;
        }

    fputs("  ", r->out);
    for (int j = 0; j < nc; j++) {
        const char *n = PQfname(res, j);
        if (j < nc - 1) fprintf(r->out, "%s%*s | ", n, (int)(w[j] - utf8_len(n)), "");
        else fprintf(r->out, "%s\n", n);
    }
    fputs("  ", r->out);
    for (int j = 0; j < nc; j++) {
        for (size_t k = 0; k < w[j]; k++) fputc('-', r->out);
        fputs(j < nc - 1 ? "-+-" : "\n", r->out);
    }
    for (int i = 0; i < nr; i++) {
        fputs("  ", r->out);
        for (int j = 0; j < nc; j++) {
            const char *v = PQgetisnull(res, i, j) ? "NULL" : PQgetvalue(res, i, j);
            if (j < nc - 1) fprintf(r->out, "%s%*s | ", v, (int)(w[j] - utf8_len(v)), "");
            else fprintf(r->out, "%s\n", v);
        }
    }
    free(w);
}

void report_check(reporter_t *r, const check_def_t *c, severity_t sev, PGresult *res) {
    int nr = PQntuples(res), nc = PQnfields(res);

    if (r->fmt == FMT_JSON) {
        json_header(r, c, severity_name(sev));
        fprintf(r->out, ", \"rows\": %d, \"data\": [", nr);
        for (int i = 0; i < nr; i++) {
            fputs(i ? ", {" : "{", r->out);
            for (int j = 0; j < nc; j++) {
                if (j) fputs(", ", r->out);
                json_str(r->out, PQfname(res, j));
                fputs(": ", r->out);
                if (PQgetisnull(res, i, j)) fputs("null", r->out);
                else json_str(r->out, PQgetvalue(res, i, j));
            }
            fputc('}', r->out);
        }
        fputs("]}", r->out);
        return;
    }

    fprintf(r->out, "\n%s[%s]%s %s - %s\n", color_for(r, sev), severity_name(sev),
            reset(r), c->name, c->description);
    if (nr > 0) text_table(r, res);
}
