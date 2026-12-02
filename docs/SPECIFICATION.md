# Kutija K-77 — Potpuna Tehnička Specifikacija i Arhitektura

> **Kutija K-77** je samostalna (standalone) Windows C++/JUCE emulacija klasičnog digitalnog phrase samplera / beat mašine (ST-224 arhitekture iz 1999.) s 3D sučeljem izrađenim u Blenderu, bez izvornih zaštićenih robnih marki.

---

## 1. Hardversko Sučelje (Blender 3D Pipeline)

Sučelje je izrađeno kao pravi 3D model u Blenderu (`blender/kutija_k77.blend` generiran iz `blender/build_kutija_k77.py` + `blender/generate_textures.py` + `blender/layout_spec.py`) u 1:1 rasporedu kontrola:

- **Kućište:** Mat tamnosivo/crno ABS kućište s blago zakrivljenim bočnim stijenkama, zakrivljenom pregradom iznad padova, središnjim udubljenim zatamnjenim akrilnim panelom, reljefnim **KUTIJA K-77** logotipom na vrhu i skulpturiranim ležištem za `EDIT 1` kotačić.
- **4 okretna potenciometra/selektora:**
  - `EFFECT` (11-pozicijski selektor s reljefnom kazaljkom + 22 efekta raspoređena u banke A/B)
  - `EDIT 2` (kontinuirani potenciometar parametra efekta)
  - `OUTPUT` (glavna izlazna glasnoća)
  - `INPUT` (ulazno pojačanje za sempliranje / Source passthrough + `PEAK` indikator)
- **Vertikalni kotačić `EDIT 1`:** Rebrasti vertikalni thumbwheel u donjem lijevom kutu za kontrolu primarnog parametra efekta i grubo/fino uređivanje parametara (start/end točke, vrijednosti).
- **10 gumenih padova u lučnom rasporedu:**
  - Gornji luk: Padovi `1` (`LEVEL / BAR LENGTH`), `3` (`START POINT / TIME SIG`), `5` (`END POINT / PRE COUNT`), `7` (`REVERSE / CLICK VOLUME`)
  - Donji luk: `SOURCE` (`SOURCE MIX`), Padovi `2` (`TUNING / QUANTIZE`), `4` (`OFFSET / SHIFT`), `6` (`PANNING / SWING`), `8` (`TRIGGER/GATE / MIDI`)
  - Donji središnji široki pad: `LOOP/MARK`
- **32 gumena funkcijska gumba** raspoređena u sekcije `EFFECT` (`EFFECT A/B`, `ON/OFF`, `PAD ENABLE`, `EFFECT SYNC`), središnju `SONG / EDIT / BACKUP` sekciju (`REC`, `PLAY/STOP`, `PLAYLIST`, `TAP BPM`, `AUTO SYNC`, `COPY`, `DELETE`, `-`, `+`, `EXIT`, `LOAD`, `SAVE`, `INTERNAL/DATA CARD`, `SPECIAL`), desnu `SAMPLING` sekciju (`GRADE`, `MONO/STEREO`, `RE-SAMPLE`, `RECORD`, `PLAY/STOP`, `PAD ASSIGN`, `CAPACITY`, `ERASE`, `OPTIMIZE`) te `FUNCTION` (`PAD`, `SONG`) i `BANK 1 / 2 / 3`.
- **6-znamenkasti crveni 7-segmentni LED zaslon** (`MEASURE`, `BEAT`, `SAMPLE/SONG`, `BPM/VALUE`) + **12 LED indikatora** (`A`, `B`, `ON/OFF`, `PAD ENABLE`, `SONG REC`, `SONG PLAY`, `PLAYLIST`, `AUTO SYNC`, `PEAK`, `BANK 1–3`).
- **Slojeviti eksport iz Blendera za JUCE (Faza 2):**
  - Čista podloga kućišta (`chassis_base.png`)
  - Zasebni renderirani filmstripovi za sve 4 kapice potenciometara i `EDIT 1` kotačić
  - Pritisnuta stanja i LED odsjaji
  - Automatski izvezen `layout.json` za piksel-precizno poklapanje interaktivnih zona.

---

## 2. Audio & DSP Arhitektura (C++20 / JUCE 8)

