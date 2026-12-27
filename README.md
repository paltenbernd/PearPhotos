# Pear Photos

Pear Photos ist eine Foto-App für KDE Plasma im Stil von **Apple Fotos**. Sie ist in Qt 6 und C++
geschrieben und wird mit qmake gebaut. Die App zeigt Fotos und Videos aus drei Arten von Quellen in einer
gemeinsamen Mediathek. Fotos und Videos lassen sich von iCloud zur Nextcloud **verschieben**; dabei bleibt
das Erstellungsdatum erhalten. Eine abgespeckte Fassung läuft auch im Browser (siehe
[Web-Version](#web-version-webassembly)).

## Drei Arten von Quellen

Die drei Arten sind streng getrennt; in den Einstellungen gibt es für jede einen eigenen Knopf.

| | Nextcloud (online) | Lokaler Nextcloud-Ordner | iCloud |
| --- | --- | --- | --- |
| Was es ist | Ordner einer Nextcloud, Zugriff über das Netz (WebDAV) | ein Ordner auf diesem Rechner, den der Nextcloud-Desktop-Client synchronisiert | die iCloud-Fotomediathek |
| Kontodaten | ja: Login Flow oder App-Passwort (verschlüsselt gespeichert) | **keine**: es ist nur ein Ordner im Dateisystem | ja: Apple-ID, Passwort, Bestätigungscode |
| Netzzugriff | ja | **nie** | ja |
| Ordner | einer oder mehrere, mit Unterordnern; ausgewählt nach dem Verbinden, die gewählten stehen in der Kontenliste | genau der gewählte Ordner, mit Unterordnern | – |
| Favoriten | Ordner `Favorites` im Fotoordner | Ordner `Favorites` im Fotoordner | ja (`isFavorite`) |
| Löschen | in den Nextcloud-Papierkorb | in den Papierkorb des Desktops; der Desktop-Client löscht dann auf dem Server | nach „Zuletzt gelöscht“ |
| Zuletzt gelöscht | Nextcloud-Papierkorb, wiederherstellbar | – (Papierkorb des Desktops) | wiederherstellbar |

Ein Ordner, den der Desktop-Client spiegelt, sollte als **lokaler Ordner** eingebunden werden, nicht
zusätzlich online – sonst erscheinen die Fotos doppelt.

Autor: Peter Altenbernd <peter.altenbernd@h-da.de>
Lizenz: GPL-3.0-or-later (siehe `packaging/debian/copyright`)

## Funktionen

- **Aufbau wie bei Apple:** Seitenleiste | Mediathek bzw. Großansicht.
  - Die Seitenleiste zeigt „Mediathek“, „Favoriten“, „Videos“ und „Zuletzt gelöscht“, darunter die
    Online-Konten (iCloud mit „iCloud-Fotos“, Nextcloud mit jedem gewählten Ordner) und unter
    „Lokale Nextcloud-Ordner“ die lokalen Ordner, jeweils mit Anzahl.
  - Oben in der Mediathek: Titel mit dem Datum des sichtbaren Bereichs, der Umschalter
    **„Jahre | Monate | Alle Fotos“** und die Knöpfe für die Auswahl.
  - **Jahre** und **Monate** zeigen große Kacheln mit einem Titelfoto (ein Favorit, sonst ein Foto aus
    der Mitte des Zeitraums). Ein Klick führt eine Stufe tiefer, bis zu den Fotos.
  - **Alle Fotos** ist ein quadratisches Raster wie bei Apple: Favoriten mit Herz, Videos mit Länge,
    Auswahl mit blauem Rahmen und Häkchen. Die Kachelgröße ändert der Schieberegler oder Strg+Mausrad.
    Beim Start sind die neuesten Fotos zu sehen. Die Länge eines Videos liest Pear Photos aus dem
    Filmkopf der Datei (MP4/MOV), bei Nextcloud und iCloud online mit wenigen Bereichsanfragen, ohne das
    Video zu laden; die Angabe aus der iCloud-Liste wird nicht benutzt.
- **Großansicht** (eine Seite im Fenster): Doppelklick oder Enter öffnet ein Foto oder Video.
  - ← / → blättern, Esc führt zurück, Leertaste spielt ein Video ab oder hält es an.
  - Doppelklick zeigt die echte Größe, Strg+Mausrad zoomt, Ziehen verschiebt.
  - Info-Bereich (Taste I): Dateiname, Aufnahmedatum, Größe, Abmessungen, Quelle, Datei auf diesem Rechner.
- **Duplikate:** Das Album „Duplikate“ zeigt Fotos und Videos, die mehrfach vorhanden sind, z. B.
  das Original in iCloud und seine Kopie in der Nextcloud. Zwei Schritte:
  1. Kandidaten aus dem Index: Nachbarn in der Zeitleiste (Aufnahmezeit höchstens 2 Sekunden
     auseinander, gleiche Art) mit gleicher Dateigröße, gleichem Namen ohne Endung (HEIC/JPEG;
     „Bild (1)“ und „Bild (2)“ gelten als verschieden) oder bei Videos gleicher Länge.
  2. Fotos zählen nur, wenn auch die Bilder gleich sind: Pear Photos vergleicht im Hintergrund die
     Fingerabdrücke der Vorschaubilder (wie bei „Ausgewählte vergleichen“, unabhängig von der
     Auflösung). Fotos mit gleichem Namen und falschem Datum (z. B. dem Kopierdatum) erscheinen
     daher nicht. Bis der Vergleich fertig ist, erscheinen Kandidaten noch nicht im Album.
  „Zusammenführen“ behält je Gruppe die beste Kopie (meiste Pixel, dann die in der Nextcloud, dann
  die größte Datei, dann ohne „(1)“) und verschiebt die anderen nach „Zuletzt gelöscht“ bzw. in den
  Nextcloud-Papierkorb.
- **Rückgängig** (Knopf unten in der Seitenleiste oder Strg+Z): nimmt die letzten Änderungen
  zurück, bis zu 20 Schritte, solange Pear Photos läuft – Verschieben aus iCloud (die Kopie kommt in
  den Nextcloud-Papierkorb, das Original zurück aus „Zuletzt gelöscht“; eine schon vorher vorhandene
  gleiche Kopie bleibt), Import (die Kopien kommen in den Papierkorb, die Dateien auf der Festplatte
  bleiben unberührt), Löschen und Zusammenführen (zurück aus „Zuletzt gelöscht“, dem
  Nextcloud-Papierkorb bzw. dem Papierkorb des Desktops), Favoriten sowie Datum und Uhrzeit. Der
  Tooltip des Knopfs nennt, was zurückgenommen würde.
- **Datum und Uhrzeit ändern** (Kontextmenü, nur Nextcloud-Medien): Das Datum wird in die Datei
  geschrieben, wie Kameras es tun – bei Fotos die EXIF-Daten (Aufnahme, Digitalisierung, Änderung
  und deren Zeitzonen, an Ort und Stelle; ein JPEG ohne EXIF bekommt einen kleinen EXIF-Block), bei
  MP4/MOV-Videos die Zeiten im Filmkopf und das QuickTime-Erstellungsdatum. Dazu wird die Dateizeit
  gesetzt (online zusätzlich `nc:creation_time`). So zeigen Nextcloud, Fossify Gallery usw. das neue
  Datum. Online wird die Datei neu hochgeladen; Nextcloud behält die vorige Version. Bei mehreren
  Medien gibt man das Datum des frühesten an, die anderen werden um denselben Betrag verschoben.
  Liegt eine Datei in `<Jahr>/<Monat>` oder `Apple/<Jahr>/<Monat>`, wandert sie in den Ordner des
  neuen Monats; Dateien in `Favorites` und anderen Ordnern (z. B. denen des Telefons) bleiben, wo sie
  sind. Leer gewordene Ordner werden nicht gelöscht.
- **Ausgewählte vergleichen** (Knopf mit den zwei Bildern oder Kontextmenü): vergleicht die
  ausgewählten Medien paarweise und genau. Fotos werden dafür geladen und verkleinert; verglichen
  wird ein Wahrnehmungs-Hash und das Graubild, so dass dasselbe Foto auch in anderer Auflösung,
  anderem Format (HEIC/JPEG) oder stärkerer Kompression erkannt wird. Videos werden ganz geladen;
  verglichen werden Länge und je ein Bild bei 20, 50 und 80 %. Weil das aufwendig ist, ist die
  Auswahl auf 100 Punkte begrenzt: ein Foto zählt 1 Punkt, ein Video 8 Punkte plus 1 je 100 MB.
  Danach sind die Kopien ausgewählt (die beste bleibt frei) und lassen sich mit Entf löschen.
- **Nach weiteren Duplikaten suchen (langwierig)** (Kontextmenü von „Duplikate“ in der Seitenleiste
  oder in der Ansicht „Duplikate“, nur Nextcloud-Medien, online und lokal): vergleicht wie
  „Ausgewählte vergleichen“ genau und paarweise, vom ältesten Medium an in Fenstern zu 50 Medien,
  die in Schritten von 10 weiterwandern (Medien 1–50, 11–60, 21–70 … bis zum Ende). So werden auch
  Kopien gefunden, deren Datum stark abweicht (z. B. das Kopierdatum), solange höchstens etwa 40–49
  Medien dazwischen liegen. Vorher nennt eine Rückfrage, wie viele Medien noch nicht untersucht sind
  und wie viele dafür höchstens geladen werden.
  - Untersuchte Bereiche werden im Index gemerkt (je Medium und Dateiversion); die Meldung am Ende nennt, wie viele Medien untersucht sind. Eine angehaltene
    Suche (Knopf neben dem Fortschrittsbalken) geht beim nächsten Mal dort weiter. Kommt ein neues
    Medium dazu oder ändert sich eine Datei, werden beim nächsten Suchlauf nur die Fenster um sie
    herum erneut untersucht, also die 50 Medien davor und dahinter.
  - Erst die Metadaten, dann die Bilder: Zuerst werden die Metadaten der Fotos verglichen –
    Aufnahmezeit (EXIF), Kamerahersteller und Seitenverhältnis. Ein Nextcloud-Server ab Version 28
    liefert sie beim Einlesen der Bibliothek ohnehin mit (`nc:metadata-photos-*`); sonst liest Pear
    Photos die ersten 128 KB einer JPEG-Datei (online eine kleine Bereichsanfrage). Weichen sie ab, ist
    das Paar erledigt, ohne dass ein Bild geladen wird. Es zählt nur, was eine Kopie behält, und nur, wenn
    es bei beiden bekannt ist: Aufnahmezeiten, die sich um mehr als 2 Sekunden unterscheiden (ganze
    Stunden zählen als Zeitzonen-Unterschied), verschiedene Hersteller, andere Proportionen (auch um
    90° gedreht). Fehlen die Daten (z. B. eine über einen Messenger verschickte Kopie), entscheiden die
    Bilder.
  - Nur bei Verdacht die Bilder: Fotos, die schon auf diesem Rechner vorliegen (Fingerabdruck im
    Index, Vorschaubild im Cache der Kachelansicht, Datei eines lokalen Ordners), werden locker darüber
    verglichen; sonst wird das Original einmal geladen. Vorschaubilder vom Nextcloud-Server werden
    bewusst nicht angefordert: Der Server erzeugt sie erst auf Anfrage, was oft länger dauert als der
    Download. Nur für Paare, die dann noch gleich sein könnten, werden die Originale genau verglichen.
    Bei Videos entscheidet zuerst die Länge (bei Bedarf mit wenigen Bereichsanfragen aus dem Filmkopf
    gelesen); nur Videos etwa gleicher Länge werden vollständig geladen.
  - Jedes Paar wird pro Suchlauf nur einmal verglichen, obwohl sich die Fenster überlappen (bei 60
    Medien 1670 statt 2450 Vergleiche).
  - Vorschau- und genaue Fingerabdrücke werden im Index gespeichert. Jede Datei wird daher höchstens
    einmal geladen; auch „Ausgewählte vergleichen“ nutzt die genauen.
  - Eine Datei, die sich laden, aber nicht lesen lässt, wird beim nächsten Suchlauf erneut versucht;
    nach zwei vergeblichen Läufen überspringt die Suche sie, bis sich die Datei ändert. Sonst blieben die
    Fenster um sie herum offen und würden bei jedem Lauf erneut untersucht. Scheitert dagegen das Laden
    (Server nicht erreichbar, Netz weg), zählt das nicht gegen die Datei; nach 5 solchen Dateien in Folge
    hält die Suche an und macht beim nächsten Mal dort weiter.
  - Ändert sich das Datum eines Mediums (z. B. weil Nextcloud die Aufnahmezeit erst später ermittelt),
    rückt es an eine andere Stelle der Reihenfolge und gilt dort als neu: Nur die Fenster um seine neue
    Position werden einmal nachuntersucht.
  - Andere Aufträge (Verschieben, Löschen, Favoriten …) gehen vor; die Suche läuft danach weiter.
  - Gefundene Paare erscheinen unter „Duplikate“ und lassen sich wie die anderen zusammenführen.
- **Favoriten** (Taste „.“), **Löschen** (Entf) nach „Zuletzt gelöscht“ und **Wiederherstellen**.
  Bei Nextcloud (online und lokal) ist ein Favorit eine Datei im Ordner `Favorites` direkt im
  Fotoordner, z. B. `Fotos/Favorites/IMG_0001.jpg`. So zeigt jede Galerie-App (z. B. Fossify Gallery
  auf dem Telefon) dieselben Favoriten als Album, und eine Datei, die du dort nach `Favorites`
  verschiebst, ist auch in Pear Photos ein Favorit. Gibt es den Ordner schon in anderer Schreibweise
  (z. B. `favorites`), wird dieser verwendet. Der Nextcloud-Stern (`oc:favorite`) wird nicht verwendet.
  - **Favorit setzen** verschiebt die Datei nach `Favorites`; Pear Photos merkt sich den alten Platz.
  - **Favorit entfernen** verschiebt sie zurück: an den gemerkten Platz; sonst (z. B. von Fossify
    nach `Favorites` gelegt) Medien aus iCloud und iPhone-Fotos (Kamerahersteller „Apple“) nach
    `Apple/<Jahr>/<Monat>`; alles andere oben in den Fotoordner, wo das Telefon es wieder einsortiert.
- **Zur Nextcloud verschieben:** über die Wolke mit Pfeil, das Kontextmenü, die Großansicht oder per
  Drag & Drop der Auswahl auf einen Ordner der Seitenleiste. Ziel kann ein Online-Ordner oder ein
  lokaler Nextcloud-Ordner sein; das Menü zeigt beide getrennt an.
- **Eigenschaften** (Kontextmenü eines einzelnen Mediums im Raster oder in der Großansicht): ein Dialog
  mit Name, Aufnahmedatum, Größe, Abmessungen (bei Fotos mit Megapixeln), Länge (bei Videos), Dateityp
  und **Aufnahmeort**. Den Ort liest Pear Photos aus der Datei selbst: bei Fotos aus den GPS-Daten im
  EXIF, bei Videos aus dem ISO-6709-Eintrag, den Telefone schreiben (dafür braucht es `ffprobe`). Liegt
  die Datei nur online (iCloud, Nextcloud online), wird sie dafür einmal in den Zwischenspeicher
  geladen; Videos über 300 MB werden dafür nicht geladen. Ein Link öffnet den Ort auf OpenStreetMap.
  An der Datei ändert sich nichts.
- **Dia-Show** (Knopf oben im Raster und in der Großansicht, auch im Kontextmenü der Großansicht):
  Vor dem Start wählst du die Richtung – vorwärts (neuere Medien) oder rückwärts (ältere) – und ob sie
  automatisch läuft (3, 5, 10 oder 20 Sekunden je Foto) oder manuell mit den Pfeiltasten. Die Wahl
  bleibt gespeichert. Die Show beginnt beim gezeigten bzw. ausgewählten Medium (sonst am Anfang bzw.
  Ende der Liste) und füllt den Bildschirm im selben Fenster.
  - → (auch ↓, Bild ↓) geht in der gewählten Richtung weiter, ← (↑, Bild ↑) zurück. Dasselbe geht
    mit den Knöpfen ‹ › unten, auch in der automatischen Show (für Ungeduldige); dort gibt es
    außerdem einen Pause-Knopf, und ✕ beendet die Show. Die Knöpfe erscheinen, sobald sich die Maus
    bewegt, und verschwinden nach zwei Sekunden mit dem Mauszeiger.
  - Automatisch: Leertaste pausiert und setzt fort. Videos laufen ganz durch, dann geht es weiter.
    Nach dem letzten Medium endet die Show.
  - Manuell: Leertaste geht ebenfalls weiter.
  - Esc beendet die Show; du landest genau dort, wo du sie gestartet hast: in der Großansicht beim
    Startmedium, in der Übersicht mit derselben Auswahl an derselben Scrollposition (auch wenn das
    Fenster das Vollbild erst einen Moment später verlässt).
  - Während der Show sind die anderen Tastenkürzel (z. B. Entf) abgeschaltet.
- **Importieren** von der Festplatte (Strg+Umschalt+I, Knopf oder Dateien ins Raster bzw. auf einen
  Ordner ziehen) und **Exportieren** auf die Festplatte (Strg+Umschalt+E).
- **Darstellungsgröße** wie in Pear Calendar, Pear Remind und Pear Notes: Strg++ (auch Strg+=), Strg+−,
  Strg+0 oder „A−“/„A+“ unten in der Seitenleiste. 10-%-Schritte von −50 % bis +100 %; Schrift und
  Kacheln wachsen mit. Die Größe bleibt gespeichert.
- **Nur ein Fenster:** Ein zweiter Start holt das vorhandene Fenster nach vorn. Schließt du das Fenster,
  endet das Programm. Einstellungen und Großansicht sind Seiten im Fenster.
- **Sprache:** Die App folgt der Sprache des Desktops. Englisch steht im Quelltext, Deutsch liegt als
  Übersetzung bei.

## Verschieben und Importieren: was mit den Dateien passiert

- **Zielordner:** Medien aus iCloud kommen nach `<Ordner>/Apple/<Jahr>/<Monat>`, z. B.
  `Photos/Apple/2024/05/IMG_1234.JPG`, getrennt von den Ordnern, in die das Telefon seine eigenen
  Fotos einsortiert. Jahr und Monat richten sich nach dem Aufnahmedatum. Favoriten landen stattdessen
  in `<Ordner>/Favorites/`. Importe von der Festplatte kommen nach `<Ordner>/<Jahr>/<Monat>`.
- **Umwandlung:** HEIC wird zu **JPEG** (Qualität 92). Der EXIF-Block (Aufnahmedatum, Kamera, Ort) und das
  Farbprofil (Display P3) werden übernommen; die Drehung steckt danach in den Pixeln, deshalb wird das
  EXIF-Feld „Orientation“ auf 1 gesetzt. Videos werden zu **MP4 mit H.264/AAC** (ffmpeg). Ist ein Video
  schon H.264, wird es nur umverpackt, nicht neu kodiert. JPEG, PNG usw. bleiben Byte für Byte gleich.
- **Live Photos:** Nur das Standbild wird übertragen, das kurze Video entfällt.
- **Bearbeitete iCloud-Fotos:** Übertragen wird die bearbeitete Fassung, also das, was du in Fotos siehst.
- **Erstellungsdatum:** bleibt erhalten
  1. **in der Datei:** EXIF `DateTimeOriginal` bzw. `creation_time` im MP4 (bei allen Zielen),
  2. **als Änderungszeit der Datei:** online per `X-OC-MTime`, im lokalen Ordner als Dateizeit (die
     übernimmt der Desktop-Client beim Hochladen),
  3. **online zusätzlich in den Eigenschaften auf dem Server:** `nc:creation_time` (per `X-OC-CTime` und
     zusätzlich per `PROPPATCH`, weil ältere Server den Header nicht auswerten). Beim lokalen Ordner kann
     Pear Photos ohne Kontodaten nichts auf dem Server setzen; dort trägt der Desktop-Client die Datei
     mit der Dateizeit ein.
- **Gleicher Name im Ziel:** Ist der Inhalt identisch (SHA-1), wird nichts doppelt abgelegt. Sonst bekommt
  die neue Datei den Namen `IMG_1234 (1).JPG`. Pear Photos überschreibt nie.
- **Wenige Anfragen online:** Innerhalb eines Auftrags listet Pear Photos jeden Zielordner nur einmal
  und prüft jede Ordnerebene nur einmal, statt für jede Datei neu (bei vier Fotos in einen Monat: 10
  statt 28 `PROPFIND`). Hochgeladen wird mit `If-None-Match: *`: Hat jemand anderes inzwischen eine
  Datei gleichen Namens abgelegt (z. B. das Handy), lehnt der Server ab, Pear Photos listet den Ordner
  neu und vergibt einen anderen Namen. Pro Datei bleiben das Hochladen, das Setzen des
  Erstellungsdatums und die Prüfung der Größe auf dem Server.
- **Original:** Erst wenn die Kopie geprüft ist (online: Größe auf dem Server; lokal: die geschriebene
  Datei), kommt das Original weg – nie endgültig: Bei iCloud setzt Pear Photos nur das Feld
  `isDeleted`, genau wie das Löschen auf dem iPhone (Apple entfernt das Foto nach 30 Tagen). Online
  landet eine Datei im **Papierkorb der Nextcloud**, aus einem lokalen Ordner im **Papierkorb des
  Desktops**.
- **Innerhalb eines Online-Kontos** wird auf dem Server verschoben (`MOVE`), **innerhalb eines lokalen
  Ordners** nur umbenannt; nichts wird neu geladen.

### HEIC-Fotos mit Tiefenkarte

Porträtfotos neuerer iPhones enthalten eine Tiefenkarte, die auf die HDR-Verstärkungskarte („tmap“)
verweist. Ältere libheif-Versionen (z. B. 1.17 in Ubuntu 24.04) kennen diese nicht und lehnen die ganze Datei ab („Non-existing depth image
referenced“). Pear Photos liest solche Dateien dann aus einer Kopie im Speicher, in der nur dieser
Verweis entschärft ist: Foto, Datum, Ort und die Umwandlung nach JPEG funktionieren, die Tiefenkarte
wird nicht benutzt. Die Datei selbst bleibt unverändert, auch beim Verschieben zur Nextcloud.

## Zwischenspeicher und Daten

- **Online-Nextcloud:** Vorschaubilder kommen vom Nextcloud-Vorschaudienst, Originale werden für die
  Großansicht bei Bedarf geladen.
- **Lokaler Ordner:** Vorschaubilder und Großansicht lesen die Dateien direkt. Beim Aktualisieren wird
  das Aufnahmedatum nur von neuen oder geänderten Dateien gelesen. Versteckte Dateien und Ordner (z. B.
  die `.sync_*.db` des Desktop-Clients) werden übersprungen.
- **Zwischenspeicher (minimal):** Vorschaubilder höchstens 300 MB, Originale für die Großansicht höchstens
  2 GB, beides unter `~/.cache/pearphotos/`. Der Index liegt in `~/.local/share/pearphotos/library.db`,
  die Einstellungen in `~/.config/pearphotos/pearphotos.conf`.

## Kompatibilität

Pear Photos verändert nichts, was Apple oder Nextcloud nicht interpretieren können:

- **Nextcloud online:** nur Standard-WebDAV (PUT, MKCOL, MOVE, DELETE in den Papierkorb, Wiederherstellen
  aus dem Papierkorb) und die Eigenschaft `nc:creation_time`, die auch die Web-Oberfläche und die
  Apps verwenden. Favoriten sind ein gewöhnlicher Ordner `Favorites`. Bestehende Dateien werden nie überschrieben oder umgewandelt.
- **Lokaler Ordner:** nur gewöhnliche Dateien in Unterordnern `Apple/<Jahr>/<Monat>`, `<Jahr>/<Monat>` und `Favorites`, Umbenennen und der
  Papierkorb des Desktops – also nichts, was der Desktop-Client nicht ohnehin synchronisiert.
- **iCloud:** nur die Felder `isFavorite` und `isDeleted` eines Fotos, also genau das, was „Favorit“ und
  „Löschen“ auf dem iPhone tun. Hat das iPhone das Foto zwischenzeitlich geändert, holt Pear Photos die
  neue Version und wiederholt die Änderung einmal.

## iCloud (inoffiziell)

Pear Photos greift so auf iCloud zu, wie es die Webseite icloud.com tut (übernommen aus Pear Notes):

- Anmeldung mit SRP an idmsa.apple.com. „Code anfordern“ (oder „Anmelden“) prüft Apple-ID und Passwort; Apple zeigt dann den Zwei-Faktor-Code auf den Apple-Geräten an. „Neuen Code anfordern“ schickt einen neuen Code, alternativ per SMS. Den Code eintragen und „Anmelden“ klicken.
- Danach `setup.icloud.com` und CloudKit, Container `com.apple.photos.cloud`, Zone `PrimarySync`.

**Wichtig:**

- **Inoffiziell.** Apple bietet dafür keine offizielle Schnittstelle. Wenn Apple etwas ändert, kann der
  Zugang ausfallen.
- **Ungetestet gegen Apple.** Gegen die echten Apple-Server konnte ich die App nicht testen. Die
  Unit-Tests prüfen Abfragen, Blättern, Ändern, Konflikte und Downloads gegen einen simulierten Server.
- **Erweiterter Datenschutz (ADP):** Ist er aktiv, musst du „Auf iCloud-Daten im Web zugreifen“ auf dem
  iPhone erlauben.
- **Neue Anmeldung:** Nach einigen Wochen verlangt Apple eine neue Anmeldung mit Code. Pear Photos meldet
  das unten in der Seitenleiste; du entfernst das Konto dann und fügst es neu hinzu.
- **Download-Adressen** von iCloud laufen nach einigen Stunden ab. Pear Photos holt dann automatisch
  neue.

## Passwörter

Die Zugangsdaten werden verschlüsselt gespeichert, wie in Pear Notes:

- **Nextcloud online:** das App-Passwort aus dem Login Flow v2 oder von Hand eingegeben
- **Lokaler Ordner:** nichts – es gibt keine Zugangsdaten
- **iCloud:** Passwort und Sitzung (Cookies, Vertrauens-Token)
- **Speicherort:** im Secret Service (KWallet, gnome-keyring), zusätzlich in einer AES-256-Datei unter
  `~/.config/pearphotos/`. Ihr Schlüssel ist an Rechner und Benutzer gebunden.

## Tastenkürzel

| Kürzel | Funktion |
| --- | --- |
| Doppelklick / Enter / Leertaste | Foto oder Video groß zeigen |
| ← / → | voriges / nächstes Objekt (Großansicht) |
| Esc | zurück zur Übersicht |
| Leertaste | Video abspielen / anhalten (Großansicht) |
| I | Info ein/aus (Großansicht) |
| . | Favorit ein/aus |
| Entf | nach „Zuletzt gelöscht“ |
| Strg+A | alles auswählen |
| Strg+Umschalt+I / E | Importieren / Exportieren |
| F5 / Strg+R | Jetzt aktualisieren |
| Strg++ / Strg+− / Strg+0 | Größer / kleiner / normal |
| → / ← (Dia-Show) | weiter / zurück in der gewählten Richtung |
| Leertaste (Dia-Show) | pausieren (automatisch) bzw. weiter (manuell) |
| Esc (Dia-Show) | Dia-Show beenden |
| Strg+Mausrad | Kachelgröße (Raster) bzw. Zoom (Großansicht) |

## Ordnerstruktur

```
build/          Build-Verzeichnis; hier landen das Programm und das .deb
PearPhotos.pro  qmake-Projekt (core, app, tests)
packaging/      .desktop, AppStream-MetaInfo, debian/*, build-deb.sh, build-dmg.sh,
                build-wasm.sh, nginx-pearphotos.conf, smoke-test-wasm.py, wasm/pearphotos-pre.js
README.md
resources/      Icon (SVG und PNG in allen Größen), resources.qrc
src/core        Bibliothek: Index, Nextcloud (WebDAV), lokale Ordner, iCloud Fotos, HEIC/Video-Umwandlung, Übertragungen;
                web/: Plattformschicht der Web-Version
src/app         Oberfläche (Qt Widgets, Qt Multimedia)
src/tests       Unit-Tests (Qt Test) mit Testdaten in src/tests/data
translations/   pearphotos_de.ts, pearphotos_en.ts (englische Pluralformen)
```

## Bauen

Benötigte Pakete unter Kubuntu 24.04 oder KDE neon:

```sh
sudo apt install g++ make pkg-config qt6-base-dev qt6-base-dev-tools qt6-l10n-tools qmake6 \
                 qt6-multimedia-dev libssl-dev libheif-dev libheif-plugin-libde265 ffmpeg \
                 libqt6sql6-sqlite qt6-qpa-plugins dpkg-dev
```

Bauen (das Programm landet in `build/pearphotos`):

```sh
cd build
qmake6 ../PearPhotos.pro
make -j$(nproc)
```

**Die Unit-Tests sind Teil des Builds.** Jedes Testprogramm läuft direkt nach dem Linken (ohne
Bildschirm, `QT_QPA_PLATFORM=offscreen`). Ein fehlschlagender Test lässt `make` scheitern.

- Die 15 Testprogramme decken Datenmodell, Index, Passwortspeicher, EXIF, HEIC→JPEG,
  Video→MP4 (mit echtem ffmpeg), Namensregeln, WebDAV-Client, iCloud-Fotos, Übertragungen (Ende-zu-Ende,
  auch in und aus lokalen Ordnern – dabei wird geprüft, dass kein einziger Netzzugriff stattfindet),
  Bibliotheks-Scan, Einzelinstanz, Icon und Paketdateien, Übersetzungen und Hauptfenster ab.
- Für Nextcloud und iCloud simulieren die Tests einen Server (WebDAV, Papierkorb, OCS, CloudKit).
- Ohne Tests bauen: `qmake6 CONFIG+=skip_tests ../PearPhotos.pro`.

## Debian-Paket

```sh
./packaging/build-deb.sh
sudo apt install ./build/pearphotos_1.0.0_amd64.deb
```

Das Skript baut das Programm in `build/` (bzw. bringt es auf den neuesten Stand, mit Unit-Tests) und legt das Paket ebenfalls in `build/` ab. `build/` ist im Projekt leer.

- **Installiert:** das Programm, die Icons in allen Größen, die Desktop-Datei (mit absolutem
  Icon-Pfad `/usr/share/icons/hicolor/256x256/apps/pearphotos.png`) und die AppStream-MetaInfo
  unter `/usr/share/metainfo/de.hda.pearphotos.metainfo.xml` für Discover.
- **Abhängigkeiten** ermittelt `dpkg-shlibdeps`; dazu kommen `ffmpeg` (Videos) und
  `libheif-plugin-libde265` (HEIC). Empfohlen: `gstreamer1.0-libav` für die Videowiedergabe von
  HEVC-Videos des iPhones.

## macOS

Pear Photos lässt sich auch auf dem Mac bauen (macOS 12 oder neuer, Apple Silicon oder Intel).

1. Xcode-Kommandozeilenwerkzeuge: `xcode-select --install`
2. Qt 6 für macOS mit dem Qt Online Installer (inklusive Qt Multimedia und Qt Creator).
3. Homebrew (https://brew.sh), dann: `brew install libheif openssl@3 ffmpeg`
4. `PearPhotos.pro` in Qt Creator öffnen und bauen – oder `./packaging/build-dmg.sh`; das legt
   `build/Pear Photos.app` und `build/PearPhotos.dmg` an (gebaut wird in `build/macos`, damit sich
   Linux- und Mac-Build im selben, z. B. per Nextcloud synchronisierten Ordner nicht stören; Qt- und Homebrew-Bibliotheken
   eingepackt, ffmpeg wird aus Homebrew benutzt).

Unterschiede zu Linux: Passwörter liegen im Schlüsselbund von macOS (Keychain) statt im
Secret Service, der Schlüssel der verschlüsselten Datei kommt von der Hardware-UUID, gelöschte
Dateien lokaler Ordner kommen in den Papierkorb des Finders. Die Tastenkürzel nutzen ⌘ statt Strg.
`build-dmg.sh` legt das Multimedia-Plugin von Qt (`libdarwinmediaplugin.dylib`) selbst ins
Bundle, weil `macdeployqt` mancher Qt-Versionen (z. B. 6.4.0) es weglässt; ohne Plugin beendet Qt
die App beim Abspielen eines Videos. Fehlt es trotzdem, meldet Pear Photos das, statt abzustürzen.
**Videos auf dem Mac brauchen Qt 6.5 oder neuer (empfohlen: Qt 6.8 LTS).** Das AVFoundation-Backend
von Qt 6.4 stürzt auf aktuellem macOS ab, sobald es ein Videobild übergibt
(`AVFVideoRendererControl::copyPixelBufferFromLayer`), egal womit das Video angezeigt wird. Mit Qt 6.4
gebaut zeigt Pear Photos deshalb statt des Videos einen Hinweis; `build-dmg.sh` weist beim Bauen
darauf hin. Ab Qt 6.5 spielt Qt Videos auf dem Mac über sein FFmpeg-Backend; `build-dmg.sh` packt dessen
Plugin samt FFmpeg-Bibliotheken mit ins Bundle. Bauen mit einer bestimmten Qt-Version:
`QMAKE=~/Qt/6.8.3/macos/bin/qmake ./packaging/build-dmg.sh`.
Das Programm ist nicht signiert: beim ersten Start per Rechtsklick → „Öffnen“ starten. Die Tests
legen beim Bauen auf dem Mac zwei kleine Testbilder in den Papierkorb des Finders.

## Web-Version (WebAssembly)

Dieselben Quellen laufen auch im Browser, abgespeckt: **nur Nextcloud online**, kein iCloud und damit
kein Verschieben, kein lokaler Ordner. Alles andere ist da: Übersicht, Großansicht, Dia-Show,
Eigenschaften, Zoom, Favoriten, Löschen, „Zuletzt gelöscht“, Rückgängig, Datum und Uhrzeit ändern,
Duplikate (auch die ausführliche Suche), Import (Hochladen) und Export (Herunterladen).

Unterschiede zur Desktop-Version:

- **Ein Nextcloud-Server je Installation.** Der Browser darf nur mit der Adresse sprechen, von der die
  Seite kommt. Deshalb leitet nginx `…/pearphotos/nextcloud/` an die Nextcloud weiter (siehe
  `packaging/nginx-pearphotos.conf`). In den Einstellungen gibt es kein Server-Feld; angemeldet wird
  wie am Desktop über den Browser (Login Flow) oder mit Benutzer und App-Passwort.
- **Zugangsdaten:** Sie bleiben gespeichert, aber verschlüsselt: im `localStorage` der Seite, mit
  AES-GCM verschlüsselt. Den Schlüssel erzeugt die WebCrypto-API des Browsers als „nicht exportierbar“
  und legt ihn in der IndexedDB ab. Er lässt sich benutzen, aber nicht auslesen. Wie beim Schlüsselbund
  am Desktop gilt: Wer an diesem Browserprofil sitzt, ist angemeldet.
- **Zwischenspeicher:** Index, Einstellungen und Vorschaubilder (bis 150 MB) bleiben in der IndexedDB
  des Browsers, damit der nächste Start schnell ist. Gespeichert wird alle 30 Sekunden, nach jeder
  Übertragung und beim Verlassen der Seite. Originale für die Großansicht liegen nur im Speicher des Tabs
  (bis 400 MB).
- **HEIC:** Im Browser gibt es kein libheif. HEIC-Fotos zeigt Pear Photos deshalb als große Vorschau,
  die die Nextcloud erzeugt (dafür muss die Nextcloud HEIC-Vorschauen können). Beim Import werden
  Dateien unverändert hochgeladen; HEIC wird also nicht nach JPEG und Videos werden nicht nach MP4
  gewandelt (im Browser gibt es weder libheif noch ffmpeg). Die Nextcloud kann alles davon speichern.
- **Videos** spielt der Browser selbst ab, mit seinen eigenen Bedienelementen über der Videofläche:
  H.264 überall, HEVC (iPhone) in Safari und damit auf dem iPad. Auf iPad und iPhone startet ein Video
  erst nach einem Tippen auf „Abspielen“, so verlangt es der Browser. Die ausführliche
  Duplikatsuche lässt Videos aus (ohne ffmpeg gibt es keine Einzelbilder zum Vergleichen), und der
  Aufnahmeort von Videos ist unbekannt.
- **Import:** „Importieren …“ öffnet die Dateiauswahl des Browsers (mehrere Dateien auf einmal).
  **Export:** Jede Datei kommt als Download; der Browser fragt eventuell, ob die Seite mehrere Dateien
  herunterladen darf.
- **Bedienen mit dem Finger (iPad):** Tippen wählt ein Medium aus, erneutes Tippen hebt die Auswahl
  wieder auf, Doppeltippen öffnet es. Für mehrere Medien gibt es in „Alle Fotos“ den Knopf
  **„Auswählen“**: Danach nimmt jedes Tippen ein Medium in die Auswahl auf oder wieder heraus,
  „Fertig“ beendet das. **„Alle abwählen“** erscheint, sobald etwas ausgewählt ist. **Langes Drücken**
  (eine halbe Sekunde) öffnet das Kontextmenü – im Raster, in der Großansicht und in der Seitenleiste
  (z. B. auf „Duplikate“). Langes Drücken wirkt auch am Desktop mit Maus, Touchpad oder Touchscreen.
- Es gibt kein „Beenden“ und keine Einzelinstanz: Jeder Tab ist unabhängig. Das Fenster füllt die Seite.
- **Was gerade passiert:** Beim Lesen zeigt die Statuszeile unten links, wie viele Ordner und Dateien
  schon gelesen sind. Ein Klick auf die Statuszeile öffnet ein Protokoll aller Anfragen an die Server,
  mit Ergebnis und Dauer, und laufende Anfragen mit ihrer Wartezeit. Das gilt auch am Desktop. Im
  Browser stehen fehlgeschlagene Anfragen zusätzlich in der Konsole (F12).
- Fragen und Dialoge blockieren nicht. Das gilt auch am Desktop, denn es ist derselbe Code.

### Technik

- Qt für WebAssembly **mit Threads** (Qt 6.12.1 „WebAssembly (multi-threaded)“, Emscripten 5.0.5).
  Bibliotheks-Scan, Vorschaubilder, Großansicht und Übertragungen laufen wie am Desktop in eigenen
  Threads (Web Workers). Dort wartet ein synchroner `XMLHttpRequest` auf jede Antwort, ganz ohne
  Asyncify (`src/core/network/httpsession_wasm.cpp`). Downloads kommen stückweise (Range-Anfragen zu je
  16 MB). Threads brauchen „Cross-Origin Isolation“; die Header dafür setzt die nginx-Konfiguration.
- SQLite nutzt im Browser das normale VFS (die Sperren gelten innerhalb des Tabs) mit
  `journal_mode=DELETE`; übrig gebliebene Sperrdateien entfernt der Start.
- `packaging/wasm/pearphotos-pre.js` läuft vor dem Programmstart: Es bindet `/pearphotos` als
  IndexedDB-Dateisystem ein, lädt es und entschlüsselt die Zugangsdaten.
- `CONFIG+=web_ui` baut die Oberfläche der Web-Version am Desktop, zum Ausprobieren ohne Emscripten und
  für den Test `tst_webui` (Adresse der Nextcloud: Umgebungsvariable `PEARPHOTOS_NEXTCLOUD_URL`):

  ```bash
  mkdir -p build/web_ui && cd build/web_ui && qmake6 CONFIG+=web_ui ../../PearPhotos.pro && make -j"$(nproc)"
  ```

### Bauen

Voraussetzungen: Qt für WebAssembly mit Threads samt Qt Multimedia und das passende Desktop-Qt, z. B.
mit dem Qt Online Installer („WebAssembly (multi-threaded)“ und „Qt Multimedia“) oder mit
`aqt install-qt all_os wasm 6.12.1 wasm_multithread --autodesktop -m qtmultimedia -O ~/Qt`, dazu das
emsdk in passender Version:

```bash
source ~/emsdk/emsdk_env.sh               # ./emsdk install 5.0.5 && ./emsdk activate 5.0.5
QT_WASM=~/Qt/6.12.1/wasm_multithread ./packaging/build-wasm.sh
python3 packaging/smoke-test-wasm.py build/wasm build/wasm-screenshot.png   # optional
```

Ergebnis: `build/wasm/` und `build/pearphotos-web.tar.gz`, mit vorkomprimierten `.gz`-Dateien für nginx.

### Auf dem Server (nginx)

```bash
sudo mkdir -p /var/www/pearphotos
sudo tar -C /var/www/pearphotos -xzf pearphotos-web.tar.gz
sudo cp packaging/nginx-pearphotos.conf /etc/nginx/snippets/pearphotos.conf
sudo nano /etc/nginx/snippets/pearphotos.conf    # bei proxy_pass die Adresse der eigenen Nextcloud eintragen
# im passenden server { ... }-Block (https!) ergänzen:  include snippets/pearphotos.conf;
sudo nginx -t && sudo systemctl reload nginx
```

Danach ist Pear Photos unter `https://<server>/pearphotos/` erreichbar. HTTPS ist Pflicht, sonst gibt
es weder WebCrypto noch Threads (Ausnahme: `localhost`). Läuft die Nextcloud auf einem anderen Server,
sieht sie alle Anfragen von der Adresse des Proxys. Damit ihr Schutz gegen das Durchprobieren von
Passwörtern nicht alle Nutzer gemeinsam bremst, sollte dieser Proxy in der Nextcloud unter
`trusted_proxies` eingetragen sein.

## Programmierrichtlinien

- **Kommentare:** Vor jeder Funktion steht ein englischer Kommentar, wofür sie da ist.
- **Smart Pointer:** Objekte gehören ausschließlich `std::unique_ptr`. Es gibt kein `new` und kein
  `delete`. Die Reihenfolge der Member sorgt dafür, dass Layouts vor ihren Widgets und Kinder vor ihren
  Eltern freigegeben werden. Nicht besitzende Zeiger, die Qt liefert (z. B. `QAction` eines Menüs),
  werden in `QPointer` gehalten. Zeiger, die Qt- oder C-Schnittstellen vorschreiben (Ereignis-Parameter,
  libheif/OpenSSL-Ausgabeparameter), werden nur innerhalb des Aufrufs benutzt bzw. sofort einem
  `std::unique_ptr` mit passendem Deleter übergeben.
- **Keine Lambdas:** Signale gehen an benannte Slots, Sortierungen an benannte Funktionen; der
  Test-Server bekommt seinen Handler per `std::bind`.
- **Dialoge blockieren nie:** Fragen, Meldungen und Dialoge öffnen mit `open()` bzw. Menüs mit `popup()`,
  die Antwort kommt in einem Slot. `exec()` würde im Browser den einzigen Haupt-Thread anhalten.
- **Web-Version:** Browser-spezifischer Code steht hinter `Q_OS_WASM`, die Oberflächen-Unterschiede
  stehen hinter `PEARPHOTOS_WEB` (`WebPlatform::isWeb()`). Das JavaScript in `EM_JS`/`EM_ASM` und in
  `pearphotos-pre.js` ist Browser-Code; die C++-Regeln oben gelten dort nicht.
- **Threads:** Bibliotheks-Scan, Vorschaubilder, Großansicht und Übertragungen laufen in eigenen Threads
  mit eigener Datenbank- und Netzwerkverbindung. Aufträge, die während einer Netzwerk-Wartezeit
  eintreffen, werden eingereiht und danach der Reihe nach erledigt, nie verschachtelt.
