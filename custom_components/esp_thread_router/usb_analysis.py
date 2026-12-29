# SPDX-License-Identifier: MPL-2.0
"""Turns the answers of the OpenThread Border Router app into our values and pages.

USB mode: the board is only the radio, the app runs the Thread network. The results
have the same shapes as the Wi-Fi router's local API (docs/api.yaml), so that the
web pages work for both. Plain calculations without Home Assistant.
"""

from __future__ import annotations

from collections import deque
from dataclasses import dataclass, field
from typing import Any

# As in the Wi-Fi firmware (diag_logic.h): below this, failures cannot be judged.
MIN_ATTEMPTS = 50
WINDOW_S = 300
HISTORY_HOURS = 24
# Percent, over the window.
FAILED_POOR = 10
FAILED_FAIR = 2
BUSY_FAIR = 10


def number(value: Any) -> int:
    """A counter, or 0 if the app sent something else."""
    return value if isinstance(value, int) and not isinstance(value, bool) and value >= 0 else 0


def rloc(value: Any) -> int:
    """The app writes short addresses as "0x4400"."""
    try:
        return int(value, 16) if isinstance(value, str) else number(value)
    except ValueError:
        return 0


def newest_by_address(answer: dict[str, Any]) -> dict[str, dict[str, Any]]:
    """The latest report of each device in the diagnostics collection."""
    newest: dict[str, dict[str, Any]] = {}
    for item in answer.get("data") or []:
        report = item.get("attributes") or {}
        address = report.get("extAddress")
        if not address:
            continue
        if address not in newest or str(report.get("created")) >= str(newest[address].get("created")):
            newest[address] = report
    return newest


def names(devices: dict[str, Any]) -> dict[str, str]:
    """Names devices registered, where the app knows them."""
    found = {}
    for item in devices.get("data") or []:
        attributes = item.get("attributes") or {}
        if attributes.get("extAddress") and attributes.get("hostname"):
            found[attributes["extAddress"]] = attributes["hostname"]
    return found


@dataclass
class Counters:
    """Totals of the radio since the app started."""

    sent: int = 0
    received: int = 0
    busy: int = 0
    damaged: int = 0
    routed_in: int = 0
    routed_out: int = 0


def counters(report: dict[str, Any]) -> Counters:
    """From the border router's own report."""
    mac = report.get("macCounters") or {}
    border = report.get("brCounters") or {}

    def total(source: dict[str, Any], kind: str) -> int:
        return number(source.get(f"if{kind}UcastPkts")) + number(source.get(f"if{kind}BroadcastPkts"))

    return Counters(
        sent=total(mac, "Out"),
        received=total(mac, "In"),
        busy=number(mac.get("ifOutErrors")),  # the channel was taken
        damaged=number(mac.get("ifInErrors")),
        routed_in=total(border, "In"),
        routed_out=total(border, "Out"),
    )


class Window:
    """Changes of the counters over the last few minutes.

    A counter that jumps back means that the app or the radio restarted: the
    measurement starts again instead of showing a false peak.
    """

    def __init__(self) -> None:
        self.samples: deque[tuple[float, Counters]] = deque()

    def add(self, now: float, current: Counters) -> bool:
        """Returns False if the counters were reset."""
        fields = vars(current)
        kept = True
        if self.samples:
            last = vars(self.samples[-1][1])
            if any(fields[key] < last[key] for key in fields):
                self.samples.clear()
                kept = False
        self.samples.append((now, current))
        while len(self.samples) > 2 and now - self.samples[1][0] >= WINDOW_S:
            self.samples.popleft()
        return kept

    def delta(self) -> Counters:
        if len(self.samples) < 2:
            return Counters()
        first, last = vars(self.samples[0][1]), vars(self.samples[-1][1])
        return Counters(**{key: last[key] - first[key] for key in last})


def percent(part: int, whole: int) -> float:
    return round(min(100.0, part * 100 / whole), 1) if whole > 0 else 0.0


def links(report: dict[str, Any]) -> list[tuple[str, dict[str, Any]]]:
    """The devices the border router talks to directly: routers and its children."""
    return [("router", entry) for entry in report.get("routerNeighbors") or []] + [
        ("child", entry) for entry in report.get("children") or []
    ]


def failed_share(report: dict[str, Any]) -> float | None:
    """The average message error rate of the direct devices, if any of them supports it."""
    rates = [
        entry["messageErrorRate"] * 100
        for _, entry in links(report)
        if entry.get("supportsErrorRate") and isinstance(entry.get("messageErrorRate"), (int, float))
    ]
    return round(min(100.0, sum(rates) / len(rates)), 1) if rates else None


def link_quality(margin: Any) -> int:
    """Thread's own grades of the link margin in dB."""
    margin = margin if isinstance(margin, (int, float)) else 0
    return 3 if margin > 20 else 2 if margin > 10 else 1 if margin > 2 else 0


