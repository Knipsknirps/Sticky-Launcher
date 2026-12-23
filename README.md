# Sticky-Launcher

Geplant ist ein Firmware-Launcher für den Seeed Studio reTerminal Sticky. Er soll
`.bin`-Dateien aus `/firmware` auf der microSD-Karte auflisten, eine kompatible
Firmware installieren und sie starten. Die Auswahl erfolgt über UP, DOWN und
OK. Nach manuellem Reset oder Einschalten soll das Menü erscheinen; nach Deep
Sleep soll die zuvor aktive Firmware fortgesetzt werden.

**Status: experimentelle Implementierung; der Build ist erfolgreich, Hardwaretests
stehen noch aus. Nicht auf einem Gerät mit ungesicherten Daten flashen.** Die untersuchten
Images sind nicht als kompatibel freigegeben.

Für den erfolgreichen Build wurden Python-Paketversionen lokal eingeschränkt,
da der offizielle Espressif-Constraints-Server nicht erreichbar war. Dies ist
kein verifizierter offizieller Constraints-Satz. Die verwendeten Grenzen stehen
zur Nachvollziehbarkeit in
[`firmware/experimental/idf-build-constraints.txt`](firmware/experimental/idf-build-constraints.txt);
sie legen nicht alle Paketversionen fest und garantieren keinen reproduzierbaren
Build. Für eine reguläre Einrichtung sind Espressifs offizielle Vorgaben zu
bevorzugen.

## Aktueller Prototyp

Der ESP-IDF-v5.4-Prototyp verwendet einen angepassten Bootloader und eine
Factory-Partition für den Launcher sowie einen 8-MiB-App-Slot. Nur reine
ESP32-S3-App-Images mit dem Projektnamen `sticky_profile_v1` werden angenommen.
Die Kennzeichnung ist eine Kompatibilitätsdeklaration, keine Sicherheitsprüfung:
Nur vertrauenswürdige Firmware verwenden, die sich an das Profil hält.
Vollständige Flash-Images und unmarkierte Apps werden abgelehnt. Die derzeit
einzige Beispiel-Firmware ist `example/firmware`; sie meldet sich auf der
seriellen Konsole und schläft wiederholt für 30 Sekunden, ohne den Bildschirm
neu zu zeichnen.

Die experimentellen, nicht am Gerät getesteten Builds liegen im Repository:

- [Launcher-Komplettimage](firmware/experimental/sticky-launcher-merged.bin):
  enthält Bootloader, Partitionstabelle und Launcher; Flash-Offset `0x0`.
- [Beispiel-Firmware](firmware/experimental/sticky-profile-v1.bin): direkt nach
  `/firmware` auf der SD-Karte kopieren, **nicht** als Komplettimage flashen.

Die Firmware-Binaries enthalten Komponenten aus ESP-IDF und der Xtensa-Toolchain.
Lizenztexte liegen unter [`firmware/experimental/licenses`](firmware/experimental/licenses)
und [`components/SEEED-LICENSE`](components/SEEED-LICENSE).

Das Profil verlangt ESP-IDF v5.4, die Partitionstabelle des Launchers, einen
normalen Deep-Sleep-Bootpfad und `CONFIG_BOOTLOADER_CUSTOM_RESERVE_RTC=y` mit
`CONFIG_BOOTLOADER_CUSTOM_RESERVE_RTC_SIZE=0x8`; die Option
`CONFIG_BOOTLOADER_CUSTOM_RESERVE_RTC_IN_CRC` bleibt ausgeschaltet. Der
Projektnamen-Eintrag entsteht beim Build durch `project(sticky_profile_v1)` in
der Projekt-`CMakeLists.txt`. Firmware darf Bootloader, Partitionstabelle,
Launcher und den reservierten RTC-Bereich nicht verändern oder ihre eigene
OTA-Partition überschreiben. App-spezifische Daten können in der Partition
`storage` abgelegt werden. Eine einfache Namensprüfung kann diese Anforderungen
nicht beweisen.

Geplante Verwendung nach Hardwareprüfung:

1. Daten auf Flash und SD-Karte sichern. Die Erstinstallation ersetzt Bootloader,
   Partitionstabelle und Firmware. Secure Boot oder Flash-Verschlüsselung
   können eine andere Vorgehensweise erfordern; keine eFuses ändern.
