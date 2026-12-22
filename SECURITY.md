# Security policy

These extensions run on a Cardputer on a trusted local network and talk to Proxmox, OPNsense, OpenMediaVault, NUT, a maintenance dashboard, a fan controller, an LED bridge and, optionally, a WireGuard server.

## Do not publish secrets

- Never commit the firmware's `include/secrets.h`.
- Never include Wi-Fi passwords, API keys and secrets, Proxmox token secrets, OMV passwords, the maintenance dashboard password, WireGuard keys or private TLS certificates in issues, pull requests, logs or screenshots.
- If a secret was exposed, rotate it immediately on the affected service.

## Reporting a vulnerability

Use GitHub Security Advisories for this repository for a private report. Do not open a public issue for an unpatched vulnerability or an exposed credential.
