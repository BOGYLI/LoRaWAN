# Quickstart: Hybrid LoRaWAN Network

This guide is the public starting point for setting up a hybrid LoRaWAN network with:

- a private ChirpStack network server,
- a Raspberry Pi gateway forwarding to both ChirpStack and The Things Network (TTN),
- and an optional first test device.

The rest of this repository is primarily project-specific documentation and internal reference material. This guide focuses on the shortest practical setup path and is based on the tested configuration: Raspberry Pi 4, Waveshare SX1302 HAT, and the EU868 region.

Never commit passwords, authentication keys, API secrets, or private configuration files.

## Prerequisites

- Raspberry Pi 4 with balenaOS and a balenaCloud fleet.
- Waveshare SX1302 LoRaWAN HAT with SPI enabled on the gateway.
- An always-on Linux server with Docker and Docker Compose.
- Tailscale installed on the server and gateway in the same tailnet.
- A TTN account.
- Permission to create a Tailscale auth key.

Set up the system in this order:

1. Set up Tailscale and ChirpStack on the server.
2. Deploy the gateway through balenaCloud.
3. Read the gateway EUI from the logs and register it in TTN and ChirpStack.
4. Optionally register a test device in ChirpStack only.

## 1. Prepare the private network server

Install Tailscale, join the tailnet, and obtain the server address:

```bash
curl -fsSL https://tailscale.com/install.sh | sh
sudo tailscale up
tailscale ip -4
```

Use the resulting address as `<SERVER_TS_IP>`. Install Docker and the Compose plugin, then verify the installation:

```bash
docker compose version
```

Clone the official ChirpStack Docker example:

```bash
git clone https://github.com/chirpstack/chirpstack-docker.git
cd chirpstack-docker
```

Use the Compose file from [`network-server/docker-compose.yml`](../network-server/docker-compose.yml). The example services for Gateway Bridge and Basics Station are not required for this setup.

Before starting the stack, provide the ChirpStack configuration files from the official example under `configuration/chirpstack/`. Set a unique API secret under `[api]` in `chirpstack.toml`, for example using:

```bash
openssl rand -base64 32
```

Set `SERVER_TS_IP` as a local Compose variable. Do not commit the local `.env` file.

## 2. Configure Mosquitto

Mosquitto uses port 1883 for the authenticated gateway connection and port 1884 for the internal ChirpStack connection. Use the configuration from [`network-server/configuration/mosquitto.conf`](../network-server/configuration/mosquitto.conf) and copy it to the configuration path expected by the Compose file.

Create a password file for the `gateway` user:

```bash
cd configuration/mosquitto/config
docker run --rm -it -v "$(pwd)":/work eclipse-mosquitto:2 mosquitto_passwd -c /work/passwd gateway
sudo chown 1883:1883 passwd
sudo chmod 600 passwd
```

Set the internal MQTT port to `1884` in the ChirpStack TOML files:

```text
$MQTT_BROKER_HOST:1884
```

Do not use the `-c` option again when changing the password; it recreates the password file. Use a long alphanumeric value for `MQTT_PASSWORD`.

Start the server:

```bash
docker compose up -d
docker compose logs chirpstack
```

Open `http://<SERVER_TS_IP>:8080` and change the initial password immediately.

## 3. Deploy the gateway

Set these variables in balenaCloud:

- Fleet variable: `TS_AUTHKEY` with a Tailscale auth key.
- Service variable for `mqtt-forwarder`: `MQTT_SERVER=tcp://<SERVER_TS_IP>:1883`.
- Service variable: `MQTT_USERNAME=gateway`.
- Service variable: `MQTT_PASSWORD=<MQTT_PASSWORD>`.

Deploy from the repository root:

```bash
balena push <fleet-name> --source ./gateways
```

Read the gateway EUI from the logs:

```bash
balena device logs <device-uuid> --service concentratord
```

The EUI is shown in the `gateway_id` line.

## 4. Register the gateway

In ChirpStack, create a gateway using the EUI from the logs. In the TTN Console, register the same gateway with the same EUI:

- Cluster: `eu1`.
- Frequency plan: the appropriate 863–870 MHz plan for EU868.
- **Require authenticated connection:** leave disabled because Semtech UDP does not provide authentication.

The gateway should appear as connected in TTN after approximately one minute.

## 5. Add a first test device

For an initial test, register the device in ChirpStack only:

1. Create an application.
2. Create an EU868 device profile using OTAA and parameters matching the firmware.
3. Add the device with its DevEUI and AppKey.
4. Power on the device and check gateway live frames and device events.

Do not also register a device in TTN if it is intended for ChirpStack-only testing. Airtime and duty cycle are shared across both networks.

## Minimal verification

The setup is basically ready when:

- `concentratord` reports a gateway ID,
- TTN shows the gateway as connected,
- ChirpStack shows gateway activity,
- Mosquitto accepts the authenticated gateway connection.

An actual end-device uplink has not yet been fully verified in the current project.
