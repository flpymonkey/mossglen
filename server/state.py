"""Persistent local state & 10-memory window store for Mossglen Gemini micro-agents."""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any

DATA_DIR = Path(__file__).parent / "data"
STATE_FILE = DATA_DIR / "village_memory.json"

VILLAGER_PERSONALITIES: list[dict[str, Any]] = [
    {
        "id": 0,
        "name": "BRAM",
        "role": "Moss-Mason",
        "traits": "Patient, perfectionist, early riser, measures stones twice, grumbles fondly at Pip's creative tilt.",
        "friend": "T-04",
        "tiff": "PIP",
        "passions": "Moss-Stone Creek Bridge, Rain-Catcher Millwheel",
    },
    {
        "id": 1,
        "name": "PIP",
        "role": "Glass-Tinkerer",
        "traits": "Inventive, restless dreamer, bursts of genius interrupted by cloud-sketching and lens-polishing.",
        "friend": "FERN",
        "tiff": "BRAM",
        "passions": "Glass Seed-Dome, Star-Glass Observatory",
    },
    {
        "id": 2,
        "name": "FERN",
        "role": "Quiet Botanist",
        "traits": "Gentle, observant night-owl, loves rainstorms, speaks softly about moss, sprouts, and creek frogs.",
        "friend": "KAI",
        "tiff": None,
        "passions": "Bamboo Vine Aqueduct, Skyline Moss Pergola",
    },
    {
        "id": 3,
        "name": "T-04",
        "role": "Patchwork Tea-Bot",
        "traits": "Devoted, polite, steam-powered kettle-bot who brews warm moss-mint tea; rivets squeak in rain.",
        "friend": "BRAM",
        "tiff": "Raindrops",
        "passions": "Solar Kettle Pavilion",
    },
    {
        "id": 4,
        "name": "KAI",
        "role": "Chime Wanderer",
        "traits": "Whimsical, social breeze-lover, scouts copper scraps, writes poetic notes in the Outpost Chronicle.",
        "friend": "FERN",
        "tiff": "Alarms",
        "passions": "Copper Chime Spire, Dusk Lantern Line",
    },
]


def default_state() -> dict[str, Any]:
    villagers = []
    for p in VILLAGER_PERSONALITIES:
        villagers.append(
            {
                "id": p["id"],
                "name": p["name"],
                "role": p["role"],
                "activity": "resting",
                "thought": "Settling into Mossglen Hollow.",
                "memories": [
                    f"Arrived at Mossglen Hollow with the crew as the {p['role']}."
                ],
                "relationships": {
                    other["name"]: (2 if other["name"] == p["friend"] else (-1 if other["name"] == p["tiff"] else 0))
                    for other in VILLAGER_PERSONALITIES
                    if other["name"] != p["name"]
                },
            }
        )
    return {
        "anchor_count": 0,
        "last_anchor": "Boot",
        "weather": "CLEAR",
        "season": "SPRING",
        "active_build": "Moss-Stone Bridge",
        "patron_note": "",
        "villagers": villagers,
        "proposals": [],
        "custom_buildings": [],
        "chronicle": ["Arrived at Mossglen Hollow. Kettle is on!"],
    }


def load_state() -> dict[str, Any]:
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    if not STATE_FILE.exists():
        st = default_state()
        save_state(st)
        return st
    return json.loads(STATE_FILE.read_text(encoding="utf-8"))


def save_state(state: dict[str, Any]) -> None:
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    STATE_FILE.write_text(json.dumps(state, indent=2), encoding="utf-8")
