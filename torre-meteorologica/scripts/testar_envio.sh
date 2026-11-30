#!/usr/bin/env bash
# Teste externo da API (simula o ESP32).
# Uso: BASE_URL=https://host.tailnet.ts.net TOKEN=... ./scripts/testar_envio.sh
set -uo pipefail
: "${BASE_URL:?Defina BASE_URL (sem barra final)}"
: "${TOKEN:?Defina TOKEN (texto plano da estação)}"

json() {  # $1 = ts
  printf '{"ts": %s, "janela_s": 5, "radiacao_wm2": 0.0, "chuva_mm": 0.25, "temperatura_c": 26.8, "umidade_pct": 59.0, "vento_kmh": 11.4}' "$1"
}

echo "== GET /saude (esperado: status ok / banco conectado)"
curl -s "$BASE_URL/saude"; echo; echo

echo "== POST /dados válido (esperado: HTTP 200)"
curl -i -s -X POST "$BASE_URL/dados" \
  -H "Content-Type: application/json" -H "Authorization: Bearer $TOKEN" \
  -d "$(json "$(date +%s)")"; echo; echo

echo "== POST /dados com ts inválido (esperado: HTTP 400)"
curl -i -s -X POST "$BASE_URL/dados" \
  -H "Content-Type: application/json" -H "Authorization: Bearer $TOKEN" \
  -d "$(json 16000)"; echo; echo

echo "== POST /dados com token inválido (esperado: HTTP 401)"
curl -i -s -X POST "$BASE_URL/dados" \
  -H "Content-Type: application/json" -H "Authorization: Bearer token-invalido" \
  -d "$(json "$(date +%s)")"; echo
