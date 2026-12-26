"""Review-only setting/navigation catalog. No application settings are written."""
from pathlib import Path
import json

PAGES = {}


def page(key, title, parent="aprs", note=""):
    PAGES[key] = {"id": key, "title": title, "parent": parent, "note": note, "items": []}
    return PAGES[key]["items"]


def field(items, key, label, value="", kind="text", options=None, locked=False):
    items.append(dict(key=key, label=label, value=value, kind=kind, options=options or [], locked=locked))


def link(items, label, target, value=">"):
    items.append(dict(label=label, target=target, value=value, kind="link"))


a = page("settings", "Settings", "home")
field(a, "existing.user_name", "User Name", "Cardputer Zero", "info")
field(a, "existing.short_name", "Short Name", "CZ", "info")
field(a, "existing.protocol", "Protocol", "Meshtastic", "info")
field(a, "existing.message_alerts", "Message Alerts", "ON", "info")

a = page("categories", "Settings categories", "settings")
for name in ["Profile", "Mesh", "Radio", "Wi-Fi", "Reticulum", "Location", "Device", "Maintenance"]:
    field(a, "existing." + name, name, "Existing", "info")
link(a, "APRS", "aprs")

a = page("aprs", "Settings / APRS", "settings")
for label, target in [("General & identity", "identity"), ("Radio connection", "radio"),
                      ("Position", "position"), ("Beacon", "beacon"), ("Messages", "messages"),
                      ("Display & map", "display"), ("Notifications", "alerts"), ("APRS-IS (reserved)", "internet")]:
    link(a, label, target)

a = page("identity", "APRS / General")
field(a, "enabled", "APRS", "OFF", "toggle")
field(a, "local_station.callsign", "Callsign", "", "callsign")
field(a, "local_station.ssid", "SSID", "0", "number")
field(a, "radio_tx_permitted", "RF transmit", "OFF", "tx")
field(a, "selected_symbol", "Active symbol", "0", "choice", ["0", "1", "2", "3"])
link(a, "Symbol presets", "symbols")
a = page("symbols", "APRS / Symbols", "identity")
for i, value in enumerate(["/[", "/b", "/>", "YY"]):
    field(a, f"symbols[{i}]", ["Person", "Bicycle", "Car", "Yaesu radio"][i], value, "symbol")

a = page("radio", "APRS / Radio")
field(a, "radio.enabled", "Radio adapter", "OFF", "toggle")
field(a, "radio.peer.adapter_id", "Adapter", "UV-K10 Pro", "info")
field(a, "radio.peer", "Selected device", "None", "device")
field(a, "radio.reconnect_selected_peer", "Auto reconnect", "OFF", "toggle")
field(a, "radio.connect", "Connect / disconnect", "Disconnected", "connect")
field(a, "radio.diagnostics", "Diagnostics", ">", "diagnostics")
field(a, "radio.clock_policy", "Clock sync on connect", "Requires UTC", "info")

a = page("position", "APRS / Position")
field(a, "position.source", "Position source", "None", "choice", ["None", "Local GNSS", "Manual", "Saved"])
field(a, "position.maximum_fix_age_ms", "Max fix age (ms)", "30000", "number")
link(a, "Manual position", "manual")
field(a, "position.saved_slot", "Saved slot", "0", "choice", [str(i) for i in range(10)])
link(a, "Saved positions", "saved")
for key, title, parent in [("manual", "Manual position", "position")] + [(f"saved-{i}", f"Saved position {i + 1}", "saved") for i in range(10)]:
    a = page(key, title, parent)
    prefix = "position.manual" if key == "manual" else f"position.saved[{int(key.split('-')[1])}].location"
    if key != "manual":
        field(a, prefix.removesuffix(".location") + ".name", "Name", "", "name")
    field(a, prefix + ".configured", "Position configured", "OFF", "toggle")
    field(a, prefix + ".latitude", "Latitude (deg)", "0", "latitude")
    field(a, prefix + ".longitude", "Longitude (deg)", "0", "longitude")
    field(a, prefix + ".has_altitude", "Include altitude", "OFF", "toggle")
    field(a, prefix + ".altitude_meters", "Altitude (m)", "0", "number")
