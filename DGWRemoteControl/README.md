This is the remote control software for DstarGateway.
After installation edit the config file with the detail of your gateway(s). If you did not alter build settings config file is locate in /usr/local/etc/dgwremotecontrol.cfg

Use `-name` to select a profile. Without it, the first configured profile
in gateway number order is used. An unknown name fails. Check every
configured section, as a validation error now stops configuration loading.

## UDP (default)

Each gateway accepts an IPv4 address, an unbracketed IPv6 address such as
`address=::1`, or a hostname. Set `port` separately. For hostnames, IPv4 is
tried first by default. Set `preferIPv6=true` in the gateway section to try
IPv6 first. If login receives no challenge, the client tries the next address.
Once a challenge arrives, all remaining exchanges use the same address and port.

Usage examples :
```
# connect repeater F4ABC B to reflector dcs208 c and reconnect to defaut reflector after 30 minutes
dgwremotecontrol F4ABC__B link 30 dcs208_c

# unlink reflector
dgwremotecontrol F4ABC__B unlink

# connect repeater F4ABC B of gateway hill_top to reflector dcs208 c and reconnect to defaut reflector after 30 minutes
dgwremotecontrol -name hill_top F4ABC__B link 30 dcs208_c

```

## MQTT

Build with `USE_MQTT=1`. See [gateway MQTT settings](../docs/MQTT.md)
for broker permissions and remote activation. A single configuration may
contain both UDP and MQTT profiles.

```ini
[gateway_3]
name=hotspot
transport=mqtt
address=127.0.0.1
port=1883
prefix=dstar-gateway
```

`name` is the local profile name. Set `prefix` to the gateway's `[MQTT]`
name. The address and port point to the broker. For authenticated access,
set `username` and `password` to the broker credentials. Use a trusted
network as the connection uses plain TCP. The broker client handles DNS
address selection. The UDP preference `preferIPv6` applies only to UDP.

```bash
dgwremotecontrol -name dashboard F4FXL__B link 10 DCS208_B
dgwremotecontrol -name dashboard F4FXL__B unlink
```

The client subscribes to `<prefix>/response` before publishing a single
non-retained command to `<prefix>/command` at QoS 2. As with UDP, unlink
sends a Link request with a blank destination and reconnect set to never.
StarNet drop is unavailable over MQTT.

Run one command at a time per prefix. ACK and NAK replies are shared
and have no request ID. ACK means the gateway accepted the command.
Check the dashboard for the actual link state. After TCP connection,
the client allows five seconds for the exchange. If the result is unknown,
check the state before trying again. There is no automatic retry or fallback
to UDP.
