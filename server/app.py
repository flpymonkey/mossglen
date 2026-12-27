"""Local FastAPI server for Mossglen Gemini villager micro-agents."""

from __future__ import annotations

import base64
from datetime import datetime
import os
from pathlib import Path
import secrets
from typing import Optional
from zoneinfo import ZoneInfo

from dotenv import load_dotenv
from fastapi import Depends, FastAPI, Header, HTTPException
from fastapi.responses import HTMLResponse, Response
from pydantic import BaseModel

from agents import run_reflection_tick
from sprites import CUSTOM_SLOTS, generate_building_sprite
from state import load_state, save_state
from weather import fetch_local_weather

load_dotenv(Path(__file__).parent / ".env")

app = FastAPI(title="Mossglen Gemini Villager Agent Server")


def require_api_token(x_mossglen_token: Optional[str] = Header(default=None)) -> None:
    expected = os.environ.get("MOSSGLEN_API_TOKEN", "").strip()
    if not expected:
        return  # Local dev mode without token configured
    if not x_mossglen_token or not secrets.compare_digest(x_mossglen_token, expected):
        raise HTTPException(status_code=401, detail="Invalid or missing X-Mossglen-Token header")


class ReflectRequest(BaseModel):
    anchor: str = "Afternoon Check-In"
    weather: Optional[str] = None
    patron_note: Optional[str] = None
    ask_proposals: bool = False


@app.get("/api/sync")
def api_sync() -> dict:
    """Compact JSON bundle fetched by the CrowPanel ESP32-S3 (Wi-Fi or USB bridge)."""
    st = load_state()
    tz_name = os.environ.get("MOSSGLEN_TZ", "America/Chicago")
    now_local = datetime.now(ZoneInfo(tz_name))
    live_w = fetch_local_weather()
    return {
        "anchor_count": st["anchor_count"],
        "last_anchor": st["last_anchor"],
        "local_hour": now_local.hour,
        "local_minute": now_local.minute,
        "weather": live_w["weather"],
        "weather_city": live_w["city"],
        "temp_f": live_w["temp_f"],
        "season": st["season"],
        "villagers": [
            {
                "id": v["id"],
                "name": v["name"],
                "activity": v["activity"],
                "thought": v["thought"],
            }
            for v in st["villagers"]
        ],
        "latest_chronicle": st["chronicle"][-1] if st["chronicle"] else "",
        "proposals": st["proposals"][-2:],
        "custom_sprites": [
            {
                "slot": b["slot"],
                "name": b["name"],
                "by": b.get("by", "AI"),
                "buff": b.get("buff", "Cozy village perk"),
                "buff_type": b.get("buff_type", "mood_boost"),
                "x": b["x"],
                "y": b["y"],
                "b64": b["bitmap_b64"],
            }
            for b in st.get("custom_buildings", [])[:4]
        ],
    }


@app.post("/api/build-proposal/{proposal_idx}", dependencies=[Depends(require_api_token)])
async def api_build_proposal(proposal_idx: int) -> dict:
    """Approve an AI-invented proposal and generate its 64x64 1-bit sprite via Gemini Flash-Lite."""
    st = load_state()
    proposals = st.get("proposals", [])
    if proposal_idx < 0 or proposal_idx >= len(proposals):
        raise HTTPException(status_code=404, detail="Proposal index out of range")

    prop = proposals[proposal_idx]
    try:
        art = await generate_building_sprite(prop["name"], prop["pitch"], prop["buff"])
    except Exception as exc:
        raise HTTPException(status_code=500, detail=str(exc)) from exc

    custom = st.setdefault("custom_buildings", [])
    slot = len(custom) % len(CUSTOM_SLOTS)
    sx, sy = CUSTOM_SLOTS[slot]
    entry = {
        "slot": slot,
        "name": prop["name"],
        "by": prop["by"],
        "pitch": prop["pitch"],
        "buff": prop["buff"],
        "buff_type": prop.get("buff_type", "mood_boost"),
        "x": sx,
        "y": sy,
        "model": art["model"],
        "bitmap_b64": art["bitmap_b64"],
        "png_b64": art["png_b64"],
    }
    # Replace if slot already filled, otherwise append
    custom = [b for b in custom if b["slot"] != slot]
    custom.append(entry)
    custom.sort(key=lambda b: b["slot"])
    st["custom_buildings"] = custom

    st["chronicle"].append(f"Built AI invention: {prop['name']}!"[:62])
    st["chronicle"] = st["chronicle"][-24:]
    save_state(st)
    return {"built": entry["name"], "slot": slot, "model": art["model"], "shapes": art["shape_count"]}


@app.get("/api/sprite/{slot}.png")
def api_sprite_png(slot: int) -> Response:
    st = load_state()
    for b in st.get("custom_buildings", []):
        if b["slot"] == slot and b.get("png_b64"):
            return Response(content=base64.b64decode(b["png_b64"]), media_type="image/png")
    raise HTTPException(status_code=404, detail="Sprite not found")


@app.get("/api/state")
def api_state() -> dict:
    return load_state()


@app.post("/api/reflect", dependencies=[Depends(require_api_token)])
async def api_reflect(req: ReflectRequest) -> dict:
    try:
        return await run_reflection_tick(
            anchor=req.anchor,
            weather=req.weather,
            patron_note=req.patron_note,
            ask_proposals=req.ask_proposals,
        )
    except Exception as exc:
        raise HTTPException(status_code=500, detail=str(exc)) from exc


