#!/usr/bin/env python3
"""A stand-in for Open-Meteo (forecast and place search) for reely's tests.

    python3 tests/fake_weather.py [--port N] [--code WMO] [--night]

Prints "PORT n", then a line per request.
"""
import json
import sys
from datetime import datetime, timedelta
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

PLACES = [{"id": 1, "name": "Amsterdam", "latitude": 52.374, "longitude": 4.8897, "country": "Netherlands", "admin1": "North Holland"},
          {"id": 2, "name": "Amsterdam", "latitude": 42.9387, "longitude": -74.1882, "country": "United States", "admin1": "New York"},
          {"id": 3, "name": "Istanbul", "latitude": 41.0138, "longitude": 28.9497, "country": "Türkiye", "admin1": "Istanbul"}]
CODE = int(sys.argv[sys.argv.index("--code") + 1]) if "--code" in sys.argv else 2
DAY = 0 if "--night" in sys.argv else 1


def forecast(q):
    f = q.get("temperature_unit") == "fahrenheit"
    deg = lambda c: round(c * 1.8 + 32, 1) if f else c
    start = datetime(2026, 12, 25)
    hours = [start + timedelta(hours=i) for i in range(168)]
    codes = [0, 2, 3, 61, 63, 80, 71, 95, 45]
    base = 14.4 if float(q["latitude"]) > 50 else 9.0
    return {"current_units": {"wind_speed_10m": "mp/h" if f else "km/h"},
            "current": {"time": "2026-12-25T14:15", "temperature_2m": deg(base), "apparent_temperature": deg(base - 2),
                        "weather_code": CODE, "is_day": DAY, "wind_speed_10m": 18.4, "wind_direction_10m": 225, "wind_gusts_10m": 41.6,
                        "relative_humidity_2m": 87, "dew_point_2m": 9.2, "pressure_msl": 1009.4, "uv_index": 0.6, "visibility": 24140,
                        "precipitation": 0.4 if CODE in (61, 63, 65, 80, 81, 82, 95) else 0.0},
            "minutely_15": {"time": [(start + timedelta(hours=14, minutes=15 * i)).strftime("%Y-%m-%dT%H:%M") for i in range(12)],
                            "precipitation": [0.4, 0.5, 0.3, 0.2, 0.1, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0] if CODE in (61, 63, 65, 80, 81, 82, 95)
                                             else [0.0, 0.0, 0.0, 0.0, 0.0, 0.2, 0.4, 0.3, 0.0, 0.0, 0.0, 0.0]},
            "hourly": {"time": [h.strftime("%Y-%m-%dT%H:%M") for h in hours],
                       "temperature_2m": [deg(base - abs(h.hour - 14) * 0.5) for h in hours],
                       "weather_code": [codes[i % 9] for i in range(168)], "is_day": [int(8 <= h.hour < 17) for h in hours],
                       "precipitation_probability": [(i * 7) % 90 for i in range(168)],
                       "pressure_msl": [1012 - i * 0.6 for i in range(168)]},
            "daily": {"time": [(start + timedelta(days=i)).strftime("%Y-%m-%d") for i in range(7)],
                      "weather_code": [2, 0, 61, 80, 3, 71, 95], "temperature_2m_max": [deg(base + i % 4) for i in range(7)],
                      "temperature_2m_min": [deg(base - 6 - i % 3) for i in range(7)],
                      "precipitation_probability_max": [10, 0, 75, 60, 20, 45, 90],
                      "sunrise": [(start + timedelta(days=i, hours=8, minutes=49)).strftime("%Y-%m-%dT%H:%M") for i in range(7)],
                      "sunset": [(start + timedelta(days=i, hours=16, minutes=36)).strftime("%Y-%m-%dT%H:%M") for i in range(7)],
                      "uv_index_max": [1.2, 1.4, 0.8, 0.9, 1.1, 0.7, 0.6]}}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        url = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(url.query).items()}
        print(f"REQ {url.path} {json.dumps(q, sort_keys=True, ensure_ascii=False)}", flush=True)
        if url.path == "/v1/search":
            found = [p for p in PLACES if p["name"].lower().startswith(q["name"].lower())]
            body, code = ({"results": found} if found else {}), 200
        elif url.path == "/v1/forecast" and float(q["latitude"]) != 0:
            body, code = forecast(q), 200
        elif url.path == "/v1/air-quality":
            body, code = {"current": {"time": "2026-12-25T14:00", "european_aqi": 18, "pm2_5": 7.6}}, 200
        else:
            body, code = {"error": True}, 400
        data = json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


server = ThreadingHTTPServer(("127.0.0.1", int(sys.argv[sys.argv.index("--port") + 1]) if "--port" in sys.argv else 0), Handler)
print(f"PORT {server.server_address[1]}", flush=True)
server.serve_forever()
