"""Free Open-Meteo real local weather fetcher (no API key required) for Mossglen."""

from __future__ import annotations

import os
import time
from typing import Any

import httpx

_CACHE: dict[str, Any] = {"ts": 0.0, "data": None}
CACHE_TTL_SEC = 1800  # 30 minutes


def _wmo_to_mossglen(weather_code: int, wind_mph: float) -> str:
    # WMO weather codes: >=51 covers drizzle, rain, freezing rain, snow, showers, thunderstorms
    if weather_code >= 51:
        return "RAIN"
    if wind_mph >= 14.0:
        return "BREEZY"
    if weather_code in (2, 3, 45, 48):
        return "CLOUDY"
    return "CLEAR"


def fetch_local_weather(force: bool = False) -> dict[str, Any]:
    now = time.time()
    if not force and _CACHE["data"] and (now - _CACHE["ts"]) < CACHE_TTL_SEC:
        return _CACHE["data"]

    city = os.environ.get("MOSSGLEN_CITY", "Chicago, IL")
    lat = float(os.environ.get("MOSSGLEN_LAT", "41.8781"))
    lon = float(os.environ.get("MOSSGLEN_LON", "-87.6298"))

    url = (
        "https://api.open-meteo.com/v1/forecast"
        f"?latitude={lat}&longitude={lon}"
        "&current=weather_code,wind_speed_10m,temperature_2m"
        "&temperature_unit=fahrenheit&wind_speed_unit=mph"
    )
    try:
        with httpx.Client(timeout=6.0) as client:
            resp = client.get(url)
            resp.raise_for_status()
            cur = resp.json().get("current", {})
            code = int(cur.get("weather_code", 0))
            wind = float(cur.get("wind_speed_10m", 0.0))
            temp_f = float(cur.get("temperature_2m", 65.0))
            data = {
                "city": city,
                "weather": _wmo_to_mossglen(code, wind),
                "temp_f": round(temp_f),
                "wind_mph": round(wind),
                "wmo_code": code,
                "live": True,
            }
            _CACHE["ts"] = now
            _CACHE["data"] = data
            return data
    except Exception:
        return _CACHE["data"] or {
            "city": city,
            "weather": "CLEAR",
            "temp_f": None,
            "wind_mph": None,
            "wmo_code": 0,
            "live": False,
        }