a = page("saved", "APRS / Saved positions", "position")
for i in range(10):
    link(a, f"Slot {i + 1}", f"saved-{i}", "Not configured >")

a = page("beacon", "APRS / Beacon")
field(a, "beacon.automatic_enabled", "Automatic beacon", "OFF", "auto")
field(a, "beacon.mode", "Mode", "Manual", "choice", ["Manual", "Timed", "Smart"])
field(a, "beacon.route", "Route", "Radio", "choice", ["Radio", "Internet", "Auto"])
field(a, "beacon.interval_ms", "Timed interval (ms)", "600000", "number")
field(a, "beacon.minimum_gap_ms", "Minimum gap (ms)", "30000", "number")
link(a, "RF path", "beacon-path")
link(a, "Smart beacon", "smart")
link(a, "Status texts", "statuses")
field(a, "beacon.status_slot", "Active status", "0", "choice", [str(i) for i in range(5)])
field(a, "beacon.status_every", "Status every N", "1", "number")
field(a, "beacon.ambiguity", "Position ambiguity", "0", "choice", [str(i) for i in range(5)])
field(a, "beacon.include_motion", "Include motion", "ON", "toggle")
field(a, "beacon.include_altitude", "Include altitude", "ON", "toggle")
field(a, "beacon.advertise_messaging", "Messaging capable", "ON", "toggle")
a = page("statuses", "APRS / Status texts", "beacon")
for i in range(5):
    field(a, f"beacon.status[{i}]", f"Status {i + 1} (60 B)", "", "status")
a = page("smart", "APRS / Smart beacon", "beacon")
field(a, "beacon.smart_profile", "Active profile", "0", "choice", ["0", "1", "2"])
for i, label in enumerate(["Vehicle", "Cycling", "Walking"]):
    link(a, f"Profile {i + 1} / {label}", f"smart-{i}")
for i, defaults in enumerate([[1, 30, 1, 30, 30, 1800000, 60000, 30000], [.5, 8, .5, 30, 15, 1800000, 120000, 60000], [.2, 3, .2, 40, 5, 1800000, 180000, 120000]]):
    a = page(f"smart-{i}", f"Smart profile {i + 1}", "smart")
    for key, label, value in zip(["slow_knots", "fast_knots", "turn_minimum_knots", "turn_angle_degrees", "turn_slope", "slow_interval_ms", "fast_interval_ms", "turn_minimum_gap_ms"], ["Slow speed (kn)", "Fast speed (kn)", "Min turn speed (kn)", "Turn angle (deg)", "Turn slope", "Slow interval (ms)", "Fast interval (ms)", "Min turn gap (ms)"], defaults):
        field(a, f"beacon.smart_profiles[{i}].{key}", label, str(value), "number")

a = page("messages", "APRS / Messages")
field(a, "messages.default_route", "Default route", "Radio", "choice", ["Radio", "Internet", "Auto"])
link(a, "RF path", "message-path")
field(a, "messages.request_ack", "Request ACK", "ON", "toggle")
field(a, "messages.maximum_attempts", "Maximum attempts", "6", "attempts")
link(a, "Group addressees", "groups")
link(a, "Bulletin subscriptions", "bulletins")
for key, prefix, parent in [("beacon-path", "beacon.path", "beacon"), ("message-path", "messages.path", "messages")]:
    a = page(key, "Beacon path" if parent == "beacon" else "Message path", parent)
    field(a, prefix + ".count", "Path entries", "0", "choice", [str(i) for i in range(9)])
    for i in range(8):
        field(a, f"{prefix}.via[{i}]", f"Hop {i + 1} call-SSID", "", "station")
