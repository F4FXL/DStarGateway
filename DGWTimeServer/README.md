Time Server for DStarGateway. Installs as a systemd service.

If you did not change build settings, the configuration can be found in
```
/usr/local/etc/dgwtimeserver.cfg
```
After configuring enable and start the dgwtimeserver systemd service using :
```
sudo systemctl enable dgwtimeserver
sudo systemctl start dgwtimeserver
```

## G2 destination

Set `address` in the existing `[TimeServer]` section. The default destination
is `127.0.0.1` on UDP 40000. For local IPv6, use the following setting and
check that the gateway listens on `[::]:9011` or `[::1]:9011`.

```ini
[TimeServer]
address=::1
```

Enter the address without brackets or a port. A hostname with both IPv4 and
IPv6 addresses selects IPv4 first. The time server uses one destination per
configuration and does not inherit the gateway's `preferIPv6` setting.
