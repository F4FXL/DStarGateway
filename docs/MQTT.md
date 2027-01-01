- [1. DStarGateway MQTT](#1-dstargateway-mqtt)
  - [1.1. Subscribe](#11-subscribe)
  - [1.2. JSON messages](#12-json-messages)
    - [1.2.1. Gateway status](#121-gateway-status)
    - [1.2.2. Reflector links](#122-reflector-links)
    - [1.2.3. DTG sessions](#123-dtg-sessions)
  - [1.3. Logs](#13-logs)
  - [1.4. Connection and recovery](#14-connection-and-recovery)
  - [1.5. Testing](#15-testing)
  - [1.6. Remote commands](#16-remote-commands)

# 1. DStarGateway MQTT

[Build with MQTT support](../README.md#3503-build-with-mqtt-support), then
edit the existing sections in your [configuration](../DStarGateway/example.cfg).
MQTT builds connect by default even if the configuration omits `[MQTT]`.
Set `enabled=false` in `[MQTT]` to disable the connection.
This example connects to a local broker and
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

Use a hostname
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

# Watch the reflector link on F4FXL module B.
mosquitto_sub -h 127.0.0.1 -q 2 -v -t 'dstar-gateway/json/F4FXL/B'

# Watch the DTG session on the same module.
mosquitto_sub -h 127.0.0.1 -q 2 -v -t 'dstar-gateway/json/F4FXL/B/dtg'
```

| Topic | Payload | Retained |
| --- | --- | --- |
| `<name>/json` | Gateway `status` | No |
| `<name>/json` | Latest `link` event across all DV modules | Yes |
| `<name>/json/<callsign>/<module>` | Latest reflector state of one DV module | Yes |
| `<name>/json/<callsign>/<module>/dtg` | Latest DTG session state of the same module | Yes |
| `<name>/log` | One plain text log entry | No |
| `<name>/response` | Plain text reply to a remote command | No |

The shared topic follows G4KLX and holds the latest link event across all
modules and networks. A module can connect to a reflector and a DTG network
at the same time. To display both states independently, subscribe to
`<name>/json/+/+` for reflectors and `<name>/json/+/+/dtg` for DTG.
Read only `status` from the shared topic to avoid counting link events twice.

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

For reflector links, only `linking` and `relinking` include `reflector` and
`protocol`. Supported protocols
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

### 1.2.3. DTG sessions

When the DTG server acknowledges login for F4FXL module B, the gateway
publishes the following event on both `dstar-gateway/json` and
`dstar-gateway/json/F4FXL/B/dtg`. The reflector state on
`dstar-gateway/json/F4FXL/B` stays unchanged.

```json
{
  "link": {
    "timestamp": "2026-12-29T07:02:15.007Z",
    "repeater": "F4FXL  B",
    "action": "linking",
    "reason": "established",
    "protocol": "dtg",
    "reflector": "HAMTHNG"
  }
}
```

Every DTG event carries `protocol` set to `dtg`. The `reflector` field
contains the network name configured in the DTG section, such as
`name=HAMTHNG` in `[DTG_1]`. The `name` in `[MQTT]` sets the topic prefix.
These events describe the session with the server. They do not indicate
which talkgroup is active.

| Action | Reason | Meaning |
| --- | --- | --- |
| `linking` | `startup` | The module starts connecting to the network |
| `linking` | `established` | The server acknowledged login |
| `relinking` | Field omitted | The gateway is retrying, for example after a timeout or a busy reply |
| `failed` | `refused` | The server refused login and retries have stopped |
| `failed` | `closed` | The server disconnected the module |

The gateway reports `relinking` once per retry sequence. If the server
closes the session, the dashboard can identify the affected network even
on the shared topic.

```json
{
  "link": {
    "timestamp": "2026-12-29T07:12:04.510Z",
    "repeater": "F4FXL  B",
    "action": "failed",
    "reason": "closed",
    "protocol": "dtg",
    "reflector": "HAMTHNG"
  }
}
```

## 1.3. Logs

An omitted or empty `[Log]` setting `mqttLevel` defaults to `info` when the
configuration contains `[MQTT]` and to `none` otherwise. An explicit level
applies in either case while MQTT is enabled. Console and file thresholds are independent. Setting `mqttLevel`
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

On connection, the gateway republishes the latest reflector and DTG states
independently, with their original timestamps. It does not replay missed transitions or logs.
At shutdown it waits up to 500 ms for acknowledgements if it queued the
stopping message.

**Retained state is not a heartbeat.** A broker can retain the last link
state after shutdown or after a module has been removed. Shutting down
the gateway locally does not generate a DTG `failed` event with reason `closed`.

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

## 1.6. Remote commands

The global switch is `enabled` in `[Remote]` (Pi-Star alias
`[Remote Commands]`). Use only one spelling. **Upgrading a gateway with
both Remote and MQTT enabled also enables MQTT commands.** Review the
broker permissions before starting the new version.

| Remote enabled | MQTT compiled and enabled | UDP password set | Command transports |
| --- | --- | --- | --- |
| No | Either | Either | None |
| Yes | Yes | Yes | MQTT and UDP |
| Yes | Yes | No | MQTT only |
| Yes | No | Yes | UDP only |
| Yes | No | No | None |

For example, the following settings enable MQTT commands without opening
the UDP control port. Edit the existing sections in your configuration.

```ini
[MQTT]
enabled=true

[Remote]
enabled=true
password=
```

Set a non-empty UDP password to use both transports. The UDP password
does not authenticate MQTT commands. UDP remains available during a broker
outage. A failed UDP bind does not disable MQTT. Setting `mqttLevel=none`
leaves commands enabled. Disabling Remote leaves MQTT logs and dashboard
events available.

**Restrict write access to `<name>/command` on the broker before enabling
commands.** Anyone who can publish there can operate all DV modules. Use a
trusted network and separate prefixes for gateways. The gateway subscribes
at QoS 2 on every connection. It ignores retained messages replayed on
subscription. Never publish commands with retain. A broker can forward a
live publication without the retain flag, even when storing a retained copy.

Commands and responses use the G4KLX text format. Subscribe to the response
topic first. In another terminal, publish one command at a time. Responses
are shared and carry no request ID.

```bash
mosquitto_sub -h 127.0.0.1 -q 2 -t 'dstar-gateway/response' -v
```

```bash
mosquitto_pub -h 127.0.0.1 -q 2 -t 'dstar-gateway/command' -m 'Callsigns'
```

| Example payload | Result |
| --- | --- |
| `Callsigns` | Lists DV modules, e.g. `Callsigns R:F4FXL__B R:F4FXL__C` |
| `Repeater F4FXL__B` | Returns the configured reconnect mode, startup reflector and current links |
| `Link F4FXL__B 10 DCS208_B` | Requests DCS208 B with a 10-minute reconnect timer |
| `Unlink F4FXL__B DCS DCS208_B` | Requests disconnection of the specified DCS link |

Commands are case-sensitive. Replace each space in an eight-character
callsign with an underscore. The second argument of `Link` accepts `never`,
`fixed`, or a duration in minutes (5, 10, 15, 20, 25, 30, 60, 90, 120, 180).
An explicitly blank destination (`________`) clears the current link.
The second argument of `Unlink` accepts `DExtra`, `D-Plus` or `DCS`.

`ACK` means the gateway passed the request to the repeater. Check the
[link event](#122-reflector-links) or query `Repeater` for the outcome.
An invalid command or unknown module returns `NAK` followed by a reason.

A `Repeater` reply preserves spaces in callsigns. For example, module B
configured with `never` and no startup reflector can have a live DCS link.

```text
Repeater F4FXL  B never  DCS208 B DCS 1 outgoing 0
```

Each link adds its callsign, protocol, linked flag, direction and dongle
flag. The configured reconnect mode can differ from a temporary timer set
by `Link`.

The gateway processes one command per main loop iteration. It drops empty
payloads, messages over 128 bytes and requests beyond the 32-entry queue.
A disconnect clears pending commands. If no response arrives, check the
current state before retrying.
