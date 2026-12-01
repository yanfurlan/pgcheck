/*
 * pgcheck - health-check de PostgreSQL em C puro (libpq)
 *
 * Exit codes (compativeis com Nagios/Icinga):
 *   0 = OK, 1 = WARNING, 2 = CRITICAL, 3 = UNKNOWN (erro de conexao/execucao)
 */
#define _POSIX_C_SOURCE 200809L
#include <getopt.h>
#include <libpq-fe.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "checks.h"
#include "output.h"

#define PGCHECK_VERSION "1.0.0"

typedef struct {
    const char *dsn;
    format_t    fmt;
    int         color;      /* -1 = auto */
    int         list_only;
    char       *only;       /* lista separada por virgula */
    char       *skip;
    int         timeout_ms; /* statement_timeout por check */
} options_t;

static void usage(FILE *f, const char *prog) {
    fprintf(f,
        "pgcheck %s - health-check de PostgreSQL\n\n"
        "Uso: %s [opcoes]\n\n"
        "  -d, --dsn STR        string de conexao libpq (padrao: variaveis PG*)\n"
        "  -f, --format FMT     text | json (padrao: text)\n"
        "  -o, --only a,b,c     executa somente estes checks\n"
        "  -s, --skip a,b,c     pula estes checks\n"
        "  -S, --set nome=valor sobrescreve o limiar de um check (repetivel)\n"
        "  -t, --timeout MS     statement_timeout por check (padrao: 10000)\n"
        "      --no-color       desativa cores no modo texto\n"
        "  -l, --list           lista os checks disponiveis e sai\n"
        "  -h, --help           esta ajuda\n"
        "  -V, --version        versao\n\n"
        "Exemplos:\n"
        "  %s -d \"host=db1 dbname=app user=monitor\"\n"
        "  %s -f json --set long_queries=60 --skip missing_pk\n",
        PGCHECK_VERSION, prog, prog, prog);
}

static int in_csv(const char *csv, const char *name) {
    if (!csv) return 0;
    char *copy = strdup(csv);
    if (!copy) return 0;
    int found = 0;
    char *save = NULL;
    for (char *tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save))
        if (strcmp(tok, name) == 0) { found = 1; break; }
    free(copy);
    return found;
}

static int validate_csv(const char *csv, const char *flag) {
    if (!csv) return 0;
    char *copy = strdup(csv);
    if (!copy) return -1;
    int rc = 0;
    char *save = NULL;
    for (char *tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save))
        if (!find_check(tok)) {
            fprintf(stderr, "pgcheck: check desconhecido em %s: '%s' (use --list)\n", flag, tok);
            rc = -1;
        }
    free(copy);
    return rc;
}

static int apply_set(const char *arg) {
    char *copy = strdup(arg);
    if (!copy) return -1;
    char *eq = strchr(copy, '=');
    int rc = -1;
    if (!eq) { fprintf(stderr, "pgcheck: --set espera nome=valor (recebido '%s')\n", arg); goto out; }
    *eq = '\0';
    check_def_t *c = find_check(copy);
    if (!c)               { fprintf(stderr, "pgcheck: check desconhecido: '%s'\n", copy); goto out; }
    if (!c->has_threshold){ fprintf(stderr, "pgcheck: '%s' nao possui limiar\n", copy);   goto out; }
    char *end = NULL;
    long v = strtol(eq + 1, &end, 10);
    if (*(eq + 1) == '\0' || *end != '\0' || v < 0) {
        fprintf(stderr, "pgcheck: valor invalido para '%s': '%s'\n", copy, eq + 1);
        goto out;
    }
    c->threshold = v;
    rc = 0;
out:
    free(copy);
    return rc;
}

static void list_checks(void) {
    printf("%-16s %-6s %-8s %s\n", "CHECK", "SEV", "LIMIAR", "DESCRICAO");
    for (size_t i = 0; i < g_checks_count; i++) {
        const check_def_t *c = &g_checks[i];
        char th[48] = "-";
        if (c->has_threshold) snprintf(th, sizeof th, "%ld", c->threshold);
        printf("%-16s %-6s %-8s %s", c->name, severity_name(c->sev_if_rows), th, c->description);
        if (c->has_threshold) printf(" (limiar em %s)", c->threshold_unit);
        putchar('\n');
    }
}

