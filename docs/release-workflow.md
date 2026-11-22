# Releases erstellen: GitHub nach balenaCloud

Dieses Dokument beschreibt den wiederholbaren Weg von einer Änderung im
Repository zu einem Release auf dem LoRaWAN-Gateway. Änderungen werden in
`main` vorbereitet; nur ein gemergter Pull Request nach `production` aktualisiert
die Gateway-Fleet.

## Überblick

```text
Änderung → main → Pull Request nach production → Validierung + Review
         → Merge-Commit auf production → balena-Deployment → Gateway-Fleet
```

`main` ist der normale Entwicklungsbranch. `production` steht für die zuletzt
freigegebene Version auf der Fleet. Ein Merge-Commit auf `production` ist
normal: Nach einem Merge kann `production` daher einen Commit vor `main`
liegen, obwohl beide Branches dieselben Dateien enthalten.

## Was automatisch passiert

### Validate production release

Datei: `.github/workflows/validate-production.yml`

Dieser Workflow startet für jeden Pull Request mit Zielbranch `production`.
Er prüft, dass `gateways/balena.yml` und `gateways/docker-compose.yml` vorhanden
sind und validiert die Docker-Compose-Konfiguration. Der sichtbare Check heißt
**Validate gateway configuration**.

### Deploy to balena (Production)

Datei: `.github/workflows/deploy-production.yml`

Dieser Workflow startet ausschließlich bei einem Push auf `production`. Ein
Merge des Release-Pull-Requests ist ein solcher Push. Er baut den Ordner
`gateways` und überträgt ihn mit dem Secret `BALENA_TOKEN` in die Fleet
`g_valentin_sutter_valis_world/lorawan-gateways`.

Deployments werden nicht abgebrochen, wenn ein neuer Release-Merge folgt;
GitHub führt sie nacheinander aus. Ein Push auf `main` oder einen Feature-Branch
startet kein balena-Deployment.

## So wird ein Release erstellt

### 1. Änderungen auf `main` vorbereiten

Immer mit einem aktuellen `main` beginnen. Nie direkt auf `production` arbeiten
oder dorthin pushen.

```bash
git switch main
git pull --ff-only origin main
```

Ändere die Gateway-Dateien wie erforderlich. Für ein Gateway-Release die
Version in `gateways/balena.yml` erhöhen, zum Beispiel von `2.0.5` auf
`2.0.6`.

### 2. Committen und nach `main` pushen

```bash
git add gateways/balena.yml gateways/docker-compose.yml
git commit -m "chore: prepare gateway release <version>"
git push origin main
```

Bei Änderungen außerhalb des Gateway-Ordners die betroffenen Dateien ebenfalls
zu `git add` hinzufügen. Danach enthält `main` den Release-Kandidaten, aber
balenaCloud wird noch nicht aktualisiert.

### 3. Release-Pull-Request öffnen

In GitHub einen Pull Request mit diesen Branches anlegen:

```text
base: production
compare: main
```

Die Beschreibung nennt die Version, die wichtigsten Änderungen und den
erwarteten Effekt auf die Fleet. Der Pull Request ist der einzige Weg von
`main` nach `production`.

### 4. Prüfung und Freigabe abwarten

Im Pull Request muss **Validate gateway configuration** grün sein. Der Check
validiert die Compose-Konfiguration des Gateways. Wenn er fehlschlägt, den
Fehler auf `main` beheben, committen und wieder nach `main` pushen; derselbe
Pull Request aktualisiert sich automatisch.

Nach erfolgreicher Prüfung den Pull Request reviewen und freigeben.

### 5. Mergen und Deployment beobachten

Den Pull Request nach `production` mergen. GitHub startet anschließend
automatisch **Deploy to balena (Production)**. Nach einem erfolgreichen
Deployment synchronisiert der Workflow `main` automatisch mit dem
Release-Merge-Commit. Kein zusätzlicher `balena push` und kein manueller Push
nach `production` oder `main` ist erforderlich.

## Release verifizieren

Nach dem Merge:

1. Im Pull Request prüfen, dass der Validierungs-Check erfolgreich ist.
2. Unter **Actions** den Workflow **Deploy to balena (Production)** öffnen und
   einen erfolgreichen Lauf für den Merge-Commit prüfen.
3. In balenaCloud prüfen, dass die neue Release-Version erstellt wurde und das
   Gateway-Gerät diese Release übernimmt.
4. Die Logs des Gateway-Dienstes kontrollieren:

   ```bash
   balena device logs <device-uuid> --service concentratord
   ```

Ein erfolgreicher balena-Release ist der Nachweis für den Deployment-Schritt;
die GitHub-Actions-Logs sind der Nachweis für den verwendeten Commit und die
vorherige Validierung.

## Nach einem Release: automatische Synchronisierung

Nach dem Merge liegt `production` normalerweise einen Commit vor `main`. Dieser
zusätzliche Commit ist der GitHub-Merge-Commit des Release-Pull-Requests. Der
Deployment-Workflow übernimmt ihn nach einem erfolgreichen balena-Deployment
automatisch nach `main`.

Die Synchronisierung akzeptiert nur einen Fast-Forward: Sie bricht ab, falls
inzwischen neue Änderungen auf `main` gelandet sind, und überschreibt niemals
Commits. Bei Erfolg zeigen `main` und `production` wieder auf denselben Commit.
Der automatische Push geht nur nach `main` und startet daher kein weiteres
balena-Deployment.

Für die nächste Änderung wieder auf `main` arbeiten und den Release-Ablauf oben
wiederholen.

## Fehler und Rücknahme

- **Validierung schlägt fehl:** Fehler auf `main` beheben und in denselben
  Pull Request pushen. Ein neuer Check startet automatisch.
- **balena-Deployment schlägt fehl:** Ursache in den Actions-Logs beheben,
  dann einen neuen `main` → `production` Pull Request erstellen. Keinen
  Force-Push auf `production` verwenden.
- **Gateway muss zurück:** In balenaCloud die vorherige bekannte gute Release
  für das betroffene Gerät bzw. die Fleet auswählen. Den Git-Verlauf von
  `production` nicht umschreiben; anschließend einen normalen Korrektur- oder
  Revert-Pull-Request erstellen.
