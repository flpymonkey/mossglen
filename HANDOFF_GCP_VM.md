# Mossglen — Handoff Context for `gcp-dev` Antigravity Session

## Goal
Deploy and verify the **Mossglen 5-Villager Gemini Agent Server** (`server/`) on this GCP VM (`gcp-dev`, `us-central1-a`, external IP `136.64.249.209`) so the physical **CrowPanel 4.2" ESP32-S3** e-paper desk device can sync with it over Wi-Fi (**Tier 2: `WIFI-CLOUD`**).

---

## Project Summary & Current State
- **GitHub Repo (Private):** `https://github.com/flpymonkey/mossglen` (branch `main`)
- **Master Design Plan:** https://docs.google.com/document/d/1vHJ4Q_TXtymQPpEiWjkOZf66-XSiYxmhuvmnFTa-bXI/edit
- **Hardware Status (Already Verified on Local Mac):**
  - Elecrow CrowPanel 4.2" ESP32-S3 (8 MB Flash, 8 MB PSRAM, `GxEPD2_420_SE0420NQ04` UC8276C driver).
  - Running Phase 2 firmware with 1-bit Bayer-dithered diorama, 5 villagers (**Bram, Pip, Fern, T-04, Kai**), 9 multi-stage landmarks, live 8-second walking/hauling animation, LittleFS persistence, and **3-tier auto-detect sync**:
    1. `USB-PI` (1.5s USB serial `[SYNC_REQ]` handshake)
    2. `WIFI-PI` → `WIFI-CLOUD` (6s Wi-Fi timeout, fetches `GET <url>/api/sync`, saves to LittleFS, powers Wi-Fi OFF)
    3. `OFFLINE` (graceful fallback to on-device simulation + LittleFS)
- **Deferred TODO:** Testing a local Raspberry Pi + Ollama (`LLM_PROVIDER=ollama`) setup is deferred for later; right now we are focusing on the **Wi-Fi → GCP VM (`gcp-dev`)** tier.

---

## What's Already in `server/`
- `server/app.py` — FastAPI server (`0.0.0.0:8080`) with:
  - `GET /` — Web dashboard showing all 5 villagers, memories, relationships, AI-invented proposals, and a manual "Wake All 5 Agents" / Patron Note form.
  - `GET /api/sync` — Compact JSON bundle fetched by the CrowPanel ESP32-S3.
  - `POST /api/reflect` — Wakes all 5 villagers in parallel via `gemini-2.5-flash-lite` (strict Pydantic JSON output: `activity`, `speech_bubble`, `new_memory`, `chronicle_entry`, `relationship_target`/`delta`, optional `proposal`).
- `server/agents.py` — Supports `LLM_PROVIDER=gemini` (default) or `ollama`.
- `server/state.py` — Persists rolling 10-memory windows, relationships, proposals, and Chronicle to `server/data/village_memory.json`.
- `server/deploy/mossglen.service` — `systemd` unit file.
- `server/deploy/install_gcp_vm.sh` — One-command installer (`.venv`, `mossglen.service`, and 3×/day cron reflections at `08:00`, `14:00`, `20:00`).

---

## Steps for This `gcp-dev` Session
1. Clone (or pull) the repo on `gcp-dev`:
   ```bash
   git clone git@github.com:flpymonkey/mossglen.git ~/mossglen
   cd ~/mossglen
   ```
2. Create `server/.env` from `server/.env.example` and configure `GEMINI_API_KEY` (with `LLM_PROVIDER=gemini` and `GEMINI_MODEL=gemini-2.5-flash-lite`).
3. Run the deployment script:
   ```bash
   bash server/deploy/install_gcp_vm.sh
   ```
4. Ensure GCP firewall allows inbound TCP `8080` (or put behind Caddy/Nginx HTTPS) and verify:
   - `curl -s http://127.0.0.1:8080/api/sync`
   - `curl -s -X POST http://127.0.0.1:8080/api/reflect -H "Content-Type: application/json" -d '{"anchor":"Initial GCP Test","ask_proposals":true}'`
   - `curl -s http://136.64.249.209:8080/api/sync`
5. Once live, the local CrowPanel connects via USB serial config (no reflash needed):
   ```bash
   config wifi <SSID> <PASSWORD>
   config cloud http://136.64.249.209:8080
   sync
   ```
