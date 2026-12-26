# APRS settings review coverage

Every row is available in the interactive preview and native LVGL captures.
Schema versions and derived storage counts are implementation metadata, not user settings.
Radio peer selection encapsulates address, address type and selected state.
Existing product settings are unchanged; the catalog only samples their Profile page.

| Contract field | Page | Control | Behavior |
| --- | --- | --- | --- |
| `existing.user_name` | Settings | User Name | Read-only |
| `existing.short_name` | Settings | Short Name | Read-only |
| `existing.protocol` | Settings | Protocol | Read-only |
| `existing.message_alerts` | Settings | Message Alerts | Read-only |
| `existing.Profile` | Settings categories | Profile | Read-only |
| `existing.Mesh` | Settings categories | Mesh | Read-only |
| `existing.Radio` | Settings categories | Radio | Read-only |
| `existing.Wi-Fi` | Settings categories | Wi-Fi | Read-only |
| `existing.Reticulum` | Settings categories | Reticulum | Read-only |
| `existing.Location` | Settings categories | Location | Read-only |
| `existing.Device` | Settings categories | Device | Read-only |
| `existing.Maintenance` | Settings categories | Maintenance | Read-only |
| `enabled` | APRS / General | APRS | toggle |
| `local_station.callsign` | APRS / General | Callsign | callsign |
| `local_station.ssid` | APRS / General | SSID | number |
| `radio_tx_permitted` | APRS / General | RF transmit | tx |
| `selected_symbol` | APRS / General | Active symbol | choice |
| `symbols[0]` | APRS / Symbols | Person | symbol |
| `symbols[1]` | APRS / Symbols | Bicycle | symbol |
| `symbols[2]` | APRS / Symbols | Car | symbol |
| `symbols[3]` | APRS / Symbols | Yaesu radio | symbol |
| `radio.enabled` | APRS / Radio | Radio adapter | toggle |
| `radio.peer.adapter_id` | APRS / Radio | Adapter | Read-only |
| `radio.peer` | APRS / Radio | Selected device | device |
| `radio.reconnect_selected_peer` | APRS / Radio | Auto reconnect | toggle |
| `radio.connect` | APRS / Radio | Connect / disconnect | connect |
| `radio.diagnostics` | APRS / Radio | Diagnostics | diagnostics |
| `radio.clock_policy` | APRS / Radio | Clock sync on connect | Read-only |
| `position.source` | APRS / Position | Position source | choice |
| `position.maximum_fix_age_ms` | APRS / Position | Max fix age (ms) | number |
| `position.saved_slot` | APRS / Position | Saved slot | choice |
| `position.manual.configured` | Manual position | Position configured | toggle |
| `position.manual.latitude` | Manual position | Latitude (deg) | latitude |
| `position.manual.longitude` | Manual position | Longitude (deg) | longitude |
| `position.manual.has_altitude` | Manual position | Include altitude | toggle |
| `position.manual.altitude_meters` | Manual position | Altitude (m) | number |
| `position.saved[0].name` | Saved position 1 | Name | name |
| `position.saved[0].location.configured` | Saved position 1 | Position configured | toggle |
| `position.saved[0].location.latitude` | Saved position 1 | Latitude (deg) | latitude |
| `position.saved[0].location.longitude` | Saved position 1 | Longitude (deg) | longitude |
| `position.saved[0].location.has_altitude` | Saved position 1 | Include altitude | toggle |
| `position.saved[0].location.altitude_meters` | Saved position 1 | Altitude (m) | number |
| `position.saved[1].name` | Saved position 2 | Name | name |
| `position.saved[1].location.configured` | Saved position 2 | Position configured | toggle |
| `position.saved[1].location.latitude` | Saved position 2 | Latitude (deg) | latitude |
| `position.saved[1].location.longitude` | Saved position 2 | Longitude (deg) | longitude |
| `position.saved[1].location.has_altitude` | Saved position 2 | Include altitude | toggle |
| `position.saved[1].location.altitude_meters` | Saved position 2 | Altitude (m) | number |
| `position.saved[2].name` | Saved position 3 | Name | name |
| `position.saved[2].location.configured` | Saved position 3 | Position configured | toggle |
| `position.saved[2].location.latitude` | Saved position 3 | Latitude (deg) | latitude |
| `position.saved[2].location.longitude` | Saved position 3 | Longitude (deg) | longitude |
| `position.saved[2].location.has_altitude` | Saved position 3 | Include altitude | toggle |
| `position.saved[2].location.altitude_meters` | Saved position 3 | Altitude (m) | number |
| `position.saved[3].name` | Saved position 4 | Name | name |
| `position.saved[3].location.configured` | Saved position 4 | Position configured | toggle |
| `position.saved[3].location.latitude` | Saved position 4 | Latitude (deg) | latitude |
| `position.saved[3].location.longitude` | Saved position 4 | Longitude (deg) | longitude |
| `position.saved[3].location.has_altitude` | Saved position 4 | Include altitude | toggle |
| `position.saved[3].location.altitude_meters` | Saved position 4 | Altitude (m) | number |
| `position.saved[4].name` | Saved position 5 | Name | name |
| `position.saved[4].location.configured` | Saved position 5 | Position configured | toggle |
| `position.saved[4].location.latitude` | Saved position 5 | Latitude (deg) | latitude |
| `position.saved[4].location.longitude` | Saved position 5 | Longitude (deg) | longitude |
| `position.saved[4].location.has_altitude` | Saved position 5 | Include altitude | toggle |
| `position.saved[4].location.altitude_meters` | Saved position 5 | Altitude (m) | number |
| `position.saved[5].name` | Saved position 6 | Name | name |
| `position.saved[5].location.configured` | Saved position 6 | Position configured | toggle |
| `position.saved[5].location.latitude` | Saved position 6 | Latitude (deg) | latitude |
| `position.saved[5].location.longitude` | Saved position 6 | Longitude (deg) | longitude |
| `position.saved[5].location.has_altitude` | Saved position 6 | Include altitude | toggle |
| `position.saved[5].location.altitude_meters` | Saved position 6 | Altitude (m) | number |
| `position.saved[6].name` | Saved position 7 | Name | name |
| `position.saved[6].location.configured` | Saved position 7 | Position configured | toggle |
| `position.saved[6].location.latitude` | Saved position 7 | Latitude (deg) | latitude |
| `position.saved[6].location.longitude` | Saved position 7 | Longitude (deg) | longitude |
| `position.saved[6].location.has_altitude` | Saved position 7 | Include altitude | toggle |
| `position.saved[6].location.altitude_meters` | Saved position 7 | Altitude (m) | number |
| `position.saved[7].name` | Saved position 8 | Name | name |
| `position.saved[7].location.configured` | Saved position 8 | Position configured | toggle |
| `position.saved[7].location.latitude` | Saved position 8 | Latitude (deg) | latitude |
| `position.saved[7].location.longitude` | Saved position 8 | Longitude (deg) | longitude |
| `position.saved[7].location.has_altitude` | Saved position 8 | Include altitude | toggle |
| `position.saved[7].location.altitude_meters` | Saved position 8 | Altitude (m) | number |
| `position.saved[8].name` | Saved position 9 | Name | name |
| `position.saved[8].location.configured` | Saved position 9 | Position configured | toggle |
| `position.saved[8].location.latitude` | Saved position 9 | Latitude (deg) | latitude |
| `position.saved[8].location.longitude` | Saved position 9 | Longitude (deg) | longitude |
| `position.saved[8].location.has_altitude` | Saved position 9 | Include altitude | toggle |
| `position.saved[8].location.altitude_meters` | Saved position 9 | Altitude (m) | number |
| `position.saved[9].name` | Saved position 10 | Name | name |
| `position.saved[9].location.configured` | Saved position 10 | Position configured | toggle |
| `position.saved[9].location.latitude` | Saved position 10 | Latitude (deg) | latitude |
| `position.saved[9].location.longitude` | Saved position 10 | Longitude (deg) | longitude |
| `position.saved[9].location.has_altitude` | Saved position 10 | Include altitude | toggle |
| `position.saved[9].location.altitude_meters` | Saved position 10 | Altitude (m) | number |
| `beacon.automatic_enabled` | APRS / Beacon | Automatic beacon | auto |
| `beacon.mode` | APRS / Beacon | Mode | choice |
| `beacon.route` | APRS / Beacon | Route | choice |
| `beacon.interval_ms` | APRS / Beacon | Timed interval (ms) | number |
| `beacon.minimum_gap_ms` | APRS / Beacon | Minimum gap (ms) | number |
| `beacon.status_slot` | APRS / Beacon | Active status | choice |
| `beacon.status_every` | APRS / Beacon | Status every N | number |
| `beacon.ambiguity` | APRS / Beacon | Position ambiguity | choice |
| `beacon.include_motion` | APRS / Beacon | Include motion | toggle |
| `beacon.include_altitude` | APRS / Beacon | Include altitude | toggle |
| `beacon.advertise_messaging` | APRS / Beacon | Messaging capable | toggle |
| `beacon.status[0]` | APRS / Status texts | Status 1 (60 B) | status |
| `beacon.status[1]` | APRS / Status texts | Status 2 (60 B) | status |
| `beacon.status[2]` | APRS / Status texts | Status 3 (60 B) | status |
| `beacon.status[3]` | APRS / Status texts | Status 4 (60 B) | status |
| `beacon.status[4]` | APRS / Status texts | Status 5 (60 B) | status |
| `beacon.smart_profile` | APRS / Smart beacon | Active profile | choice |
| `beacon.smart_profiles[0].slow_knots` | Smart profile 1 | Slow speed (kn) | number |
| `beacon.smart_profiles[0].fast_knots` | Smart profile 1 | Fast speed (kn) | number |
| `beacon.smart_profiles[0].turn_minimum_knots` | Smart profile 1 | Min turn speed (kn) | number |
| `beacon.smart_profiles[0].turn_angle_degrees` | Smart profile 1 | Turn angle (deg) | number |
| `beacon.smart_profiles[0].turn_slope` | Smart profile 1 | Turn slope | number |
| `beacon.smart_profiles[0].slow_interval_ms` | Smart profile 1 | Slow interval (ms) | number |
| `beacon.smart_profiles[0].fast_interval_ms` | Smart profile 1 | Fast interval (ms) | number |
| `beacon.smart_profiles[0].turn_minimum_gap_ms` | Smart profile 1 | Min turn gap (ms) | number |
| `beacon.smart_profiles[1].slow_knots` | Smart profile 2 | Slow speed (kn) | number |
| `beacon.smart_profiles[1].fast_knots` | Smart profile 2 | Fast speed (kn) | number |
| `beacon.smart_profiles[1].turn_minimum_knots` | Smart profile 2 | Min turn speed (kn) | number |
| `beacon.smart_profiles[1].turn_angle_degrees` | Smart profile 2 | Turn angle (deg) | number |
| `beacon.smart_profiles[1].turn_slope` | Smart profile 2 | Turn slope | number |
| `beacon.smart_profiles[1].slow_interval_ms` | Smart profile 2 | Slow interval (ms) | number |
| `beacon.smart_profiles[1].fast_interval_ms` | Smart profile 2 | Fast interval (ms) | number |
| `beacon.smart_profiles[1].turn_minimum_gap_ms` | Smart profile 2 | Min turn gap (ms) | number |
| `beacon.smart_profiles[2].slow_knots` | Smart profile 3 | Slow speed (kn) | number |
| `beacon.smart_profiles[2].fast_knots` | Smart profile 3 | Fast speed (kn) | number |
| `beacon.smart_profiles[2].turn_minimum_knots` | Smart profile 3 | Min turn speed (kn) | number |
| `beacon.smart_profiles[2].turn_angle_degrees` | Smart profile 3 | Turn angle (deg) | number |
| `beacon.smart_profiles[2].turn_slope` | Smart profile 3 | Turn slope | number |
| `beacon.smart_profiles[2].slow_interval_ms` | Smart profile 3 | Slow interval (ms) | number |
| `beacon.smart_profiles[2].fast_interval_ms` | Smart profile 3 | Fast interval (ms) | number |
| `beacon.smart_profiles[2].turn_minimum_gap_ms` | Smart profile 3 | Min turn gap (ms) | number |
| `messages.default_route` | APRS / Messages | Default route | choice |
| `messages.request_ack` | APRS / Messages | Request ACK | toggle |
| `messages.maximum_attempts` | APRS / Messages | Maximum attempts | attempts |
| `beacon.path.count` | Beacon path | Path entries | choice |
| `beacon.path.via[0]` | Beacon path | Hop 1 call-SSID | station |
| `beacon.path.via[1]` | Beacon path | Hop 2 call-SSID | station |
| `beacon.path.via[2]` | Beacon path | Hop 3 call-SSID | station |
| `beacon.path.via[3]` | Beacon path | Hop 4 call-SSID | station |
| `beacon.path.via[4]` | Beacon path | Hop 5 call-SSID | station |
| `beacon.path.via[5]` | Beacon path | Hop 6 call-SSID | station |
| `beacon.path.via[6]` | Beacon path | Hop 7 call-SSID | station |
| `beacon.path.via[7]` | Beacon path | Hop 8 call-SSID | station |
| `messages.path.count` | Message path | Path entries | choice |
| `messages.path.via[0]` | Message path | Hop 1 call-SSID | station |
| `messages.path.via[1]` | Message path | Hop 2 call-SSID | station |
| `messages.path.via[2]` | Message path | Hop 3 call-SSID | station |
| `messages.path.via[3]` | Message path | Hop 4 call-SSID | station |
| `messages.path.via[4]` | Message path | Hop 5 call-SSID | station |
| `messages.path.via[5]` | Message path | Hop 6 call-SSID | station |
| `messages.path.via[6]` | Message path | Hop 7 call-SSID | station |
| `messages.path.via[7]` | Message path | Hop 8 call-SSID | station |
| `messages.group_count` | Group addressees | Active entries | choice |
| `messages.group_addressees[0]` | Group addressees | Entry 1 | group |
| `messages.group_addressees[1]` | Group addressees | Entry 2 | group |
| `messages.group_addressees[2]` | Group addressees | Entry 3 | group |
| `messages.group_addressees[3]` | Group addressees | Entry 4 | group |
| `messages.group_addressees[4]` | Group addressees | Entry 5 | group |
| `messages.bulletin_group_count` | Bulletin subscriptions | Active entries | choice |
| `messages.bulletin_groups[0]` | Bulletin subscriptions | Entry 1 | bulletin |
| `messages.bulletin_groups[1]` | Bulletin subscriptions | Entry 2 | bulletin |
| `messages.bulletin_groups[2]` | Bulletin subscriptions | Entry 3 | bulletin |
| `messages.bulletin_groups[3]` | Bulletin subscriptions | Entry 4 | bulletin |
| `messages.bulletin_groups[4]` | Bulletin subscriptions | Entry 5 | bulletin |
| `messages.bulletin_groups[5]` | Bulletin subscriptions | Entry 6 | bulletin |
| `messages.bulletin_groups[6]` | Bulletin subscriptions | Entry 7 | bulletin |
| `messages.bulletin_groups[7]` | Bulletin subscriptions | Entry 8 | bulletin |
| `presentation.show_age` | APRS / Display & map | Show age | toggle |
| `presentation.show_path` | APRS / Display & map | Show path | toggle |
| `presentation.show_distance` | APRS / Display & map | Show distance | toggle |
| `presentation.aprs_map_layer` | APRS / Display & map | APRS map layer | toggle |
| `presentation.station_category_mask` | APRS / Display & map | Station categories | mask7 |
| `presentation.destination_filter` | APRS / Display & map | Destination filter | group |
| `notifications.private_messages` | APRS / Notifications | Private messages | toggle |
| `notifications.groups` | APRS / Notifications | Groups | toggle |
| `notifications.bulletins` | APRS / Notifications | Bulletins | toggle |
| `notifications.wake_screen` | APRS / Notifications | Wake screen | toggle |
| `notifications.alert_seconds` | APRS / Notifications | Alert duration (s) | number |
| `notifications.sound_mask` | APRS / Notifications | Sound events | mask3 |
| `notifications.report_popup_mask` | APRS / Notifications | Report popups | mask7 |
| `notifications.report_sound_mask` | APRS / Notifications | Report sounds | mask7 |
| `internet.enabled` | APRS-IS / Reserved | APRS-IS | Read-only |
| `internet.host` | APRS-IS / Reserved | Server | Read-only |
| `internet.port` | APRS-IS / Reserved | Port | Read-only |
| `internet.passcode` | APRS-IS / Reserved | Passcode | Read-only |
| `internet.filter` | APRS-IS / Reserved | Server filter | Read-only |
| `internet.gateway_rx` | APRS-IS / Reserved | RF to Internet | Read-only |
| `internet.gateway_tx` | APRS-IS / Reserved | Internet to RF | Read-only |
