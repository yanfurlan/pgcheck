#!/usr/bin/env bash
# Testes de integracao. Requer um PostgreSQL acessivel via PGCHECK_TEST_DSN
# (ex.: "host=localhost port=5432 user=postgres password=pg dbname=postgres").
set -u
BIN=${BIN:-./build/pgcheck}
DSN=${PGCHECK_TEST_DSN:?defina PGCHECK_TEST_DSN}
PSQL="psql -X -q -v ON_ERROR_STOP=1 -d \"$DSN\""
pass=0; fail=0

ok()   { echo "  ok   - $1"; pass=$((pass+1)); }
nok()  { echo "  FAIL - $1"; fail=$((fail+1)); }
expect_exit() { # descricao codigo_esperado cmd...
  local d=$1 want=$2; shift 2
  "$@" >/tmp/pgcheck.out 2>/tmp/pgcheck.err; local got=$?
  [ "$got" -eq "$want" ] && ok "$d" || nok "$d (esperado $want, obtido $got)"
}
expect_out() { grep -q -- "$2" /tmp/pgcheck.out && ok "$1" || nok "$1 (faltou '$2')"; }

eval "$PSQL -f tests/seed.sql" >/dev/null 2>&1 || { echo "falha ao aplicar seed"; exit 3; }

echo "# CLI"
expect_exit "--version"                 0 $BIN --version
expect_exit "--list"                    0 $BIN --list
expect_exit "check desconhecido"        3 $BIN --only nao_existe
expect_exit "limiar invalido"           3 $BIN --set cache_hit=abc
expect_exit "conexao invalida"          3 $BIN -d "host=127.0.0.1 port=1 connect_timeout=2"

echo "# Deteccao de problemas (seed)"
expect_exit "missing_pk gera WARN (1)"  1 $BIN -d "$DSN" --no-color --only missing_pk
expect_out  "aponta log_eventos"          "log_eventos"
expect_exit "unused_indexes gera WARN"  1 $BIN -d "$DSN" --no-color --only unused_indexes
expect_out  "aponta idx_pedidos_valor"    "idx_pedidos_valor"
expect_exit "dead_tuples gera WARN"     1 $BIN -d "$DSN" --no-color --only dead_tuples
expect_exit "skip remove os achados"    0 $BIN -d "$DSN" --no-color --skip missing_pk,unused_indexes,dead_tuples
expect_exit "limiar alto silencia"      0 $BIN -d "$DSN" --no-color --only unused_indexes --set unused_indexes=9999

echo "# JSON"
expect_exit "json gera saida"           1 $BIN -d "$DSN" -f json --only missing_pk
if command -v python3 >/dev/null && python3 -m json.tool </tmp/pgcheck.out >/dev/null 2>&1
then ok "json valido"; else nok "json invalido"; fi

echo; echo "Resultado: $pass ok, $fail falhas"
[ "$fail" -eq 0 ]
