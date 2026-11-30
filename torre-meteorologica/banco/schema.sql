-- ATENÇÃO: RECONSTRUÍDO a partir do INSERT/SELECT de api_meteorologia.py e da saída do psql.
-- NÃO é um dump do banco real. Contém só as colunas que o código comprova; o banco real pode ter outras
-- (constraints, índices, tipos diferentes). Antes de desligar o servidor antigo, rode:
--   pg_dump -U <usuario> -d db_meteorologia --schema-only --no-owner -f schema_real.sql
-- compare com este arquivo e substitua-o pelo resultado. (schema_real.sql é ignorado pelo git por causa de *.sql;
-- copie o conteúdo para banco/schema.sql.)

CREATE TABLE IF NOT EXISTS estacoes (
    id          SERIAL PRIMARY KEY,
    token_hash  TEXT    NOT NULL UNIQUE,      -- sha256 (hex) do token em texto plano
    ativa       BOOLEAN NOT NULL DEFAULT TRUE
);

CREATE TABLE IF NOT EXISTS leituras (
    id             BIGSERIAL PRIMARY KEY,
    estacao_id     INTEGER          NOT NULL REFERENCES estacoes(id),
    coletado_em    TIMESTAMPTZ      NOT NULL,   -- to_timestamp(ts) no INSERT
    janela_s       INTEGER          NOT NULL,
    radiacao_wm2   DOUBLE PRECISION,            -- hoje o firmware envia 0.0 fixo (ver PROBLEMAS_CONHECIDOS.md)
    chuva_mm       DOUBLE PRECISION,
    temperatura_c  DOUBLE PRECISION,
    umidade_pct    DOUBLE PRECISION,
    vento_kmh      DOUBLE PRECISION,
    UNIQUE (estacao_id, coletado_em)            -- exigido pelo ON CONFLICT do INSERT
);
