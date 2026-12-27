#!/usr/bin/env bash
# One-command setup for Mossglen Gemini Agent Server on a Debian/Ubuntu GCP VM.
set -euo pipefail

REPO_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
SERVER_DIR="$REPO_DIR/server"
CURRENT_USER="$(whoami)"

echo "[1/4] Creating Python virtual environment and installing dependencies..."
python3 -m venv "$SERVER_DIR/.venv"
"$SERVER_DIR/.venv/bin/pip" install --upgrade pip -q
"$SERVER_DIR/.venv/bin/pip" install -r "$SERVER_DIR/requirements.txt" -q

if [ ! -f "$SERVER_DIR/.env" ]; then
  cp "$SERVER_DIR/.env.example" "$SERVER_DIR/.env"
  echo "[!] Created $SERVER_DIR/.env — edit it and set GEMINI_API_KEY before starting!"
fi

echo "[2/4] Installing systemd service (mossglen.service)..."
sed \
  -e "s|__USER__|$CURRENT_USER|g" \
  -e "s|__REPO_DIR__|$REPO_DIR|g" \
  "$SERVER_DIR/deploy/mossglen.service" | sudo tee /etc/systemd/system/mossglen.service >/dev/null

sudo systemctl daemon-reload
sudo systemctl enable mossglen.service
sudo systemctl restart mossglen.service

echo "[3/4] Installing 3x/day villager reflection cron (08:00, 14:00, 20:00)..."
CRON_LINES=$(cat <<EOF
# Mossglen scheduled Gemini villager reflections
0 8 * * *  bash -c 'set -a; source $SERVER_DIR/.env; set +a; curl -s -X POST http://127.0.0.1:8080/api/reflect -H "Content-Type: application/json" -H "X-Mossglen-Token: \$MOSSGLEN_API_TOKEN" -d "{\"anchor\":\"Morning Coffee\"}"' >/dev/null 2>&1
0 14 * * * bash -c 'set -a; source $SERVER_DIR/.env; set +a; curl -s -X POST http://127.0.0.1:8080/api/reflect -H "Content-Type: application/json" -H "X-Mossglen-Token: \$MOSSGLEN_API_TOKEN" -d "{\"anchor\":\"Afternoon Check-In\"}"' >/dev/null 2>&1
0 20 * * * bash -c 'set -a; source $SERVER_DIR/.env; set +a; curl -s -X POST http://127.0.0.1:8080/api/reflect -H "Content-Type: application/json" -H "X-Mossglen-Token: \$MOSSGLEN_API_TOKEN" -d "{\"anchor\":\"Evening Fireside\",\"ask_proposals\":true}"' >/dev/null 2>&1
EOF
)
(crontab -l 2>/dev/null | grep -v "127.0.0.1:8080/api/reflect" | grep -v "Mossglen scheduled" || true; echo "$CRON_LINES") | crontab -

echo "[4/4] Checking service status..."
sudo systemctl status mossglen.service --no-pager -l || true
echo ""
echo "Done! Dashboard & API running on port 8080."
echo "Make sure GCP firewall allows TCP:8080 (or put behind Caddy/Nginx HTTPS)."
