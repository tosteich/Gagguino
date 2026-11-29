# Home Assistant MQTT (first-stage, read-only)
Install PubSubClient by Nick O'Leary via Arduino Library Manager. Copy HomeAssistantLocal.example.h to HomeAssistantLocal.h locally, set the broker LAN IP and password, and compile using the existing board and PID build options. The local header is ignored by Git; never commit credentials. Without it MQTT is disabled. MQTT is plaintext; use only a trusted LAN, no internet port forwarding.
Each ESP32 uses its own MAC-derived identity. Discovery and availability are retained, telemetry is not retained. Snapshot queue length is one; networking is performed by a separate task on core 0. States expire after 20 seconds; MQTT Last Will marks the device offline. No command subscriptions or actuator changes.
Test on disconnected bench hardware first: verify discovery, values, distinct device IDs, broker shutdown/restart, Wi-Fi loss, and LOOP_STATS versus baseline. Pump power is requested output during physical flow, not measured electrical power. Target pressure is null outside regulated flow. Invalid sensor values are null. Brew time follows StopWatch and resets after its existing display hold. Compilation and hardware behavior must be verified before deployment.

## Runtime configuration
PubSubClient is now required even when MQTT is disabled. System page settings are stored in a single NVS blob; on first boot the local header supplies defaults if present. Password is write-only (blank preserves it). HTTP is unauthenticated and plaintext: trusted LAN only. Settings are queued and persisted in the MQTT worker, then the connection is restarted. No MQTT command subscriptions. Upload updated web assets individually to preserve shot archive. Recompile and bench-test before machine deployment.

## Home Assistant notifications

No additional firmware telemetry or command subscriptions are needed. In
Developer Tools > Template, list the actual entity IDs:

```jinja2
{% for s in states if 'gagguino' in s.entity_id %}
{{ s.entity_id }} = {{ s.state }}
{% endfor %}
```

Replace `gagguino_DEVICEID` in the examples with your ESP32's entity prefix
and `notify.mobile_app_YOUR_PHONE` with your Companion App notification action.
Create each automation separately via Settings > Automations & scenes >
Create automation > Edit in YAML.

### Ready to brew

Create a Date and/or time helper with both date and time enabled, named
`Gagguino notified boot` (entity ID `input_datetime.gagguino_notified_boot`).
The automation requires 15 minutes of uptime, boiler temperature within
2 °C of target, and no steam or brewing. The stored estimated boot timestamp
suppresses duplicate notifications during the same ESP32 session.

```yaml
alias: "Gagguino - Ready to brew"
description: "Notify after at least 15 minutes of warm-up"
triggers:
  - trigger: state
    entity_id:
      - sensor.gagguino_DEVICEID_uptime
      - sensor.gagguino_DEVICEID_boiler_temperature
      - sensor.gagguino_DEVICEID_target_temperature
      - binary_sensor.gagguino_DEVICEID_steam_mode
      - binary_sensor.gagguino_DEVICEID_brewing
variables:
  uptime: >
    {{ states('sensor.gagguino_DEVICEID_uptime') | int(0) }}
  temperature: >
    {{ states('sensor.gagguino_DEVICEID_boiler_temperature') | float(0) }}
  target: >
    {{ states('sensor.gagguino_DEVICEID_target_temperature') | float(0) }}
  boot_time: >
    {{ as_timestamp(states.sensor.gagguino_DEVICEID_uptime.last_updated) - uptime }}
  notified_boot: >
    {{ state_attr('input_datetime.gagguino_notified_boot', 'timestamp') | float(0) }}
conditions:
  - condition: template
    value_template: "{{ uptime >= 900 }}"
  - condition: template
    value_template: >
      {{ temperature > 0 and target > 0
         and (temperature - target) | abs <= 2 }}
  - condition: state
    entity_id: binary_sensor.gagguino_DEVICEID_steam_mode
    state: "off"
  - condition: state
    entity_id: binary_sensor.gagguino_DEVICEID_brewing
    state: "off"
  - condition: template
    value_template: "{{ (boot_time - notified_boot) | abs > 60 }}"
actions:
  - action: notify.mobile_app_YOUR_PHONE
    data:
      title: "Coffee machine ready"
      message: >
        Boiler: {{ temperature | round(1) }} °C.
        Warm-up: {{ (uptime / 60) | int }} min.
  - action: input_datetime.set_datetime
    target:
      entity_id: input_datetime.gagguino_notified_boot
    data:
      timestamp: "{{ boot_time | int }}"
mode: single
```

Uptime measures ESP32 runtime, not group temperature. The 60-second tolerance
accounts for message timing; a restart or sufficiently large clock adjustment
can affect the estimated boot identity. Do not use Run actions to test this
automation's conditions: it also writes the helper. If changing ESP32 boards
or resetting the test, set the helper to an old date via Developer Tools > Actions:

```yaml
action: input_datetime.set_datetime
target:
  entity_id: input_datetime.gagguino_notified_boot
data:
  datetime: "2020-01-01 00:00:00"
```

### Extended steam mode

```yaml
alias: "Gagguino - Steam mode warning"
description: "Notify after four continuous minutes in steam mode"
triggers:
  - trigger: state
    entity_id: binary_sensor.gagguino_DEVICEID_steam_mode
    to: "on"
    for:
      minutes: 4
conditions: []
actions:
  - action: notify.mobile_app_YOUR_PHONE
    data:
      title: "Gagguino - Steam mode"
      message: "Steam mode has been active for four minutes. Remember to switch it off."
mode: single
```

The warning fires once per uninterrupted steam-mode activation. Turning steam
off, losing the sensor state, restarting Home Assistant or reloading automations
resets the pending timer. These notifications are advisory, not safety interlocks.
Test normal warm-up and steam operation with the machine attended.

### Removing a retired ESP32

Disable MQTT on the retired board or keep it powered off. Remove only its
retained discovery topics by publishing an empty retained payload to each
`homeassistant/<component>/gagguino_<retired_mac>/<key>/config` topic.
The sensor keys are temperature, target_temperature, pressure, target_pressure,
heater, pump, brew_time, rssi and uptime. Binary sensor keys are brewing,
steam and brew_enabled. Also clear
`gagguino/gagguino_<retired_mac>/availability` using an empty retained payload.
Use a broker account with publish permission. Never publish to the working
board's topics. Check Settings > Devices & services > MQTT afterward and remove
the retired device if it remains. A retired board with MQTT still enabled
will recreate its discovery entries when it reconnects.