### 2.1 Konverzija, Brzine Uzorkovanja i Memorija
- **18-bit A/D i D/A karakter:** Namjenski quantizer/soft-saturation stupanj koji reproducira toplinu i karakter 18-bitnih pretvarača iz 1999. (s opcijom uključivanja/isključivanja čistog prolaza u Windows izborniku, zadano **autentično 18-bit**).
- **3 kvalitete sempliranja (`GRADE`):**
  | Grade | Sample Rate | Ukupno Mono Vrijeme | Maks. po Uzorku (Mono) | Maks. po Uzorku (Stereo) |
  |-------|-------------|---------------------|------------------------|--------------------------|
  | **Hi-Fi (`Hi`)** | 32 kHz | 60 s | 30 s | 15 s |
  | **Standard (`St`)** | 16 kHz | 120 s | 60 s | 30 s |
  | **Lo-Fi (`Lo`)** | 8 kHz | 240 s | 120 s | 60 s |
- **32 slota uzoraka u memoriji** (24 istovremeno dodijeljena na 3 banke × 8 padova; slobodni uzorci dostupni putem `PAD ASSIGN`).
- **8-glasovna polifonija:** Do 8 mono ili 4 stereo glasa istovremeno (s autentičnim voice-stealingom najstarijeg glasa).
- **Autentična karakteristika spuštanja pitcha ("baby SP-1200" efekt):** Linearni/kubični resampler s minimalnim anti-aliasingom po uzoru na ST-224 daje prepoznatljivi vintage *crunch* kad se uzorak snimi ubrzano pa spusti preko `TUNING` (±3 oktave / ±36 polutonova).

### 2.2 Sempliranje, Resempliranje i Uređivanje Uzoraka
- **Snimanje s ulaza (`RECORD`):**
  - Ručni početak (`RECORD` → `RECORD` → `PLAY/STOP`)
  - Automatski početak na prag signala (`SPECIAL + RECORD` — 3 razine praga)
  - Odabir `GRADE` (32/16/8 kHz) i `MONO/STEREO`, kontrola ulaznog pojačanja (`INPUT`) s `PEAK` LED-om.
- **`SOURCE` pad:** Propušta vanjski ulazni audio uživo kroz miks i kroz aktivni efekt (uz `SOURCE MIX` razinu).
- **Live Resempliranje (`RE-SAMPLE`):**
  - Interno ponovno snima odsvirane padove, cijeli Song i/ili aktivni efekt u novi slobodni slot uzorka — omogućuje slaganje više efekata u nizu i promjenu brzine uzorkovanja (npr. 32 kHz → 8 kHz Lo-Fi).
- **Uređivanje i upravljanje memorijom:**
  - `PAD ASSIGN`: Dodjela bilo kojeg od 32 uzorka (ili njihovog isječka) na bilo koji pad u bankama 1–3; podržana i **Major Scale** funkcija (jedan uzorak automatski raspoređen i naštiman u durskoj ljestvici preko 8 padova).
  - `LOOP/MARK`: Označavanje Start/End točaka u letu za vrijeme reprodukcije, te uključivanje kontinuiranog ponavljanja reprodukcije (loop playback) za pad ili Song u Playlist načinu.
  - `CAPACITY`: Prikaz preostalog vremena snimanja (u sekundama i postotku) za trenutni `GRADE`.
  - `ERASE` (`SPECIAL + ERASE`): Brisanje uzorka iz memorije.
  - `OPTIMIZE` (`SPECIAL + OPTIMIZE`): Trajno odsijecanje neiskorištenog zvuka prije `START POINT` i poslije `END POINT` radi oslobađanja memorije.

### 2.3 PAD FUNCTION Parametri (8 parametara po padu)
Pritiskom na `FUNCTION -> PAD` i odabirom pada 1–8 (uređivanje preko `EDIT 1` kotačića i `-` / `+` gumba):
1. **Pad 1 — `LEVEL`:** Glasnoća pada (`0` – `100`).
2. **Pad 2 — `TUNING`:** Visina tona (`-36` do `+36` polutonova / ±3 oktave, uz fino podešavanje u centima).
3. **Pad 3 — `START POINT`:** Početna točka reprodukcije (grubo preko `EDIT 1`, precizno do 1 uzorka preko `-` / `+`, ili u letu s `LOOP/MARK`).
4. **Pad 4 — `OFFSET`:** Fini vremenski pomak (micro-offset / sample trim offset).
5. **Pad 5 — `END POINT`:** Završna točka reprodukcije (uključujući i izračun duljine prema BPM-u).
6. **Pad 6 — `PANNING`:** Stereo pozicija (`L15` – `C` – `R15`).
7. **Pad 7 — `REVERSE`:** Reprodukcija unatrag (`OFF` / `ON`).
8. **Pad 8 — `TRIGGER/GATE`:** `TRIG` (one-shot, svira do kraja) ili `GATE` (svira samo dok se pad drži pritisnut).
- **`SOURCE` pad — `SOURCE MIX`:** Razina vanjskog ulaznog signala u miksu.

