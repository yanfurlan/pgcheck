# pgcheck

Health-check de PostgreSQL escrito em **C puro** com `libpq`. Executa uma bateria de verificações operacionais de DBA, gera relatório em texto ou JSON e retorna **exit code compatível com Nagios/Icinga**, o que permite usá-lo em monitoramento, cron e pipelines de CI.

```
$ pgcheck -d "host=db1 dbname=app user=monitor"
pgcheck - banco 'app' (PostgreSQL 16.15)
==========================================================

[OK] connections - Uso de conexoes vs max_connections

[CRIT] blocking_locks - Sessoes bloqueadas e quem as bloqueia
  blocked_pid | blocked_user | blocking_pid | blocking_user | waiting_for | blocked_query
  ------------+--------------+--------------+---------------+-------------+------------------------------------
  2922        | app          | 2917         | app           | 00:00:06    | UPDATE clientes SET nome='y' WHERE ...

[WARN] unused_indexes - Indices nunca usados ...
  schemaname | table_name | index_name        | size
  -----------+------------+-------------------+------
  public     | pedidos    | idx_pedidos_valor | 12 MB
==========================================================
RESULTADO: CRIT  (1 warning, 1 critical, 0 erro)
```

## Checks

| Check | Severidade | Limiar padrão | O que detecta |
|---|---|---|---|
| `server_info` | INFO | – | versão, uptime, tamanho total |
| `connections` | WARN | 80 % | uso de `max_connections` |
| `cache_hit` | WARN | 95 % | cache hit ratio por banco |
| `long_queries` | WARN | 300 s | queries ativas de longa duração (PG ≥ 10) |
| `idle_in_tx` | WARN | 300 s | sessões `idle in transaction` |
| `blocking_locks` | CRIT | 5 s | quem bloqueia quem (PG ≥ 9.6) |
| `xid_wraparound` | CRIT | 40 % | idade do `datfrozenxid` vs 2³¹ |
| `dead_tuples` | WARN | 20 % | tabelas com bloat provável |
| `unused_indexes` | WARN | 10 MB | índices nunca usados (exclui PK/unique) |
| `missing_pk` | WARN | – | tabelas sem chave primária |
| `replication` | CRIT | 30 s | replay lag em réplicas (PG ≥ 10) |

Checks não suportados pela versão do servidor são marcados como `SKIPPED`, não como erro.

## Compilar

Dependências: `gcc` (ou `clang`), `make`, `libpq-dev` (Debian/Ubuntu) / `libpq-devel` (RHEL).

```bash
make
sudo make install   # opcional
```

## Uso

```
-d, --dsn STR        string de conexão libpq (padrão: variáveis PG*)
-f, --format FMT     text | json
-o, --only a,b,c     executa somente estes checks
-s, --skip a,b,c     pula estes checks
-S, --set nome=valor sobrescreve limiar (repetível)
-t, --timeout MS     statement_timeout por check (padrão 10000)
    --no-color
-l, --list           lista checks e limiares
```

```bash
# Nagios/Icinga: 0=OK 1=WARN 2=CRIT 3=UNKNOWN
pgcheck -d "service=prod_ro" --no-color

# JSON para ingestão (jq, Loki, Elastic...)
pgcheck -f json --set long_queries=60 | jq '.checks[] | select(.status=="CRIT")'

# Cron
*/5 * * * * pgcheck -f json >> /var/log/pgcheck.jsonl
```

## Decisões de design

- **Sessão defensiva**: a conexão roda com `default_transaction_read_only = on`, `statement_timeout` e `application_name = 'pgcheck'`, então a ferramenta nunca escreve nem trava o servidor.
- **Checks orientados a dados**: cada check é uma struct (`checks.c`) com SQL, limiar e severidade. O SQL retorna *apenas* as linhas problemáticas; "tem linhas" = achado. Adicionar um check novo é adicionar uma entrada na tabela.
- **Sem injeção de SQL**: limiares são passados como parâmetro (`PQexecParams`), nunca concatenados.
- **Privilégio mínimo**: funciona com um role que tenha apenas `pg_monitor`:
  ```sql
  CREATE ROLE monitor LOGIN PASSWORD '...';
  GRANT pg_monitor TO monitor;
  ```
- Saída alinhada com UTF-8 e JSON com escape correto.
- Compilado com `-Wall -Wextra -Wpedantic -Wshadow` e validado com AddressSanitizer/UBSan.

## Testes

Testes de integração contra um PostgreSQL real, com um cenário (`tests/seed.sql`) que planta problemas conhecidos:

```bash
docker compose up -d
export PGCHECK_TEST_DSN="host=localhost port=5432 user=postgres password=pg dbname=postgres"
make test
```

## Estrutura

```
src/checks.[ch]   definição declarativa dos checks
src/output.[ch]   relatório texto/JSON
src/main.c        CLI, sessão, orquestração e exit codes
tests/            seed.sql + run_tests.sh
```

## Roadmap

- Checks de `pg_stat_statements`, tamanho de tabelas/índices e bloat estimado (pgstattuple)
- Modo `--watch` com intervalo
- Saída no formato Nagios *plugin* (`status|perfdata`) e Prometheus textfile
- Suporte a múltiplos bancos em uma execução

## Licença

MIT
