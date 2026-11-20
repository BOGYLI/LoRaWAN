# LoRaWAN-Gateway

Das Gateway läuft auf einem Raspberry Pi 4 mit Waveshare-SX1302-LoRaWAN-HAT, balenaOS und balenaCloud. Es empfängt LoRaWAN-Funkdaten und leitet sie parallel an TTN und den privaten ChirpStack-Server weiter.

## Verzeichnis

```text
gateways/
├── README.md
├── balena.yml
└── docker-compose.yml
```

- `docker-compose.yml` definiert die vier Gateway-Dienste.
- `balena.yml` definiert die Basisversion der balena-Anwendung.
- `README.md` enthält die grundlegende Gateway-Dokumentation.

## Dienste

- `concentratord`: kommuniziert mit dem SX1302-Funkmodul.
- `udp-forwarder`: leitet Daten per Semtech UDP an TTN weiter.
- `mqtt-forwarder`: leitet Daten per MQTT an den privaten ChirpStack-Server weiter.
- `tailscale`: stellt die private Netzwerkverbindung zum Server her.

`concentratord` ist der einzige Dienst, der das Funkmodul verwendet. Ein zusätzlicher Radio-Dienst wie Basics Station darf daher nicht parallel laufen.

## Einrichtung

Vorausgesetzt werden ein Raspberry Pi 4 mit balenaOS, ein eingerichtetes balenaCloud-Gerät, ein Tailscale-Tailnet und ein TTN-Gateway-Eintrag. Das Gateway ist für das SX1302-HAT und die Region EU868 konfiguriert.

In balenaCloud werden mindestens diese Variablen gesetzt:

- Fleet: `TS_AUTHKEY`
- `mqtt-forwarder`: `MQTT_SERVER`, `MQTT_USERNAME`, `MQTT_PASSWORD`

Der MQTT-Server wird über die Tailscale-Adresse des privaten Servers auf Port 1883 angesprochen.

## Deployment

Das Gateway wird aus dem Repository-Hauptverzeichnis unabhängig vom Netzwerkserver deployt:

```bash
balena push <fleet-name> --source ./gateways
```

## Produktions-Release

balenaCloud wird ausschließlich durch den GitHub-Workflow
`.github/workflows/deploy-production.yml` aktualisiert. Dieser Workflow startet
nur nach einem Push auf den Branch `production`; ein Merge eines freigegebenen
Release-Pull-Requests löst den Deployment aus.

Der Release-Ablauf ist:

1. Änderungen normal in `main` zusammenführen.
2. Einen Pull Request von `main` nach `production` öffnen.
3. Der Check **Validate gateway configuration** muss erfolgreich sein und ein
   Review muss den Pull Request freigeben.
4. Den Pull Request mergen. Erst dieser Merge startet das balena-Deployment.

In GitHub muss der Branch `production` geschützt sein: Pull Requests
erzwingen, mindestens ein Approval sowie den Check **Validate gateway
configuration** verlangen, veraltete Approvals bei neuen Commits verwerfen und
direkte Pushes, Force-Pushes und Löschen des Branches verbieten. Das Repository
Secret `BALENA_TOKEN` enthält den balenaCloud-API-Token; es darf nicht in eine
Datei im Repository geschrieben werden.

Nach dem Deployment die Gateway-EUI in den `concentratord`-Logs ablesen und diese EUI sowohl in TTN als auch in ChirpStack registrieren:

```bash
balena device logs <device-uuid> --service concentratord
```