static int parse_args(int argc, char **argv, options_t *o) {
    static const struct option longopts[] = {
        {"dsn", required_argument, 0, 'd'},   {"format", required_argument, 0, 'f'},
        {"only", required_argument, 0, 'o'},  {"skip", required_argument, 0, 's'},
        {"set", required_argument, 0, 'S'},   {"timeout", required_argument, 0, 't'},
        {"no-color", no_argument, 0, 'n'},    {"list", no_argument, 0, 'l'},
        {"help", no_argument, 0, 'h'},        {"version", no_argument, 0, 'V'},
        {0, 0, 0, 0}};
    int opt;
    while ((opt = getopt_long(argc, argv, "d:f:o:s:S:t:lhV", longopts, NULL)) != -1) {
        switch (opt) {
            case 'd': o->dsn = optarg; break;
            case 'f':
                if (strcmp(optarg, "text") == 0) o->fmt = FMT_TEXT;
                else if (strcmp(optarg, "json") == 0) o->fmt = FMT_JSON;
                else { fprintf(stderr, "pgcheck: formato invalido '%s'\n", optarg); return -1; }
                break;
            case 'o': o->only = optarg; break;
            case 's': o->skip = optarg; break;
            case 'S': if (apply_set(optarg) != 0) return -1; break;
            case 't': o->timeout_ms = atoi(optarg); if (o->timeout_ms <= 0) return -1; break;
            case 'n': o->color = 0; break;
            case 'l': o->list_only = 1; break;
            case 'h': usage(stdout, argv[0]); exit(0);
            case 'V': printf("pgcheck %s\n", PGCHECK_VERSION); exit(0);
            default:  usage(stderr, argv[0]); return -1;
        }
    }
    if (validate_csv(o->only, "--only") || validate_csv(o->skip, "--skip")) return -1;
    return 0;
}

static PGresult *run_check(PGconn *conn, const check_def_t *c) {
    if (c->has_threshold) {
        char buf[32];
        snprintf(buf, sizeof buf, "%ld", c->threshold);
        const char *vals[1] = { buf };
        return PQexecParams(conn, c->sql, 1, NULL, vals, NULL, NULL, 0);
    }
    return PQexecParams(conn, c->sql, 0, NULL, NULL, NULL, NULL, 0);
}

int main(int argc, char **argv) {
    options_t opt = { .dsn = "", .fmt = FMT_TEXT, .color = -1, .timeout_ms = 10000 };
    if (parse_args(argc, argv, &opt) != 0) return 3;
    if (opt.list_only) { list_checks(); return 0; }

    PGconn *conn = PQconnectdb(opt.dsn);
    if (PQstatus(conn) != CONNECTION_OK) {
        fprintf(stderr, "pgcheck: falha na conexao: %s", PQerrorMessage(conn));
        PQfinish(conn);
        return 3;
    }

    /* Sessao defensiva: somente leitura, com timeout e identificada nos logs. */
    char setup[256];
    snprintf(setup, sizeof setup,
             "SET application_name = 'pgcheck'; "
             "SET default_transaction_read_only = on; "
             "SET statement_timeout = %d", opt.timeout_ms);
    PGresult *r0 = PQexec(conn, setup);
    if (PQresultStatus(r0) != PGRES_COMMAND_OK) {
        fprintf(stderr, "pgcheck: erro ao configurar sessao: %s", PQerrorMessage(conn));
        PQclear(r0); PQfinish(conn);
        return 3;
    }
    PQclear(r0);

    int sver = PQserverVersion(conn);
    char sver_s[32];
    snprintf(sver_s, sizeof sver_s, "%d.%d", sver / 10000, (sver / 100) % 100);
    if (sver >= 100000) snprintf(sver_s, sizeof sver_s, "%d.%d", sver / 10000, sver % 100);

    reporter_t rep = { .out = stdout, .fmt = opt.fmt,
                       .color = (opt.color == -1) ? isatty(STDOUT_FILENO) : opt.color };
    report_begin(&rep, PQdb(conn), sver_s);

    severity_t worst = SEV_OK;
    int warn = 0, crit = 0, errors = 0;

    for (size_t i = 0; i < g_checks_count; i++) {
        const check_def_t *c = &g_checks[i];
        if (opt.only && !in_csv(opt.only, c->name)) continue;
        if (in_csv(opt.skip, c->name)) continue;

        if (c->min_pg_version && sver < c->min_pg_version) {
            report_skipped(&rep, c, "versao do servidor nao suportada");
            continue;
        }

        PGresult *res = run_check(conn, c);
        if (PQresultStatus(res) != PGRES_TUPLES_OK) {
            report_error(&rep, c, PQerrorMessage(conn));
            errors++;
            PQclear(res);
            continue;
        }

        severity_t sev = PQntuples(res) > 0 ? c->sev_if_rows : SEV_OK;
        if (sev == SEV_WARN) warn++;
        if (sev == SEV_CRIT) crit++;
        if ((sev == SEV_WARN || sev == SEV_CRIT) && sev > worst) worst = sev;

        report_check(&rep, c, sev, res);
        PQclear(res);
    }

    report_end(&rep, worst, warn, crit, errors);
    PQfinish(conn);

    if (worst == SEV_CRIT) return 2;
    if (errors) return 3;
    return worst == SEV_WARN ? 1 : 0;
}
