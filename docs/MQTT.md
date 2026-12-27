- [1. DStarGateway MQTT](#1-dstargateway-mqtt)
  - [1.1. Subscribe](#11-subscribe)
  - [1.2. JSON messages](#12-json-messages)
    - [1.2.1. Gateway status](#121-gateway-status)
    - [1.2.2. Reflector links](#122-reflector-links)
  - [1.3. Logs](#13-logs)
  - [1.4. Connection and recovery](#14-connection-and-recovery)
  - [1.5. Testing](#15-testing)

# 1. DStarGateway MQTT

[Build with MQTT support](../README.md#3503-build-with-mqtt-support), then
edit the existing sections in your [configuration](../DStarGateway/example.cfg).
MQTT is disabled by default. This example connects to a local broker and
publishes dashboard events without sending log lines to the broker.

```ini
[MQTT]
enabled=true
address=127.0.0.1
port=1883
keepalive=60
authenticate=false
name=dstar-gateway

[Log]
mqttLevel=none
```

Set `enabled=true` even when importing a Pi-Star configuration. Use a hostname
or an IPv4 or IPv6 address without brackets. The keepalive interval is in
seconds (5 to 65535, or 0 to disable). For broker authentication, set
`authenticate=true` and supply `username` and `password`. MQTT uses plain TCP.
Use a trusted network and restrict topic access on the broker.

## 1.1. Subscribe

All publications use QoS 2. Replace `dstar-gateway` with the configured `name`.
Use a different name for each gateway connected to the same broker.

```bash
# Watch gateway status and all link events.
mosquitto_sub -h 127.0.0.1 -q 2 -v -t 'dstar-gateway/json/#'

# Watch only the state of module B on F4FXL.
mosquitto_sub -h 127.0.0.1 -q 2 -v -t 'dstar-gateway/json/F4FXL/B'
```

| Topic | Payload | Retained |
| --- | --- | --- |
| `<name>/json` | Gateway `status` | No |
| `<name>/json` | Latest `link` event across all DV modules | Yes |
| `<name>/json/<callsign>/<module>` | Latest `link` state of one DV module | Yes |
| `<name>/log` | One plain text log entry | No |

The shared topic follows G4KLX. DStarGateway adds a topic per DV module so
a dashboard can recover all module states when it subscribes. A subscriber to
`<name>/json/#` normally sees the same link event on two topics. To avoid
counting it twice, use only module topics (`<name>/json/+/+`) for link state
and read only `status` from the shared topic.

## 1.2. JSON messages

[**schema.json**](../schema.json) describes one JSON payload using JSON Schema
Draft 2020-12. Timestamps are UTC with millisecond precision.

### 1.2.1. Gateway status

The gateway publishes `DStarGateway is starting` on its first successful
connection and `DStarGateway is stopping` on orderly shutdown if connected.

```json
{
  "status": {
    "timestamp": "2026-12-27T17:02:14.000Z",
    "message": "DStarGateway is starting"
  }
}
```

### 1.2.2. Reflector links

For example, when F4FXL module B connects to DCS208 B, the gateway publishes
the following payload on both `dstar-gateway/json` and
`dstar-gateway/json/F4FXL/B`. The JSON preserves the spaces in the D-Star
callsign. The topic separates the callsign and module and removes the padding.

```json
{
  "link": {
    "timestamp": "2026-12-27T17:02:15.007Z",
    "repeater": "F4FXL  B",
    "action": "linking",
    "reason": "established",
    "protocol": "dcs",
    "reflector": "DCS208 B"
  }
}
```

**Check both action and reason.** Following G4KLX, a confirmed link still
uses `linking`. The reason changes to `established`.

| Action | Reason | Meaning |
| --- | --- | --- |
| `linking` | `startup`, `user`, `timer` | Link requested |
| `linking` | `established` | Link confirmed |
| `relinking` | Field omitted | Reconnection in progress |
| `unlinked` | `startup` | Idle at startup, published only on the module topic |
| `unlinked` | `user`, `timer` | Link disconnected |
| `failed` | `refused`, `timer` | Request refused or other link failure |

Only `linking` and `relinking` include `reflector` and `protocol`. Protocols
are `dcs`, `dextra`, `dplus` and `loopback`. For example, a refusal looks like this.

```json
{
  "link": {
    "timestamp": "2026-12-27T17:02:16.125Z",
    "repeater": "F4FXL  C",
    "action": "failed",
    "reason": "refused"
  }
}
```

## 1.3. Logs

Set `mqttLevel=info` (the default) in `[Log]` to receive informational messages
and above. Console and file thresholds are independent. Setting `mqttLevel`
to `none` or `0` leaves JSON events enabled.

```bash
mosquitto_sub -h 127.0.0.1 -q 2 -t 'dstar-gateway/log'
```

Example UTC log entry

```text
I: 2026-12-27 17:02:15.007 DCS link to DCS208 B established
```

The prefixes are `T` (trace), `D` (debug), `I` (info), `W` (warning),
`E` (error) and `F` (fatal). Set `mqttLevel=trace` to see all levels.
Pi-Star numeric levels 1, 2/3, 4, 5 and 6 select debug, info, warning,
error and fatal respectively.

## 1.4. Connection and recovery

The gateway starts without waiting for the broker. It allows 10 seconds for
a connection acknowledgement after starting the network loop and retries
failed connections after 5 seconds. The session holds up to 256 queued and
unacknowledged publications. New logs are dropped when the queue is full or
the gateway is offline. Disconnecting discards the backlog.

On connection, the gateway publishes the latest available link states with
their original timestamps. It does not replay missed transitions or logs.
At shutdown it waits up to 500 ms for acknowledgements if it queued the
stopping message.

**Retained state is not a heartbeat.** A broker can retain the last link
state after shutdown or after a module has been removed.

## 1.5. Testing

From the repository root, validate the schema, the JSON examples in this
guide and the allowed combinations of actions, reasons and protocols.

```sh
sudo apt install python3-jsonschema
make test-mqtt-schema
```

This target only needs Python 3 and jsonschema 4 or later. It runs without a
C++ build or broker. The gateway itself has no Python dependency. The full
`make USE_MQTT=1 run-tests` target includes these checks.

If your distribution ships jsonschema 3.x, use a virtual environment with
Python 3.8 or later. Activate it in the shell where you run the tests.

```sh
sudo apt install python3-venv
python3 -m venv "$HOME/mqtt-tests"
source "$HOME/mqtt-tests/bin/activate"
python -m pip install 'jsonschema==4.23.0'
make test-mqtt-schema
```

To validate the actual JSON payloads from `CMQTTEvents`, run

```sh
make USE_MQTT=1 test-mqtt-events
```

This target builds the C++ tests and runs the dashboard cases against a
simulated broker on loopback. Python reads the raw publications from a
temporary Google Test XML report and validates them against `schema.json`.
No external broker is needed. The full MQTT test suite also runs this check.
Run `make clean` before switching build options.
