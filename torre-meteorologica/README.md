# Torre Meteorológica de Baixo Custo

Estação meteorológica com ESP32 que mede vento, chuva, temperatura e umidade e envia os dados por HTTPS para uma API FastAPI que grava em PostgreSQL.

> **Status:** protótipo. A API foi validada de ponta a ponta com `curl` (envio válido → 200; timestamp inválido → 400).
> Não está confirmado neste repositório: o firmware atualizado rodando contra o servidor, a calibração dos sensores e a precisão das medições.
> Leia [`docs/PROBLEMAS_CONHECIDOS.md`](docs/PROBLEMAS_CONHECIDOS.md) antes de confiar nos dados.

## Arquitetura

```
ESP32 (anemômetro, pluviômetro, DHT)
   │  HTTPS POST /dados  (Authorization: Bearer <token>)
   ▼
URL pública HTTPS (Tailscale Funnel)  ──►  FastAPI/uvicorn (127.0.0.1:8080)
                                                 │
                                                 ▼
                                          PostgreSQL (db_meteorologia)
                                          tabelas: estacoes, leituras
```

Detalhes e decisões: [`docs/ARQUITETURA.md`](docs/ARQUITETURA.md).

## Estrutura

| Pasta | Conteúdo |
|---|---|
| `firmware/` | Projeto PlatformIO do ESP32 (`src/main.cpp`, `include/*.example`) |
| `servidor/` | API (`api_meteorologia.py`), `requirements.txt`, `.env.example`, unit systemd |
| `banco/` | `schema.sql` (**reconstruído do código — conferir com o banco real**) |
| `scripts/` | `gerar_token.sh` (token + SQL), `testar_envio.sh` (teste externo da API) |
| `docs/` | Arquitetura, problemas conhecidos, checklist de migração de servidor |

## Contrato da API

`POST /dados` — header `Authorization: Bearer <token da estação>`, corpo JSON:

| Campo | Tipo | Obrigatório | Observação |
|---|---|---|---|
| `ts` | int | sim | epoch UTC em segundos; `< 1700000000` é rejeitado (400) |
| `janela_s` | int | sim | duração da janela de medição |
| `radiacao_wm2` | float | sim | hoje o firmware envia 0.0 fixo (ver problemas conhecidos) |
| `chuva_mm` | float | sim | chuva acumulada **na janela** |
| `vento_kmh` | float | sim | |
| `temperatura_c` | float | não | `null` se o sensor falhar |
| `umidade_pct` | float | não | `null` se o sensor falhar |
| `rajada_kmh` | float | não | aceito, **mas não gravado** |

Respostas: `200` ok (inclusive pacote duplicado para o mesmo `ts`), `400` timestamp inválido, `401` token inválido ou estação inativa, `422` corpo fora do formato, `500` erro interno/banco indisponível.
`GET /saude` — `{"status":"ok","banco":"conectado"|"falha"}`.

## Como rodar

**Servidor** (ver checklist completo em [`docs/MIGRACAO_SERVIDOR.md`](docs/MIGRACAO_SERVIDOR.md)):

```bash
cd servidor
python3 -m venv venv && source venv/bin/activate
pip install -r requirements.txt
cp .env.example .env && chmod 600 .env   # preencher DB_USER e DB_PASSWORD
psql -h localhost -U <usuario> -d db_meteorologia -f ../banco/schema.sql
uvicorn api_meteorologia:app --host 127.0.0.1 --port 8080
```

**Estação:**

```bash
./scripts/gerar_token.sh         # imprime o token e o SQL que cadastra o hash dele
cd firmware/include
cp secrets.h.example secrets.h   # Wi-Fi, token, URL do servidor
cp ca_cert.h.example ca_cert.h   # certificado raiz que assina o domínio do servidor
cd .. && pio run -t upload
```

**Teste externo:** `BASE_URL=https://<host> TOKEN=<token> ./scripts/testar_envio.sh`

## Segredos

Nunca versionados (ver `.gitignore`): `servidor/.env`, `firmware/include/secrets.h`, dumps `*.sql` (exceto `banco/schema.sql`), `.bash_history`.
O banco guarda só o SHA-256 do token; o texto plano existe apenas no `secrets.h` do ESP32.

## Licença

Ainda não definida. Sem arquivo de licença, o código fica com todos os direitos reservados; defina antes de tornar o repositório público.