2. Entweder das obige Launcher-Komplettimage an Offset `0x0` flashen oder
   [ESP-IDF v5.4 einrichten](https://docs.espressif.com/projects/esp-idf/en/v5.4/esp32s3/get-started/)
   und im Repository `idf.py merge-bin` ausführen. Anschließend Bootloader,
   Partitionstabelle und Launcher mit `idf.py -p PORT flash` installieren.
   `build/merged-binary.bin` enthält alternativ alle drei Komponenten und wird
   an Offset `0x0` geflasht.
3. Auf der FAT-formatierten SD-Karte den Ordner `/firmware` anlegen und die
   obige Beispiel-Firmware hineinkopieren. Alternativ das Beispiel mit
   `idf.py -C example/firmware build` bauen und
   `example/firmware/build/sticky_profile_v1.bin` in `/firmware` ablegen.
   **Nicht** `idf.py flash` im Beispielprojekt ausführen: Dessen Bootloader
   und Partitionstabelle würden den Launcher überschreiben.
4. Karte einsetzen, im Menü mit UP/DOWN auswählen und mit OK bestätigen.
   Die vorherige App im Firmware-Slot wird ersetzt; bei Abbruch oder
   Stromausfall kann sie beschädigt sein. Der Launcher selbst soll erhalten
   bleiben, solange Bootloader und Launcher-Partition intakt sind.

Beim ersten Start oder bei fehlender Karte zeigt das Menü einen Fehler und
bietet mit OK einen erneuten Versuch an. Die Suche ist auf 128 Dateien
begrenzt; darüber hinaus wird ein Fehler angezeigt. Unterordner werden nicht
durchsucht. Lange Namen werden in der Liste gekürzt; nicht darstellbare Zeichen
erscheinen als `?`. Der Launcher startet die
installierte App über einen einmaligen Software-Neustart. Nach externem Reset
und Einschalten wählt der Bootloader den Launcher, nach Deep Sleep der
kooperativen App erneut die App. Diese Abläufe sind noch nicht am Gerät geprüft.
Das Zurückspielen des vollständigen
[offiziellen Images](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky/blob/main/firmware/README.md)
per USB entfernt den Launcher wieder.

### Flash-Layout

| Bereich | Anfang | Ende exklusiv | Nutzung |
| --- | ---: | ---: | --- |
| Bootloader und Partitionstabelle | `0x000000` | `0x009000` | Bootpfad und Tabelle |
| `nvs` | `0x009000` | `0x00f000` | Gemeinsame NVS-Daten |
| `phy_init` | `0x00f000` | `0x010000` | PHY-Daten |
| `launcher` | `0x010000` | `0x210000` | Factory-App |
| `firmware` | `0x210000` | `0xa10000` | Ein 8-MiB-App-Slot |
| `storage` | `0xa10000` | `0xe10000` | Gemeinsame SPIFFS-Datenpartition |

Der übrige Flash bleibt unzugeordnet. Beim Wechsel der App werden `nvs` und
`storage` nicht automatisch gelöscht oder voneinander isoliert. Die
Initialinstallation ersetzt ein eventuell vorhandenes Partitionslayout; alte
Daten können dadurch unzugänglich oder beschädigt werden.

### Tests

Die plattformunabhängigen Boot- und Profilprüfungen lassen sich im
Repository-Verzeichnis mit einem C-Compiler ausführen:

```sh
mkdir -p build-host
cc -std=c11 -Wall -Wextra -Werror -I common tests/test_policy.c -o build-host/test_policy
./build-host/test_policy
```

Optional prüft `./build-host/test_policy PFAD/ZUM/OFFIZIELLEN-IMAGE.bin
example/firmware/build/sticky_profile_v1.bin`, dass ein vollständiges
Hersteller-Image abgelehnt und das gebaute Beispiel angenommen wird. Das erste
Argument muss ein inkompatibles Image sein.

Diese Tests ersetzen keinen ESP-IDF-Build oder Hardwaretest. Für den
Hardwaretest sind insbesondere leere/fehlende SD-Karten, ungültige und zu
große Images, Abbruch beim Schreiben, beide Reset-Arten und wiederholtes
Deep-Sleep-Aufwachen zu prüfen. Am Gerät wurde bislang nichts geflasht.

Die Seeed-Displaykomponente und die Schrift stammen aus
[`OSHW-reTerminal-Sticky`](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky)
Commit `7b47ebec7148d90cd5e2374e9a30e41ecc1e879d`. Die MIT-Lizenz liegt unter
`components/SEEED-LICENSE`.

## Technische Grenzen

Der Sticky besitzt einen ESP32-S3 mit 32 MiB Flash. Der ROM-Bootloader lädt den
veränderlichen Bootloader vom Flash-Offset `0x0`. Ein vollständiges
Firmware-Image, das ab `0x0` geflasht wird, überschreibt daher auch den
Launcher-Bootpfad. Eine beliebige Firmware kann zudem selbst Flash-Bereiche
beschreiben oder ihr Bootverhalten ändern. Ein auf demselben Chip laufender
Launcher ist keine Sandbox und kann seine eigene Wiederherstellung nicht
gegenüber beliebiger Firmware garantieren.

Der Launcher soll deshalb nur konkret geprüfte, kooperative Firmware-Profile
zulassen. Die Endung `.bin` oder ein gültiger Image-Header allein reichen
nicht aus, um die Kompatibilität zu bestimmen. Insbesondere können feste
Partitionsadressen, Ressourcenpartitionen, OTA und Deep Sleep eine Rolle
spielen.

## Untersuchte Firmware

### Offizielle Firmware 1.2.0

Das [offizielle Image](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky/blob/main/firmware/README.md)
ist ein vollständiges Image für Offset `0x0`, kein einzelnes App-Image. Der
Download wurde anhand der vom Hersteller veröffentlichten SHA-256-Prüfsumme
überprüft. Seine Partitionstabelle enthält:

| Partition | Anfang | Ende, exklusiv | Größe |
| --- | ---: | ---: | ---: |
| nvs | `0x009000` | `0x086000` | `0x07d000` |
| otadata | `0x086000` | `0x088000` | `0x002000` |
| phy_init | `0x088000` | `0x089000` | `0x001000` |
| app0 | `0x090000` | `0x690000` | `0x600000` |
| app1 | `0x690000` | `0xc90000` | `0x600000` |
| sys_storage | `0xc90000` | `0x15c0000` | `0x930000` |
| usr_storage | `0x15c0000` | `0x1fc0000` | `0xa00000` |
| coredump | `0x1fc0000` | `0x2000000` | `0x040000` |

Die Tabelle belegt den Flash bis zum Ende. Im heruntergeladenen Image ist
`app1` zwar unbeschrieben; daraus folgt aber nicht, dass die laufende Firmware
diesen OTA-Slot nicht verwendet. Eine Änderung der Tabelle oder Wiederverwendung
dieses Bereichs könnte den Launcher oder Firmware-Funktionen beschädigen und
ist nicht als kompatibel nachgewiesen. Das vollständige Image darf nicht
unverändert geflasht werden, wenn der Launcher erhalten bleiben soll.

### Sticky Playground

Für keine Playground-Firmware ist die Kompatibilität mit diesem Launcher
bestätigt. Die Playground-Angabe „kompatibel mit reTerminal Sticky“ bezieht
sich auf das Gerät, nicht auf das Launcher-Profil.

- [Sticky 2048 v2.0.0](https://github.com/Seeed-Projects/reterminal-sticky-playground-registry/blob/main/firmwares/sticky-2048/firmware/2.0.0/manifest.json)
  ist ein Komplettimage für `0x0`. Das ESP-IDF-Projekt könnte für eine spätere
  Anpassung untersucht werden; ein kompatibler Build ist nicht nachgewiesen.
- [CrossPoint Reader v2.0.0](https://github.com/Seeed-Projects/reterminal-sticky-playground-registry/blob/main/firmwares/crosspoint/firmware/2.0.0/manifest.json)
  verwendet einen eigenen Bootloader, eine eigene Partitionstabelle und eine
  separate App. Das Paket ist kein Launcher-Profil.
- [CrossNext for Sticky v2.2.7](https://github.com/Seeed-Projects/reterminal-sticky-playground-registry/blob/main/firmwares/crossnext-sticky/firmware/2.2.7/manifest.json)
  ist ein Factory-Image für `0x0`; es würde beim regulären Flashen den Launcher
  ersetzen.

Auch bei separat verfügbaren App-Binaries sind Projektkennung, Partitionen,
RTC-Nutzung, Deep Sleep und Flash-Schreibverhalten vor einer Freigabe zu prüfen.

### Community-Beispiel

[RyanMercerOS](https://github.com/ryancarlmercer/reTerminal-Sticky) dokumentiert
ein Arduino-Build mit `default_8MB` und 3-MiB-App-Slots. Die zugehörige
[Arduino-Partitionstabelle](https://github.com/espressif/arduino-esp32/blob/4.0.0/tools/partitions/default_8MB.csv)
enthält zwei App-Slots und eine SPIFFS-Partition. Dass der rechnerisch
verbleibende Platz in 32 MiB Flash für einen Launcher verwendbar ist, belegt
noch nicht, dass die Firmware die veränderte Partitionstabelle, den Bootpfad
und den Flash-Inhalt respektiert. Dieses Beispiel ist daher ebenfalls nicht
freigegeben.

## Noch zu prüfen

- E-Paper, Tasten, SD-Karte und das gemeinsame SPI-Verhalten am Gerät testen.
- Erstinstallation, App-Start, Reset, Power-on, Deep Sleep, Fehlerfälle und
  unterbrochene Schreibvorgänge am Gerät einschließlich USB-Recovery prüfen.
- Weitere Firmware-Profile anhand ihrer Flash-Zugriffe, Ressourcen und
  Bootanforderungen separat analysieren und testen.

Weitere Referenzen: [Seeed-Hardware und ESP-IDF-Beispiele](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky),
[ESP32-S3-Startablauf](https://documentation.espressif.com/projects/esp-idf/en/latest/esp32s3/api-guides/startup.html)
und [ESP-IDF-Custom-Bootloader](https://github.com/espressif/esp-idf/tree/v5.4/examples/custom_bootloader).