def neighbors(report: dict[str, Any], known: dict[str, str]) -> list[dict[str, Any]]:
    """In the shape of the Wi-Fi router's /devices."""

    def share(entry: dict[str, Any], key: str) -> float | None:
        value = entry.get(key)
        if not entry.get("supportsErrorRate") or not isinstance(value, (int, float)):
            return None
        return round(value * 100, 1)

    result = []
    for role, entry in links(report):
        address = entry.get("extAddress", "")
        result.append({
            "address": address,
            "rloc16": rloc(entry.get("rloc16")),
            "name": known.get(address, ""),
            "role": role,
            "mains_powered": role == "router" or bool(entry.get("rxOnWhenIdle")),
            "rssi": entry.get("averageRssi"),
            "rssi_last": entry.get("lastRssi"),
            "link_quality": link_quality(entry.get("linkMargin")),
            "age_s": entry.get("age"),
            "frame_error": share(entry, "frameErrorRate"),
            "message_error": share(entry, "messageErrorRate"),
        })
    return result


def topology(reports: dict[str, dict[str, Any]], node: dict[str, Any], known: dict[str, str]) -> list[dict[str, Any]]:
    """Routers, their links and children, in the shape of the Wi-Fi router's /topology."""
    own = node.get("extAddress")
    leader = (node.get("leaderData") or {}).get("leaderRouterId")
    routers = []
    for address, report in reports.items():
        short = rloc(report.get("rloc16"))
        if short & 0x3FF:
            continue  # a child, not a router
        router_id = short >> 10
        children = [
            {
                "rloc16": short | number(child.get("childId")),
                "link_quality": number(child.get("linkQuality")),
                "mains_powered": bool((child.get("mode") or {}).get("rxOnWhenIdle")),
            }
            for child in report.get("childTable") or []
        ]
        route = (report.get("route") or {}).get("routeData") or []
        routers.append({
            "address": address,
            "rloc16": short,
            "router_id": router_id,
            "name": known.get(address, ""),
            "self": address == own,
            "leader": router_id == leader,
            "border_router": address == own,
            "links": [
                {"router_id": number(entry.get("routeId")),
                 "quality": min(number(entry.get("linkQualityIn")), number(entry.get("linkQualityOut")))}
                for entry in route
                if number(entry.get("routeId")) != router_id and number(entry.get("linkQualityIn"))
            ],
            "children": children,
        })
    return sorted(routers, key=lambda router: (not router["self"], router["rloc16"]))


def health(role: str, failed: float | None, busy: float, attempts: int) -> tuple[str, str]:
    """The same three grades and wording style as the Wi-Fi firmware."""
    enough = attempts >= MIN_ATTEMPTS
    if role in ("disabled", ""):
        return "Poor", "Thread is switched off."
    if role == "detached":
        return "Poor", "Still joining the Thread network."
    if enough and failed is not None and failed > FAILED_POOR:
        return "Poor", "Many messages to devices are failing."
    if enough and failed is not None and failed > FAILED_FAIR:
        return "Fair", "Some messages to devices are failing."
    if enough and busy > BUSY_FAIR:
        return "Fair", "The Thread channel is often busy. Another channel may be better."
    if not enough:
        return "Good", "No problems seen. Little Thread traffic so far, so failures cannot be judged."
    return "Good", "No problems seen."


@dataclass
class Hour:
    start: int  # hours since 1970
    attempts: int = 0
    failed_sum: float = 0.0
    failed_samples: int = 0
    busy: int = 0


@dataclass
class History:
    """Hourly values of the last day."""

    hours: list[Hour] = field(default_factory=list)

    def add(self, now: float, attempts: int, failed: float | None, busy: int) -> bool:
        """Returns True when a new hour began, which is when it is worth storing."""
        start = int(now // 3600)
        new_hour = not self.hours or self.hours[-1].start != start
        if new_hour:
            self.hours.append(Hour(start))
            self.hours = [hour for hour in self.hours if hour.start > start - HISTORY_HOURS]
        current = self.hours[-1]
        current.attempts += attempts
        current.busy += busy
        if failed is not None:
            current.failed_sum += failed
            current.failed_samples += 1
        return new_hour

    def export(self, now: float) -> dict[str, Any]:
        """In the shape of the Wi-Fi router's /history, oldest first. Hours without data are empty."""
        last = int(now // 3600)
        have = {hour.start: hour for hour in self.hours if hour.start > last - HISTORY_HOURS}
        rows = []
        for start in range(min(have, default=last + 1), last + 1):
            hour = have.get(start)
            if hour is None or not hour.failed_samples:
                rows.append({"attempts": hour.attempts if hour else 0, "lost": None, "busy": None})
            else:
                rows.append({"attempts": hour.attempts, "lost": round(hour.failed_sum / hour.failed_samples, 2),
                             "busy": percent(hour.busy, hour.attempts + hour.busy)})
        return {"interval_s": 3600, "hours": rows}

    def to_dict(self) -> dict[str, Any]:
        return {"hours": [vars(hour) for hour in self.hours]}

    @classmethod
    def from_dict(cls, data: Any) -> History:
        try:
            return cls([Hour(**hour) for hour in data["hours"]][-HISTORY_HOURS:])
        except (KeyError, TypeError):
            return cls()
