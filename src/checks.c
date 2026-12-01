#include "checks.h"
#include <string.h>

/* Checks ordenados do mais informativo ao mais critico de investigar. */
check_def_t g_checks[] = {
  {
    "server_info", "Versao, uptime e tamanho do cluster",
    "SELECT split_part(version(), ' on ', 1) AS version, "
    "       date_trunc('second', now() - pg_postmaster_start_time())::text AS uptime, "
    "       pg_size_pretty(sum(pg_database_size(datname))) AS total_size, "
    "       count(*) AS databases "
    "  FROM pg_database WHERE NOT datistemplate",
    0, 0, "", SEV_INFO, 0
  },
  {
    "connections", "Uso de conexoes vs max_connections",
    "SELECT count(*) AS in_use, "
    "       current_setting('max_connections')::int AS max_conn, "
    "       round(100.0 * count(*) / current_setting('max_connections')::int, 1) AS pct_used "
    "  FROM pg_stat_activity "
    " HAVING 100.0 * count(*) / current_setting('max_connections')::int >= $1",
    1, 80, "% de max_connections", SEV_WARN, 0
  },
  {
    "cache_hit", "Cache hit ratio por banco (shared_buffers)",
    "SELECT datname, blks_hit, blks_read, "
    "       round(100.0 * blks_hit / nullif(blks_hit + blks_read, 0), 2) AS hit_pct "
    "  FROM pg_stat_database "
    " WHERE datname IS NOT NULL AND blks_hit + blks_read > 10000 "
    "   AND 100.0 * blks_hit / nullif(blks_hit + blks_read, 0) < $1 "
    " ORDER BY hit_pct",
    1, 95, "% minimo", SEV_WARN, 0
  },
  {
    "long_queries", "Queries ativas ha mais de N segundos",
    "SELECT pid, usename, datname, state, "
    "       date_trunc('second', now() - query_start)::text AS running_for, "
    "       left(regexp_replace(query, '\\s+', ' ', 'g'), 120) AS query "
    "  FROM pg_stat_activity "
    " WHERE state = 'active' AND pid <> pg_backend_pid() "
    "   AND backend_type = 'client backend' "
    "   AND extract(epoch FROM now() - query_start) > $1 "
    " ORDER BY query_start",
    1, 300, "segundos", SEV_WARN, 100000
  },
  {
    "idle_in_tx", "Sessoes idle in transaction ha mais de N segundos",
    "SELECT pid, usename, datname, "
    "       date_trunc('second', now() - xact_start)::text AS tx_age, "
    "       date_trunc('second', now() - state_change)::text AS idle_for, "
    "       left(regexp_replace(query, '\\s+', ' ', 'g'), 100) AS last_query "
    "  FROM pg_stat_activity "
    " WHERE state IN ('idle in transaction', 'idle in transaction (aborted)') "
    "   AND extract(epoch FROM now() - state_change) > $1 "
    " ORDER BY state_change",
    1, 300, "segundos", SEV_WARN, 0
  },
  {
    "blocking_locks", "Sessoes bloqueadas e quem as bloqueia",
    "SELECT blocked.pid AS blocked_pid, blocked.usename AS blocked_user, "
    "       blocking.pid AS blocking_pid, blocking.usename AS blocking_user, "
    "       date_trunc('second', now() - blocked.query_start)::text AS waiting_for, "
    "       left(regexp_replace(blocked.query, '\\s+', ' ', 'g'), 100) AS blocked_query "
    "  FROM pg_stat_activity blocked "
    "  JOIN LATERAL unnest(pg_blocking_pids(blocked.pid)) AS b(pid) ON true "
    "  JOIN pg_stat_activity blocking ON blocking.pid = b.pid "
    " WHERE extract(epoch FROM now() - blocked.query_start) > $1 "
    " ORDER BY blocked.query_start",
    1, 5, "segundos", SEV_CRIT, 90600
  },
  {
    "xid_wraparound", "Idade do datfrozenxid (risco de wraparound)",
    "SELECT datname, age(datfrozenxid) AS xid_age, "
    "       round(100.0 * age(datfrozenxid) / 2147483647, 1) AS pct_to_wraparound "
    "  FROM pg_database "
    " WHERE 100.0 * age(datfrozenxid) / 2147483647 >= $1 "
    " ORDER BY xid_age DESC",
    1, 40, "% do limite de 2^31", SEV_CRIT, 0
  },
  {
    "dead_tuples", "Tabelas com alta proporcao de tuplas mortas (bloat provavel)",
    "SELECT schemaname, relname, n_live_tup, n_dead_tup, "
    "       round(100.0 * n_dead_tup / nullif(n_live_tup + n_dead_tup, 0), 1) AS dead_pct, "
    "       coalesce(date_trunc('second', last_autovacuum)::text, 'never') AS last_autovacuum "
    "  FROM pg_stat_user_tables "
    " WHERE n_dead_tup > 1000 "
    "   AND 100.0 * n_dead_tup / nullif(n_live_tup + n_dead_tup, 0) >= $1 "
    " ORDER BY n_dead_tup DESC LIMIT 20",
    1, 20, "% dead tuples", SEV_WARN, 0
  },
  {
    "unused_indexes", "Indices nunca usados (nao unicos, fora de PK) maiores que N MB",
    "SELECT s.schemaname, s.relname AS table_name, s.indexrelname AS index_name, "
    "       pg_size_pretty(pg_relation_size(s.indexrelid)) AS size "
    "  FROM pg_stat_user_indexes s "
    "  JOIN pg_index i ON i.indexrelid = s.indexrelid "
    " WHERE s.idx_scan = 0 AND NOT i.indisunique AND NOT i.indisprimary "
    "   AND pg_relation_size(s.indexrelid) > $1::bigint * 1024 * 1024 "
    " ORDER BY pg_relation_size(s.indexrelid) DESC LIMIT 20",
    1, 10, "MB", SEV_WARN, 0
  },
  {
    "missing_pk", "Tabelas de usuario sem chave primaria",
    "SELECT n.nspname AS schemaname, c.relname AS table_name "
    "  FROM pg_class c JOIN pg_namespace n ON n.oid = c.relnamespace "
    " WHERE c.relkind = 'r' "
    "   AND n.nspname NOT IN ('pg_catalog', 'information_schema') "
    "   AND n.nspname NOT LIKE 'pg_toast%' "
    "   AND NOT EXISTS (SELECT 1 FROM pg_constraint k "
    "                    WHERE k.conrelid = c.oid AND k.contype = 'p') "
    " ORDER BY 1, 2",
    0, 0, "", SEV_WARN, 0
  },
  {
    "replication", "Replicas com atraso (replay lag) acima de N segundos",
    "SELECT application_name, client_addr::text AS client, state, sync_state, "
    "       coalesce(extract(epoch FROM replay_lag), 0)::int AS replay_lag_s, "
    "       pg_size_pretty(pg_wal_lsn_diff(pg_current_wal_lsn(), replay_lsn)) AS lag_bytes "
    "  FROM pg_stat_replication "
    " WHERE coalesce(extract(epoch FROM replay_lag), 0) > $1 "
    " ORDER BY replay_lag_s DESC",
    1, 30, "segundos", SEV_CRIT, 100000
  },
};

const size_t g_checks_count = sizeof(g_checks) / sizeof(g_checks[0]);

const char *severity_name(severity_t s) {
    switch (s) {
        case SEV_OK:   return "OK";
        case SEV_WARN: return "WARN";
        case SEV_CRIT: return "CRIT";
        case SEV_INFO: return "INFO";
    }
    return "?";
}

check_def_t *find_check(const char *name) {
    for (size_t i = 0; i < g_checks_count; i++)
        if (strcmp(g_checks[i].name, name) == 0) return &g_checks[i];
    return NULL;
}
