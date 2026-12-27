"""Per-character micro-agents for Mossglen (supports Gemini Flash-Lite AND local Ollama on Raspberry Pi)."""

from __future__ import annotations

import asyncio
import os
from typing import Literal, Optional

import httpx
from google import genai
from google.genai import types
from pydantic import BaseModel, Field

from state import VILLAGER_PERSONALITIES, load_state, save_state
from weather import fetch_local_weather


class BuildingProposal(BaseModel):
    name: str = Field(..., description="Short cozy solarpunk building name (max 24 chars)")
    pitch: str = Field(..., description="One-sentence pitch in the villager's voice (max 52 chars)")
    buff: str = Field(..., description="Cozy village perk (max 32 chars)")
    buff_type: Literal["mood_boost", "build_speed", "rain_shield", "energy_rest", "night_work"] = Field(
        "mood_boost",
        description="Mechanical village stat bonus category for this building",
    )


class VillagerDecision(BaseModel):
    activity: Literal["building", "resting", "tea", "sleeping"]
    speech_bubble: str = Field(..., description="In-character thought/speech for 400x300 e-paper (max 50 chars)")
    new_memory: str = Field(..., description="One concise memory to remember next time (max 80 chars)")
    chronicle_entry: Optional[str] = Field(
        None,
        description="Optional notable village event for the Outpost Chronicle (max 56 chars), or null",
    )
    relationship_target: Optional[Literal["BRAM", "PIP", "FERN", "T-04", "KAI"]] = Field(
        None,
        description="Another villager interacted with, or null",
    )
    relationship_delta: int = Field(0, ge=-2, le=2, description="Relationship change (-2 to +2)")
    proposal: Optional[BuildingProposal] = Field(
        None,
        description="Optional original building idea inspired by recent weather/events, or null",
    )


def _build_prompt(
    personality: dict,
    villager_state: dict,
    world: dict,
    anchor: str,
    ask_proposal: bool,
) -> str:
    memories_txt = "\n".join(f"- {m}" for m in villager_state["memories"][-10:])
    chronicle_txt = "\n".join(f"- {c}" for c in world["chronicle"][-6:])
    rels_txt = ", ".join(f"{k}:{v:+d}" for k, v in villager_state["relationships"].items())
    patron_line = (
        f"The Gentle Patron left a note: \"{world['patron_note']}\""
        if world.get("patron_note")
        else "No new Patron note right now."
    )
    proposal_instruction = (
        "You MUST include an original, cozy solarpunk `proposal` inspired by recent weather or memories."
        if ask_proposal
        else "Set `proposal` to null unless you have a sudden spark of inspiration."
    )

    return f"""You are {personality['name']}, the {personality['role']} of Mossglen (a cozy 1-bit solarpunk e-paper desk village).
Personality: {personality['traits']}
Passions: {personality['passions']}
Current relationships: {rels_txt}

Your last memories:
{memories_txt}

Current village moment:
- Time anchor: {anchor}
- Season: {world['season']} | Weather: {world['weather']}
- Active build: {world['active_build']}
- {patron_line}

Recent Outpost Chronicle:
{chronicle_txt}

Decide what you are doing right now in character. Keep `speech_bubble` punchy and <= 50 characters (plain ASCII, no emoji, so it renders crisply on a 1-bit e-paper bitmap font). {proposal_instruction}
"""


async def _run_one_gemini(
    client: genai.Client,
    model: str,
    personality: dict,
    villager_state: dict,
    world: dict,
    anchor: str,
    ask_proposal: bool,
) -> tuple[int, VillagerDecision]:
    prompt = _build_prompt(personality, villager_state, world, anchor, ask_proposal)

    def _call() -> VillagerDecision:
        resp = client.models.generate_content(
            model=model,
            contents=prompt,
            config=types.GenerateContentConfig(
                response_mime_type="application/json",
                response_schema=VillagerDecision,
                temperature=0.85,
            ),
        )
        return VillagerDecision.model_validate_json(resp.text)

    decision = await asyncio.to_thread(_call)
    return personality["id"], decision