@app.get("/", response_class=HTMLResponse)
def dashboard() -> str:
    st = load_state()
    live_w = fetch_local_weather()
    temp_str = f"{live_w['temp_f']}°F · " if live_w.get("temp_f") is not None else ""
    has_key = bool(os.environ.get("GEMINI_API_KEY") or os.environ.get("GOOGLE_API_KEY"))
    cards = ""
    for v in st["villagers"]:
        mems = "".join(f"<li>{m}</li>" for m in v["memories"][-4:])
        rels = " · ".join(f"{k}: {val:+d}" for k, val in v["relationships"].items())
        cards += f"""
        <div class="card">
          <h3>{v['name']} <small>({v['role']} — {v['activity']})</small></h3>
          <p class="thought">"{v['thought']}"</p>
          <p class="rels">{rels}</p>
          <ul>{mems}</ul>
        </div>"""
    chron = "".join(f"<li>{c}</li>" for c in reversed(st["chronicle"][-8:]))
    props = "".join(
        f"<li><strong>{p['name']}</strong> (by {p['by']}): \"{p['pitch']}\" — <em>{p['buff']}</em> "
        f"<button onclick='buildProp({idx})'>Draw &amp; Build (Flash-Lite)</button></li>"
        for idx, p in enumerate(st["proposals"])
    ) or "<li>No AI-invented proposals yet — run a reflection with proposals enabled!</li>"
    built_html = "".join(
        f"<div class='card' style='text-align:center'>"
        f"<img src='/api/sprite/{b['slot']}.png' style='border:2px solid #111;image-rendering:pixelated' /><br>"
        f"<strong>{b['name']}</strong><br><small>by {b['by']} (slot {b['slot']})</small></div>"
        for b in st.get("custom_buildings", [])
    ) or "<p>No AI-invented buildings built yet — click <em>Draw &amp; Build</em> on any proposal below!</p>"

    return f"""<!doctype html>
<html>
<head>
  <meta charset="utf-8" />
  <title>Mossglen Local Gemini Agents</title>
  <style>
    body {{ font-family: ui-monospace, Menlo, monospace; max-width: 920px; margin: 24px auto; padding: 0 16px; background: #f6f6f2; color: #111; }}
    .bar {{ display: flex; justify-content: space-between; align-items: center; border-bottom: 2px solid #111; padding-bottom: 10px; }}
    .grid {{ display: grid; grid-template-columns: repeat(auto-fit, minmax(260px, 1fr)); gap: 12px; margin-top: 16px; }}
    .card {{ background: #fff; border: 2px solid #111; padding: 12px; }}
    .thought {{ font-weight: bold; background: #111; color: #fff; padding: 6px 8px; }}
    .rels {{ font-size: 12px; color: #444; }}
    .controls {{ margin-top: 16px; display: flex; gap: 8px; flex-wrap: wrap; }}
    input, button {{ font-family: inherit; padding: 8px 12px; border: 2px solid #111; background: #fff; cursor: pointer; }}
    button.primary {{ background: #111; color: #fff; }}
    .warn {{ background: #ffe9c7; border: 2px solid #111; padding: 10px; margin-top: 12px; }}
  </style>
</head>
<body>
  <div class="bar">
    <h2>MOSSGLEN // 5 GEMINI MICRO-AGENTS</h2>
    <div>Anchor #{st['anchor_count']} ({st['last_anchor']}) · {live_w['city']} ({temp_str}{live_w['weather']})</div>
  </div>
  {'' if has_key else '<div class="warn"><strong>GEMINI_API_KEY not set:</strong> Copy <code>server/.env.example</code> to <code>server/.env</code> and add your key, then restart uvicorn.</div>'}
  <div class="controls">
    <input id="token" type="password" placeholder="Admin Token (saved in browser)" size="24" />
    <input id="note" placeholder="Optional Patron Note (e.g. Left warm scones by the tent!)" size="42" />
    <button class="primary" onclick="reflect(false)">Wake All 5 Agents</button>
    <button onclick="reflect(true)">Wake + Invent Buildings</button>
  </div>
  <div class="grid">{cards}</div>
  <h3>AI-Built 1-Bit Landmarks (Synced to CrowPanel)</h3>
  <div class="grid">{built_html}</div>
  <h3>AI-Invented Building Proposals</h3>
  <ul>{props}</ul>
  <h3>Outpost Chronicle</h3>
  <ul>{chron}</ul>
  <script>
    const tokEl = document.getElementById('token');
    tokEl.value = localStorage.getItem('mossglen_token') || '';
    tokEl.addEventListener('change', () => localStorage.setItem('mossglen_token', tokEl.value.trim()));
    function authHeaders(extra = {{}}) {{
      const t = tokEl.value.trim();
      if (t) localStorage.setItem('mossglen_token', t);
      return t ? {{ ...extra, 'X-Mossglen-Token': t }} : extra;
    }}
    async function reflect(askProposals) {{
      const note = document.getElementById('note').value;
      const res = await fetch('/api/reflect', {{
        method: 'POST',
        headers: authHeaders({{'Content-Type': 'application/json'}}),
        body: JSON.stringify({{ anchor: 'Patron Check-In', patron_note: note || null, ask_proposals: askProposals }})
      }});
      if (!res.ok) {{ alert(await res.text()); return; }}
      location.reload();
    }}
    async function buildProp(idx) {{
      const res = await fetch('/api/build-proposal/' + idx, {{
        method: 'POST',
        headers: authHeaders()
      }});
      if (!res.ok) {{ alert(await res.text()); return; }}
      location.reload();
    }}
  </script>
</body>
</html>"""