### 2.4 Svih 22 Ugrađenih Efekata (11 Pozicija × Banka A / B)
Jedan efekt aktivan u danom trenutku, usmjeriv po pojedinom padu (`PAD ENABLE`) i na `SOURCE` ulaz; podržava latch ili momentary način (`ON/OFF`) i sinkronizaciju s tempom (`EFFECT SYNC`):

| Poz. | Banka A (Zeleni LED) | EDIT 1 (Kotačić) | EDIT 2 (Pot.) | Sync | Banka B (Narančasti LED) | EDIT 1 (Kotačić) | EDIT 2 (Pot.) | Sync |
|------|----------------------|------------------|---------------|------|--------------------------|------------------|---------------|------|
| 1 | **TIME STRETCH** | Stretch Amount | Tone | — | **SCRATCH** | Scratch Speed/Dir | Tone | — |
| 2 | **DELAY** | Delay Time | Mix & Feedback | Da | **REVERB** | Reverb Time | Mix | — |
| 3 | **FLANGER** | Rate | Feedback | Da | **STEP CRY** | Rate/Reso/Wave | Sensitivity | Da |
| 4 | **CHORUS** | Rate | Mix | — | **PHASER** | Rate | Resonance | Da |
| 5 | **PITCH SHIFTER** | Pitch (±36 st) | Tone | — | **DIMENSION** | Rise Level (Width) | Tone | — |
| 6 | **DISTORTION** | Gain | Tone | — | **RING MODULATOR** | Frequency | Balance | — |
| 7 | **LOW-PASS** | Cutoff Freq (-24dB) | Resonance | — | **HIGH-PASS** | Cutoff Freq | Resonance | — |
| 8 | **EXTREME EQ** | Gain | Filter Type | — | **RESONANCE** | Resonance | Sensitivity | — |
| 9 | **LO-FI EFFECT** | Vinyl Noise/Grit | Tone (Bandwidth) | — | **COMPRESSOR** | Ratio | Threshold | — |
| 10 | **TREMOLO** | Rate / Clip | Depth | Da | **AUTO PAN** | Rate | Width | Da |
| 11 | **VOLUME/BASS** | Volume | Bass Boost | — | **EXCITER** | Sensitivity | Frequency | — |

### 2.5 Sekvencer (`SONG`), `PLAYLIST` i `AUTO SYNC`
- **8 Songova**, ukupni kapacitet ~5.000 nota/događaja, do 300 taktova.
- **Tempo:** `40.0` – `250.0` BPM, uz `TAP BPM` i sinkronizaciju na vanjski MIDI Clock.
- **Real-time snimanje:** `SONG REC` + `PLAY/STOP`, s metronomom i odbrojavanjem (`PRE COUNT`).
- **SONG FUNCTION parametri** (`FUNCTION -> SONG` + Padovi 1–8):
  1. `BAR LENGTH` (1–300 taktova)
  2. `QUANTIZE` (`OFF`, 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32 — 6 razina + OFF)
  3. `TIME SIG` (`2/4`, `3/4`, `4/4`)
  4. `SHIFT` (vremensko pomicanje događaja)
  5. `PRE COUNT` (`OFF`, 1 bar, 2 bars)
  6. `SWING` (shuffle osjećaj 50%–75%)
  7. `CLICK VOLUME` (glasnoća metronoma `0`–`10`)
  8. `MIDI` (MIDI kanal 1–16, MIDI Clock sync ON/OFF, Channel 10 GM shift)
- **`PLAYLIST`:** Mapira Songove 1–8 na padove 1–8 za trenutno okidanje uživo (+ `LOOP/MARK` za ponavljanje trenutnog Songa).
- **`COPY` / `DELETE`:** Kopiranje i brisanje Songova / događaja (`SPECIAL + DELETE`).
- **`AUTO SYNC`:** Odabir Master pada i Slave pada — automatsko izračunavanje tempa i usklađivanje Slave petlje bez promjene visine tona (Time-Stretch mod koji stvara novi uzorak) ili putem promjene brzine/visine (Pitch mod).

### 2.6 Memorija, Backup i Virtualne SmartMedia Kartice
- **Volatile RAM vs. Backup:** Autentična `BACKUP` sekcija (`LOAD`, `SAVE`, `INTERNAL/DATA CARD`):
  - `INTERNAL`: Sprema i automatski učitava internu backup memoriju pri pokretanju programa (u `%APPDATA%/KutijaK77/internal_backup.k77`).
  - `DATA CARD`: Virtualne 4 MB SmartMedia kartice spremljene kao `.k77card` datoteke na disku (s do 99 lokacija i mogućnošću pojedinačnog učitavanja uzoraka ili kompletnog dumpa).
