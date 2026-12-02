# Kutija K-77

Samostalna (standalone) Windows emulacija legendarnog digitalnog phrase samplera / beat mašine s kraja 90-ih (18-bit A/D-D/A, 32/16/8 kHz, 8-glasovna polifonija, 22 efekta, live resampling, sekvencer, Auto Sync i virtualne SmartMedia kartice), s fotorealističnim 3D sučeljem izrađenim u **Blenderu 4.0** i audio/DSP jezgrom u **C++20 / JUCE 8**.

## Preuzimanje Windows `.exe` programa
Svaki push na repozitorij automatski pokreće GitHub Actions workflow (`.github/workflows/build-windows.yml`) koji na `windows-latest` kompajlira samostalni **`KutijaK77.exe`** (sa svim ugrađenim Blender 3D slikama — bez vanjskih DLL-ova ili dodatnih datoteka!) i pakira ga kao `KutijaK77-Windows-x64.zip` pod karticom **Actions → Build Windows Standalone (Kutija K-77) → Artifacts**.

## Ključne značajke
- **Konverzija i polifonija:** 18-bit A/D i D/A karakter (uključivo/isključivo u traci), 8 mono ili 4 stereo glasa istovremeno, 32 memorijska slota, 3 banke × 8 padova + `SOURCE` + `LOOP/MARK`.
- **3 kvalitete sempliranja (`GRADE`):** Hi-Fi `32 kHz` (60 s mono / 30 s maks.), Standard `16 kHz` (120 s / 60 s), Lo-Fi `8 kHz` (240 s / 120 s) + opcija **Ext RAM**.
- **Svih 22 ugrađenih efekata (Bank A & B × 11 pozicija):**
  - *Bank A:* Time Stretch, Delay, Flanger, Chorus, Pitch Shifter (±36 st), Distortion, Low-Pass (-24 dB/oct), Extreme EQ, Lo-Fi Effect (vinyl crackle), Tremolo, Volume/Bass.
  - *Bank B:* Scratch, Reverb, Step Cry, Phaser, Dimension, Ring Modulator, High-Pass (-24 dB/oct), Resonance, Compressor, Auto Pan, Exciter.
  - Kontrola uživo: `EDIT 1` kotačić, `EDIT 2` potenciometar, `EFFECT A/B`, `ON/OFF`, `PAD ENABLE` (po padu + Source), `EFFECT SYNC` (BPM sinkronizacija).
- **Sempliranje, Resempliranje & Auto Sync:**
  - Ručno i Auto-Start snimanje s ulaza (`RECORD`, `SPECIAL + RECORD`), `SOURCE` live nadzor s efektima, live `RE-SAMPLE` (snimanje izlaza s efektima i promjenom sample ratea), `AUTO SYNC` (WSOLA Time-Stretch bez promjene pitcha ili Pitch mod), `PAD ASSIGN` (+ **Major Scale** preko `SPECIAL + PAD ASSIGN`), `OPTIMIZE`, `ERASE`, `CAPACITY`.
- **Sekvencer (`SONG`) & `PLAYLIST`:** 8 Songova (~5.000 događaja, 1–300 taktova, 40–250 BPM), `TAP BPM`, `PRE COUNT`, `CLICK VOLUME`, `QUANTIZE` (6 razina + OFF), `SWING`, `SHIFT`, `TIME SIG` (2/4, 3/4, 4/4), `COPY`, `DELETE`, `PLAYLIST` okidanje padovima 1–8.
- **MIDI In:** Note za 24 pada (s GM pomakom na kanalu 10), CC (`1/12` Edit 1, `13` Edit 2, `14` BPM, `80/91` FX On/Off), Program Change (`0–21` efekti), Polyphonic Aftertouch i MIDI Clock/SPP.
- **Windows pogodnosti:** Puna podrška za **sve ASIO drivere** (Steinberg ASIO SDK + ASIO Control Panel + višekanalni ASIO ulazi/izlazi), WASAPI i DirectSound uz automatsko pamćenje Audio/MIDI postavki, **PC Audio** snimanje unutarnjeg zvuka računala (Windows WASAPI Loopback), **Import Audio** preglednik mapa s preslušavanjem samplova uživo i prikazom valnog oblika (`.wav/.aiff/.flac/.mp3/.ogg/.m4a/.wma`), drag-and-drop na padove, zelene LED lampice iznad svakog pada, eksport `.wav`, spremanje/učitavanje virtualnih SmartMedia kartica (`.k77card`) te čisto pokretanje bez tvorničkog demo kit-a.

## Prečaci na PC tipkovnici (QWERTY i hrvatski QWERTZ)
| Tipka | Funkcija |
|---|---|
| `Q` `W` `E` `R` | Gornji red padova: **Pad 1, 3, 5, 7** |
| `A` `S` `D` `F` | Donji red padova: **Pad 2, 4, 6, 8** |
| `Z` ili `Y` | **SOURCE** (vanjski audio ulaz) |
| `L` | **LOOP/MARK** |
| `1` / `2` / `3` | **BANK 1 / BANK 2 / BANK 3** |
| `↑` / `↓` | **EDIT 1** kotačić gore / dolje (`Shift` = fino 1%) |
| `←` / `→` | **EDIT 2** potenciometar lijevo / desno (`Shift` = fino 1%) |
| `,` / `.` ili `PgDn` / `PgUp` | **EFFECT** selektor (11 pozicija) |
| `X` / `V` / `C` / `N` | **EFFECT ON/OFF** / **Bank A-B** / **SYNC** / **PAD ENABLE** |
| `P` / `O` | **PAD FUNCTION** / **SONG FUNCTION** |
| `-` / `+` (ili `=`) | Smanji / Povećaj vrijednost (ili BPM) |
| `0` (držati) | **SPECIAL** modifikator (npr. `0` + `H` = Major Scale) |
| `I` / `U` / `K` | **RECORD** / **RE-SAMPLE** / **SAMPLE PLAY/STOP** |
| `G` / `M` / `H` | **GRADE** / **MONO/STEREO** / **PAD ASSIGN** |
| `Space` / `Enter` | **SONG PLAY/STOP** / **SONG REC** |
| `T` / `J` / `B` / `Esc` | **TAP BPM** / **AUTO SYNC** / **PLAYLIST** / **EXIT** |

## Ručna kompilacija (Windows / Linux)
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

## Ponovno generiranje 3D sučelja u Blenderu
```bash
python3 blender/generate_textures.py
blender --background --python blender/build_kutija_k77.py
```