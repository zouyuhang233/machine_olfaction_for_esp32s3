#!/usr/bin/env bash
# 一次性引导：确保 DATASET_TOKEN 存在（不覆盖已有值），准备部署目录
set -euo pipefail
ENVF=/opt/host-h5-relay/relay.env

if grep -q '^DATASET_TOKEN=' "$ENVF"; then
  echo "DATASET_TOKEN=present"
else
  TOKEN=$(head -c 48 /dev/urandom | base64 | tr -dc 'A-Za-z0-9' | head -c 32)
  {
    printf '\n# 数据集平台写接口令牌（olfaction-dataset-web，2026-12-12 自动生成）\n'
    printf 'DATASET_TOKEN=%s\n' "$TOKEN"
  } >> "$ENVF"
  chmod 600 "$ENVF"
  echo "DATASET_TOKEN=generated"
fi

# 供本机运维脚本读取（仅 root 可读，不进仓库）
grep '^DATASET_TOKEN=' "$ENVF" | cut -d= -f2- > /root/.olfaction-dataset-token
chmod 600 /root/.olfaction-dataset-token
echo "token_key_len=$(wc -c < /root/.olfaction-dataset-token)"

mkdir -p /opt/olfaction-portal /var/www/olfaction
chmod 755 /opt/olfaction-portal /var/www/olfaction
echo "dirs_ready"