for key, prefix, count_key, size, defaults, parent in [("groups", "messages.group_addressees", "messages.group_count", 5, ["ALL", "CQ", "QST", "YAESU", ""], "messages"), ("bulletins", "messages.bulletin_groups", "messages.bulletin_group_count", 8, [""] * 8, "messages")]:
    a = page(key, "Group addressees" if key == "groups" else "Bulletin subscriptions", parent)
    field(a, count_key, "Active entries", "4" if key == "groups" else "0", "choice", [str(i) for i in range(size + 1)])
    for i in range(size):
        field(a, f"{prefix}[{i}]", f"Entry {i + 1}", defaults[i], "group" if key == "groups" else "bulletin")

a = page("display", "APRS / Display & map")
for key, label in [("show_age", "Show age"), ("show_path", "Show path"), ("show_distance", "Show distance"), ("aprs_map_layer", "APRS map layer")]:
    field(a, "presentation." + key, label, "ON", "toggle")
field(a, "presentation.station_category_mask", "Station categories", "127", "mask7", ["Mic-E", "Position", "Weather", "Object", "Item", "Status", "Other"])
field(a, "presentation.destination_filter", "Destination filter", "", "group")

a = page("alerts", "APRS / Notifications")
for key, label, value in [("private_messages", "Private messages", "ON"), ("groups", "Groups", "OFF"), ("bulletins", "Bulletins", "OFF"), ("wake_screen", "Wake screen", "OFF")]:
    field(a, "notifications." + key, label, value, "toggle")
field(a, "notifications.alert_seconds", "Alert duration (s)", "0", "number")
for key, label in [("sound_mask", "Sound events"), ("report_popup_mask", "Report popups"), ("report_sound_mask", "Report sounds")]:
    field(a, "notifications." + key, label, "0", "mask7" if key != "sound_mask" else "mask3", ["Mic-E", "Position", "Weather", "Object", "Item", "Status", "Other"] if key != "sound_mask" else ["Private messages", "Groups", "Bulletins"])

a = page("internet", "APRS-IS / Reserved", note="Unsupported in the first radio-only delivery. Read-only; cannot enable or forward.")
for key, label, value in [("enabled", "APRS-IS", "OFF / unavailable"), ("host", "Server", "rotate.aprs2.net"), ("port", "Port", "14580"), ("passcode", "Passcode", "-1"), ("filter", "Server filter", ""), ("gateway_rx", "RF to Internet", "OFF / unavailable"), ("gateway_tx", "Internet to RF", "OFF / unavailable")]:
    field(a, "internet." + key, label, value, "info", locked=True)


def export(output):
    output.mkdir(parents=True, exist_ok=True)
    lines = []
    for key, data in PAGES.items():
        for start in range(0, len(data["items"]), 4):
            part = start // 4
            count = (len(data["items"]) + 3) // 4
            cells = [f"settings-{key}-{part}", data["title"], f"{part + 1}/{count}", "M: categories   Enter: edit   Esc: back"]
            for item in data["items"][start:start + 4]:
                shown = item["value"] or "Not configured"
                if item["kind"].startswith("mask"):
                    selected = sum(bool(int(item["value"]) & (1 << i)) for i in range(len(item["options"])))
                    shown = f"{selected} categories >" if selected else "None >"
                cells.extend([item["label"], shown])
            lines.append("\t".join(cells))
    (output / "settings.tsv").write_text("\n".join(lines), encoding="utf-8")
    (output / "catalog.json").write_text(json.dumps(PAGES, indent=2), encoding="utf-8")
    return PAGES


if __name__ == "__main__":
    export(Path(__file__).resolve().parents[2] / "docs/images/cardputerzero/aprs-review")
    print(f"{len(PAGES)} pages; {sum(len(p['items']) for p in PAGES.values())} rows including links")
