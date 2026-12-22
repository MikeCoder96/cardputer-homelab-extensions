#pragma once

// Copy the lines you need into the firmware's include/secrets.h (git-ignored). Every macro is
// optional: an extension falls back to an empty or conventional default, and most values can also
// be edited on the device in Settings. Never commit the filled-in file.

#define HOMELAB_PROXMOX_HOST "192.168.1.10"
#define HOMELAB_PROXMOX_PORT 8006
// Set to 1 for the usual self-signed local Proxmox certificate.
#define HOMELAB_PROXMOX_TLS_INSECURE 1
// Set TLS_INSECURE to 0 and provide the PEM certificate to validate TLS.
#define HOMELAB_PROXMOX_CA_CERT ""
// Proxmox API token: user@realm!token-name and its secret.
#define HOMELAB_PROXMOX_TOKEN_ID "your-proxmox-token-id"
#define HOMELAB_PROXMOX_TOKEN_SECRET "your-proxmox-token-secret"

#define HOMELAB_OPNSENSE_HOST "192.168.1.1"
#define HOMELAB_OPNSENSE_PORT 443
// Set to 1 for the usual self-signed local OPNsense certificate.
#define HOMELAB_OPNSENSE_TLS_INSECURE 1
// Set TLS_INSECURE to 0 and provide the PEM certificate to validate TLS.
#define HOMELAB_OPNSENSE_CA_CERT ""
// OPNsense API credentials are a key and a matching secret.
#define HOMELAB_OPNSENSE_API_KEY "your-opnsense-api-key"
#define HOMELAB_OPNSENSE_API_SECRET "your-opnsense-api-secret"

#define HOMELAB_OMV_HOST "192.168.1.20"
#define HOMELAB_OMV_PORT 80
// Set to 1 when OMV is served over HTTPS.
#define HOMELAB_OMV_TLS 0
#define HOMELAB_OMV_TLS_INSECURE 1
#define HOMELAB_OMV_CA_CERT ""

// Optional: ledstrip HTTP bridge (HappyLighting BLE strip). Editable in Settings.
#define HOMELAB_LEDSTRIP_HOST "192.168.1.58"
#define HOMELAB_LEDSTRIP_PORT 8780

// Optional: LabFanControl fan controller. Use its IP address (mDNS is not resolved).
#define HOMELAB_FAN_HOST "192.168.1.104"
#define HOMELAB_FAN_PORT 80

// Optional: maintenance dashboard (NUT dashboard + homelab-maint on the Raspberry Pi). Defaults
// to HOMELAB_NUT_HOST. Editable in Settings, where the dashboard password is also entered.
#define HOMELAB_MAINT_HOST "192.168.1.78"
#define HOMELAB_MAINT_PORT 80

// Optional: NUT server (upsd). The UPS name is found with LIST UPS when empty.
#define HOMELAB_NUT_HOST "192.168.1.78"
#define HOMELAB_NUT_PORT 3493
#define HOMELAB_NUT_UPS ""

// Optional WireGuard profile, used until something is saved in Settings > WIREGUARD. It does not
// switch the VPN on: do that in Settings. Keys are base64 as in a wg-quick file.
#define HOMELAB_WG_LOCAL_IP "10.0.0.9"                  // [Interface] Address, without /32
#define HOMELAB_WG_ENDPOINT "vpn.example.com"           // [Peer] Endpoint host
#define HOMELAB_WG_PORT 51820                           // [Peer] Endpoint port
#define HOMELAB_WG_SERVER_PUBLIC_KEY "server-public-key"  // [Peer] PublicKey
#define HOMELAB_WG_PRIVATE_KEY "this-device-private-key"  // [Interface] PrivateKey
#define HOMELAB_WG_PRESHARED_KEY ""                     // [Peer] PresharedKey, empty if unused
#define HOMELAB_WG_KEEPALIVE 25                         // [Peer] PersistentKeepalive, 0 = off