- **16 ugrađenih tvorničkih (synth-generiranih) demo uzoraka + 2 demo Songa** kako bi aplikacija svirala i bila spremna za rad čim se prvi put pokrene!

### 2.7 MIDI Implementacija (MIDI In)
- **Note On/Off:** Okidanje sva 24 pada (Bank 1–3) uz podršku za velocity i automatski GM pomak oktava na kanalu 10.
- **Control Change (CC):** Upravljanje za `EDIT 1`, `EDIT 2`, `BPM` i `EFFECT ON/OFF`.
- **Program Change:** Odabir sva 22 efekta (PC 0–21).
- **Polyphonic Aftertouch:** Kontrola glasnoće, panorame, reverse i uključivanja efekta po padu.
- **MIDI Clock + Song Position Pointer:** Sinkronizacija sekvencera i tempo-efekata s vanjskim DAW-om ili hardverom.

---

## 3. Windows Standalone Pogodnosti (Nenametljiva Gornja Traka)

Iznad samog hardverskog panela nalazi se tanka, tamna, nenametljiva Windows izbornička traka (skriva se jednim klikom za čisti puni hardverski prikaz):
- **Audio / MIDI Settings:** JUCE `AudioDeviceSelectorComponent` za odabir Windows WASAPI / DirectSound / ASIO zvučne kartice, ulaza za sempliranje, veličine buffera i MIDI In porta.
- **Drag & Drop WAV/AIFF/FLAC:** Povlačenje audio datoteke izravno na bilo koji pad automatski je konvertira u trenutno odabrani `GRADE` (32/16/8 kHz) i dodjeljuje padu.
- **Virtual SmartMedia Manager:** Brzo otvaranje, kreiranje i spremanje `.k77card` kartica te eksport bilo kojeg uzorka ili resampliranog Songa u `.wav`.
- **PC Tipkovnica → Padovi:**
  - Gornji red (`Q W E R` → Padovi `1 3 5 7`)
  - Donji red (`Z A S D F` → `SOURCE`, Padovi `2 4 6 8`)
  - `Space` → `LOOP/MARK` ili `PLAY/STOP`
  - `1 / 2 / 3` → `BANK 1 / 2 / 3`
- **Pomoćni Tooltip / Status (opcionalno):** Kratki prikaz aktualnog značenja 6-znamenkastog koda na zaslonu za lakše učenje bez napuštanja autentičnog hardverskog iskustva.

---

## 4. Struktura Projekta i CI/CD za Windows `.exe`

```text
Kutija-K77/
├── CMakeLists.txt                # CMake + JUCE 8 (FetchContent) za Windows & Linux
├── .github/workflows/
│   └── build-windows.yml         # Automatski kompajlira KutijaK77.exe na windows-latest
├── blender/
│   ├── layout_spec.py            # Jedinstveni izvor koordinata kontrola
│   ├── generate_textures.py      # 4K silkscreen, kapice padova i 7-seg teksture
│   ├── build_kutija_k77.py       # Proceduralni 3D model + studio render + export slojeva
│   ├── kutija_k77.blend          # Spremljena 3D Blender scena
│   └── renders/                  # Renderirani UI slojevi i layout.json
├── docs/
│   └── SPECIFICATION.md          # Ovaj dokument
└── src/
    ├── Main.cpp                  # Standalone Windows aplikacija
    ├── Engine/
    │   ├── SamplerEngine.h/.cpp  # 8-voice polifonija, 32/16/8 kHz, 18-bit, resampling
    │   ├── SampleMemory.h/.cpp   # 32 slota, memorija, Optimize, AutoSync, WAV I/O
    │   ├── EffectsProcessor.h/.cpp # Svih 22 autentičnih DSP efekata + Tempo Sync
    │   ├── Sequencer.h/.cpp      # 8 Songova, 5000 nota, Quantize, Swing, Playlist
    │   ├── MidiHandler.h/.cpp    # MIDI In, CC, PC, Clock, Poly Aftertouch
    │   └── SmartMediaStore.h/.cpp# Internal Backup + .k77card virtualne kartice
    └── UI/
        ├── HardwareFaceplate.h/.cpp # Blender slojevi, gumbi, padovi, knobovi, thumbwheel
        ├── SevenSegDisplay.h/.cpp   # Autentični 6-znamenkasti crveni LED zaslon
        └── TopUtilityBar.h/.cpp     # Nenametljiva Windows Audio/MIDI/WAV/Card traka
```
