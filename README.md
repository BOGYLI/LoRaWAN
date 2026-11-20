# LoRaWAN-Projekt der Schule

## Public Quickstart

The [Quickstart guide](quickstart-guide/README.md) is the recommended starting point for setting up a similar hybrid LoRaWAN network. It is written in English and contains the essential setup steps. The remaining documentation is primarily project-specific reference material.

#
Dieses Repository enthält den Code und die technische Dokumentation für das LoRaWAN-Projekt der Schule.
Das Gateway empfängt LoRaWAN-Funkdaten und leitet sie parallel weiter an:

- The Things Network (TTN).
- Einen privaten ChirpStack-Netzwerkserver.


## Architektur

```text
┌─────────────────────────┐
│ LoRaWAN-Sensoren        │
└────────────┬────────────┘
             │ LoRa
             v
┌─────────────────────────┐
│ Raspberry Pi 4 Gateway  │
│ Waveshare SX1302 HAT    │
│ concentratord           │
└───────┬─────────┬───────┘
        │         │
        │         └── MQTT - Tailscale ──┐
        │                                v
        │ UDP                    ┌──────────────────┐
        v                        │ Privater Server  │
┌───────────────┐                │ ChirpStack       │
│ TTN           │                │ Mosquitto        │
└───────────────┘                │ PostgreSQL       │
                                 │ Redis            │
                                 └──────────────────┘
```

Die Weiterleitung erfolgt direkt auf dem Gateway. Dadurch bleibt die Verbindung zu TTN unabhängig davon bestehen, ob der private Netzwerkserver verfügbar ist.

## Einstieg und Komponenten

- [Gateway](gateways/README.md) – Raspberry Pi 4 mit Waveshare SX1302 HAT, balenaOS und balenaCloud.
- [Privater Netzwerkserver](network-server/README.md) – ChirpStack mit PostgreSQL, Redis und Mosquitto unter Docker Compose.
- [Temperatur-/Feuchtigkeitssensor](sensors/temperature-humidity/) – Arduino-/ESP32-Sketch für einen Heltec-LoRa-Sensor.
- [Release-Workflow](docs/release-workflow.md) – Freigabe von `main` nach `production` und automatisches balenaCloud-Deployment.

## Aktueller Status

Das Gateway ist in TTN online und in ChirpStack sichtbar. Der Betrieb mit einem echten Endgerät ist noch nicht vollständig verifiziert. Die verwendeten Container-Images sind noch nicht auf feste Versionen festgelegt.
