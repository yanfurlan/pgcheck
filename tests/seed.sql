-- Cenario de teste: cria problemas tipicos de um banco mal cuidado.
DROP TABLE IF EXISTS pedidos, log_eventos, clientes;
CREATE TABLE clientes (id serial PRIMARY KEY, nome text);
CREATE TABLE pedidos (id serial PRIMARY KEY, cliente_id int, valor numeric, obs text);
CREATE TABLE log_eventos (ts timestamptz, msg text);                -- sem PK
INSERT INTO clientes(nome) SELECT 'c' || g FROM generate_series(1, 1000) g;
INSERT INTO pedidos(cliente_id, valor, obs)
  SELECT (random()*999)::int + 1, random()*100, repeat('x', 50) FROM generate_series(1, 200000);
INSERT INTO log_eventos SELECT now(), 'evento ' || g FROM generate_series(1, 1000) g;
CREATE INDEX idx_pedidos_obs ON pedidos(obs);                        -- nunca usado
CREATE INDEX idx_pedidos_valor ON pedidos(valor);                    -- nunca usado
ALTER TABLE pedidos SET (autovacuum_enabled = off);
UPDATE pedidos SET valor = valor + 1 WHERE id % 2 = 0;               -- gera dead tuples
ANALYZE;
SELECT pg_stat_force_next_flush();
