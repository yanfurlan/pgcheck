#ifndef PGCHECK_CHECKS_H
#define PGCHECK_CHECKS_H

#include <stddef.h>

typedef enum { SEV_OK = 0, SEV_WARN = 1, SEV_CRIT = 2, SEV_INFO = 3 } severity_t;

/*
 * Cada check e uma consulta SQL que retorna SOMENTE as linhas problematicas
 * (ou, para checks informativos, as linhas de informacao). O limiar numerico
 * (se existir) e passado como parametro $1 via PQexecParams, nunca por
 * concatenacao de string.
 */
typedef struct {
    const char *name;        /* identificador curto (usado em --only/--skip/--set) */
    const char *description; /* texto para humanos */
    const char *sql;         /* usa $1 quando has_threshold != 0 */
    int         has_threshold;
    long        threshold;   /* valor padrao, pode ser sobrescrito por --set */
    const char *threshold_unit;
    severity_t  sev_if_rows; /* severidade quando houver linhas */
    int         min_pg_version; /* ex.: 100000 para PG10, 0 = qualquer */
} check_def_t;

extern check_def_t g_checks[];
extern const size_t g_checks_count;

const char *severity_name(severity_t s);
check_def_t *find_check(const char *name);

#endif
