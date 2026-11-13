# Privater Netzwerkserver

Der private Netzwerkserver läuft auf einem dauerhaft verfügbaren Linux-Rechner. Er nimmt die Daten des Gateways über Tailscale entgegen und verarbeitet sie mit ChirpStack.

## Verzeichnis

```text
network-server/
├── README.md
├── docker-compose.yml
└── configuration/
    └── mosquitto.conf
```

- `docker-compose.yml` definiert den Server-Stack.
- `configuration/mosquitto.conf` definiert die beiden Mosquitto-Listener.
- `README.md` beschreibt Einrichtung und Betrieb.

Die ChirpStack- und PostgreSQL-Konfiguration stammt aus dem offiziellen ChirpStack-Docker-Beispiel und wird beim Einrichten des Servers ergänzt. Sie wird nicht automatisch durch dieses Repository erzeugt.

## Dienste

- `chirpstack`: privater LoRaWAN-Netzwerkserver und Weboberfläche.
- `postgres`: speichert die ChirpStack-Datenbank.
- `redis`: stellt den Redis-Dienst für ChirpStack bereit.
- `mosquitto`: empfängt die MQTT-Daten des Gateways.

PostgreSQL und Redis veröffentlichen keine Ports. Die ChirpStack-Weboberfläche wird auf Port 8080 und Mosquitto auf Port 1883 an die Tailscale-Adresse des Servers gebunden.

## Voraussetzungen

- Dauerhaft verfügbarer Linux-Rechner, im getesteten Aufbau ein Raspberry Pi mit 64-Bit-Betriebssystem.
- Docker Engine und Docker-Compose-Plugin.
- Tailscale auf Server und Gateway im selben Tailnet.
- Berechtigung zum Erstellen eines Tailscale-Auth-Keys.
- TTN-Konto für die Gateway-Registrierung.

Tailscale auf dem Server installieren und dem Tailnet beitreten:

```bash
curl -fsSL https://tailscale.com/install.sh | sh
sudo tailscale up
tailscale ip -4
```

Die ausgegebene Tailscale-IP ist `<SERVER_TS_IP>`. Sie wird für die Bind-Adresse der veröffentlichten Ports und für die Gateway-Konfiguration benötigt. Die Compose-Datei verwendet dafür die lokale Variable `SERVER_TS_IP`; die lokale `.env`-Datei wird nicht eingecheckt.

## Einrichtung

Die ursprüngliche Einrichtung basiert auf dem offiziellen ChirpStack-Docker-Beispiel:

```bash
git clone https://github.com/chirpstack/chirpstack-docker.git
```

Die dortige `docker-compose.yml` wird durch die Version aus diesem Verzeichnis ersetzt. Die zusätzlichen Beispiel-Dienste für Gateway Bridge, Basics Station und REST API werden nicht benötigt. Übrig bleiben ChirpStack, PostgreSQL, Redis und Mosquitto.

Vor dem ersten Start müssen die ChirpStack-Konfigurationsdateien aus dem Beispiel unter `configuration/chirpstack/` vorhanden sein. Außerdem muss unter `[api]` in `chirpstack.toml` ein eigener API-Secret gesetzt werden, zum Beispiel mit:

```bash
openssl rand -base64 32
```

Passwörter, API-Secrets und die Mosquitto-Passwortdatei gehören nicht in Git.

## Mosquitto

Mosquitto verwendet zwei Listener:

- Port 1883: externe Verbindung des Gateways, Authentifizierung erforderlich.
- Port 1884: interne Verbindung von ChirpStack, anonym im Docker-Netzwerk.

Die Konfiguration liegt in [mosquitto.conf](configuration/mosquitto.conf). Vor dem ersten Start die Passwortdatei erzeugen:

```bash
cd configuration/mosquitto/config
docker run --rm -it -v "$(pwd)":/work eclipse-mosquitto:2 mosquitto_passwd -c /work/passwd gateway
sudo chown 1883:1883 passwd
sudo chmod 600 passwd
```

Danach in den ChirpStack-TOML-Dateien den internen Broker auf Port 1884 setzen:

```text
$MQTT_BROKER_HOST:1884
```

Die Option `-c` nur beim erstmaligen Erstellen verwenden. Beim Ändern des Passworts `mosquitto_passwd` ohne `-c` ausführen, sonst wird die Passwortdatei überschrieben. Für das Gateway-Passwort werden alphanumerische Zeichen empfohlen.

## Start

Den Stack im Verzeichnis `network-server/` starten:

```bash
docker compose up -d
docker compose logs chirpstack
```

Beim ersten Start kann ChirpStack während der PostgreSQL-Initialisierung mehrfach neu starten. Die Weboberfläche ist anschließend unter `http://<SERVER_TS_IP>:8080` aus dem Tailnet erreichbar. Mit `admin` / `admin` anmelden und das Passwort sofort ändern.

## Gateway und Endgeräte registrieren

Das Gateway zuerst starten und seine EUI aus dem `concentratord`-Log ablesen. Danach dasselbe Gateway mit dieser EUI in ChirpStack registrieren.

Für einen ersten Gerätetest:

1. Eine Anwendung und ein passendes EU868-Geräteprofil anlegen.
2. OTAA sowie die zur Firmware passenden MAC- und Regional-Parameter auswählen.
3. Das Gerät mit DevEUI und AppKey registrieren.
4. Gateway-Live-Frames und Geräteereignisse in ChirpStack prüfen.

Ein Testgerät, das nur in ChirpStack verwendet werden soll, darf nicht zusätzlich in TTN registriert werden. Funk-Airtime und Duty Cycle werden unabhängig von der Anzahl der Netzwerkserver gemeinsam verwendet.

## Aktueller Stand

Das Gateway ist in TTN online und in ChirpStack sichtbar. Ein echter Endgerät-Uplink ist noch nicht vollständig getestet. Backups und Updates sind im ursprünglichen Aufbau ebenfalls noch nicht verifiziert.
