# MIST Custom Relay Package

This package lets users run an independent MIST relay instead of the official `pct.monster` relay.

## What It Does

- Hosts the same short-lived identity, session, message, and encrypted file relay API used by the official service.
- Accepts client relay probes on `POST /relay/handshake`.
- Stores only encrypted relay file chunks under `MIST_RELAY_STORAGE_DIR`.
- Does not make users anonymous to the relay operator. Client public IPs are visible to the server TCP endpoint.

## Run With Docker

Start it from the repository root:

```bash
cd packaging/relay
docker compose --env-file mist-relay.env.example up -d
```

The relay listens on `0.0.0.0:18080` by default. Clients can use:

```text
http://your-server-ip:18080
```

If you place it behind HTTPS reverse proxy path `/mist-api`, clients should use:

```text
https://relay.example.com/mist-api
```

## Firewall

Open only the relay port you intend to expose:

```bash
sudo ufw allow 18080/tcp
```

## Privacy Warning

Connecting to a custom relay exposes each client's real public IP to that relay server unless the client also uses a global proxy, Tor/VPN routing, or is on the same VPN/LAN as the peer.
