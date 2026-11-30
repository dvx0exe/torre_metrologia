import os
import hashlib
import logging
from logging.handlers import RotatingFileHandler
from fastapi import FastAPI, HTTPException, Depends
from fastapi.security import HTTPBearer, HTTPAuthorizationCredentials
from pydantic import BaseModel
from typing import Optional
import psycopg2
from psycopg2.pool import ThreadedConnectionPool
from dotenv import load_dotenv

load_dotenv()

# Log rotativo (máx 5MB, 3 backups)
logger = logging.getLogger("Meteorologia")
logger.setLevel(logging.INFO)
handler = RotatingFileHandler('servidor_meteorologia.log', maxBytes=5*1024*1024, backupCount=3)
formatter = logging.Formatter('%(asctime)s - %(levelname)s - %(message)s')
handler.setFormatter(formatter)
logger.addHandler(handler)

app = FastAPI()
security = HTTPBearer()


class DadosMeteorologicos(BaseModel):
    ts: int
    janela_s: int
    radiacao_wm2: float
    chuva_mm: float
    temperatura_c: Optional[float] = None
    umidade_pct: Optional[float] = None
    vento_kmh: float
    rajada_kmh: Optional[float] = None


try:
    db_pool = ThreadedConnectionPool(
        1, 20,
        host=os.getenv("DB_HOST", "localhost"),
        database=os.getenv("DB_NAME", "db_meteorologia"),
        user=os.getenv("DB_USER", "dvxdias"),
        password=os.getenv("DB_PASSWORD")
    )
except Exception as e:
    logger.error(f"Erro no pool: {e}")
    db_pool = None


@app.get("/saude")
def health_check():
    return {"status": "ok", "banco": "conectado" if db_pool else "falha"}


@app.post("/dados")
def receber_dados(dados: DadosMeteorologicos, credenciais: HTTPAuthorizationCredentials = Depends(security)):
    if dados.ts < 1700000000:
        logger.warning(f"Rejeitado: ts inválido ({dados.ts}).")
        raise HTTPException(status_code=400, detail="Timestamp invalido (falha NTP)")

    if not db_pool:
        raise HTTPException(status_code=500, detail="Banco de dados indisponivel")

    conn = None
    cursor = None
    try:
        conn = db_pool.getconn()
        cursor = conn.cursor()

        hash_recebido = hashlib.sha256(credenciais.credentials.encode('utf-8')).hexdigest()

        cursor.execute("SELECT id FROM estacoes WHERE token_hash = %s AND ativa = TRUE;", (hash_recebido,))
        estacao = cursor.fetchone()

        if not estacao:
            logger.warning("Tentativa de acesso negada: Token invalido.")
            raise HTTPException(status_code=401, detail="Acesso Negado")

        estacao_id = estacao[0]

        cursor.execute("""
            INSERT INTO leituras (
                estacao_id, coletado_em, janela_s, radiacao_wm2,
                chuva_mm, temperatura_c, umidade_pct, vento_kmh
            ) VALUES (
                %s, to_timestamp(%s), %s, %s, %s, %s, %s, %s
            ) ON CONFLICT (estacao_id, coletado_em) DO NOTHING
        """, (
            estacao_id, dados.ts, dados.janela_s, dados.radiacao_wm2,
            dados.chuva_mm, dados.temperatura_c, dados.umidade_pct, dados.vento_kmh
        ))

        if cursor.rowcount == 0:
            msg = "Dados ignorados (pacote duplicado para este timestamp)."
            codigo = 200
        else:
            msg = "Leitura registrada com sucesso."
            codigo = 201

        conn.commit()
        return {"status": "OK", "mensagem": msg}

    except HTTPException:
        if conn: conn.rollback()
        raise
    except Exception as e:
        if conn: conn.rollback()
        logger.error(f"Erro BD: {e}")
        raise HTTPException(status_code=500, detail="Erro interno no servidor")
    finally:
        if cursor: cursor.close()
        if conn: db_pool.putconn(conn)