async def _run_one_ollama(
    http: httpx.AsyncClient,
    ollama_url: str,
    model: str,
    personality: dict,
    villager_state: dict,
    world: dict,
    anchor: str,
    ask_proposal: bool,
) -> tuple[int, VillagerDecision]:
    prompt = _build_prompt(personality, villager_state, world, anchor, ask_proposal)
    resp = await http.post(
        f"{ollama_url.rstrip('/')}/api/chat",
        json={
            "model": model,
            "stream": False,
            "format": VillagerDecision.model_json_schema(),
            "options": {"temperature": 0.8},
            "messages": [
                {
                    "role": "system",
                    "content": "Respond ONLY with valid JSON matching the requested schema.",
                },
                {"role": "user", "content": prompt},
            ],
        },
        timeout=120.0,
    )
    resp.raise_for_status()
    content = resp.json()["message"]["content"]
    return personality["id"], VillagerDecision.model_validate_json(content)


async def run_reflection_tick(
    anchor: str = "Afternoon Check-In",
    weather: Optional[str] = None,
    patron_note: Optional[str] = None,
    ask_proposals: bool = False,
) -> dict:
    provider = os.environ.get("LLM_PROVIDER", "gemini").strip().lower()
    state = load_state()
    if weather:
        state["weather"] = weather.upper()
    else:
        live_w = fetch_local_weather()
        state["weather"] = live_w["weather"]
    if patron_note is not None:
        state["patron_note"] = patron_note.strip()

    results: list[tuple[int, VillagerDecision]] = []
    model_used = ""

    if provider == "ollama":
        ollama_url = os.environ.get("OLLAMA_URL", "http://127.0.0.1:11434")
        model_used = os.environ.get("OLLAMA_MODEL", "gemma3:4b")
        # Run sequentially so a Raspberry Pi stays cool & within RAM limits
        async with httpx.AsyncClient() as http:
            for i in range(len(VILLAGER_PERSONALITIES)):
                res = await _run_one_ollama(
                    http=http,
                    ollama_url=ollama_url,
                    model=model_used,
                    personality=VILLAGER_PERSONALITIES[i],
                    villager_state=state["villagers"][i],
                    world=state,
                    anchor=anchor,
                    ask_proposal=ask_proposals and (i in (0, 1)),
                )
                results.append(res)
    else:
        api_key = os.environ.get("GEMINI_API_KEY") or os.environ.get("GOOGLE_API_KEY")
        if not api_key:
            raise RuntimeError(
                "GEMINI_API_KEY is not set. Add it to server/.env or set LLM_PROVIDER=ollama."
            )
        model_used = os.environ.get("GEMINI_MODEL", "gemini-3.5-flash-lite")
        client = genai.Client(api_key=api_key)
        tasks = [
            _run_one_gemini(
                client=client,
                model=model_used,
                personality=VILLAGER_PERSONALITIES[i],
                villager_state=state["villagers"][i],
                world=state,
                anchor=anchor,
                ask_proposal=ask_proposals and (i in (0, 1)),
            )
            for i in range(len(VILLAGER_PERSONALITIES))
        ]
        results = list(await asyncio.gather(*tasks))

    state["anchor_count"] += 1
    state["last_anchor"] = anchor

    new_chronicles: list[str] = []
    for vid, dec in results:
        v = state["villagers"][vid]
        v["activity"] = dec.activity
        v["thought"] = dec.speech_bubble[:52]
        v["memories"].append(dec.new_memory[:90])
        v["memories"] = v["memories"][-10:]

        if dec.relationship_target and dec.relationship_target in v["relationships"]:
            v["relationships"][dec.relationship_target] = max(
                -5, min(10, v["relationships"][dec.relationship_target] + dec.relationship_delta)
            )

        if dec.chronicle_entry:
            entry = f"{v['name']}: {dec.chronicle_entry}"[:62]
            state["chronicle"].append(entry)
            new_chronicles.append(entry)

        if dec.proposal:
            state["proposals"].append(
                {
                    "by": v["name"],
                    "name": dec.proposal.name[:24],
                    "pitch": dec.proposal.pitch[:52],
                    "buff": dec.proposal.buff[:32],
                    "buff_type": dec.proposal.buff_type,
                }
            )
            state["proposals"] = state["proposals"][-6:]

    state["chronicle"] = state["chronicle"][-24:]
    if patron_note is not None:
        state["patron_note"] = ""

    save_state(state)
    return {
        "provider": provider,
        "anchor": anchor,
        "model": model_used,
        "new_chronicles": new_chronicles,
        "state": state,
    }
