#!/usr/bin/env bash
# Gera um token novo para a estação e o SQL para cadastrá-lo.
# O banco guarda apenas o sha256 do token; o texto plano vai SÓ no secrets.h do ESP32.
set -euo pipefail

TOKEN="$(openssl rand -hex 32)"
HASH="$(printf '%s' "$TOKEN" | sha256sum | awk '{print $1}')"

echo "TOKEN (colocar em SECRET_TOKEN no secrets.h; não commitar, não colar em chats):"
echo "$TOKEN"
echo
echo "Estação nova  -> rodar no servidor:"
echo "INSERT INTO estacoes (token_hash, ativa) VALUES ('$HASH', TRUE);"
echo
echo "Rotação de token de estação existente (id 1) -> rodar no servidor:"
echo "UPDATE estacoes SET token_hash = '$HASH' WHERE id = 1;"
