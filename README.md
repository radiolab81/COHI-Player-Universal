# COHI-Player-Universal


**Version 1.2.6** · License: [GPL-3.0](LICENSE)

Original author: Claus Peter Gallenmiller (v1.0.0, [CPG-Archive/COHI-Player-Universal](https://github.com/CPG-Archive/COHI-Player-Universal)).
Extensions by radiolab81:
- **v1.1.0** (10.11.2026): output to smiSDR / parlioSDR with variable DAC widths of 8 to 14 bit
- **v1.1.1** (11.11.2026): remote control of the station field strength and sferics / lightning simulation (AMWaveSynth protocol), coupling to the AMWaveSynthPropagationSimulator
- **v1.2.0** (12.11.2026): the remote control, sferics and smiSDR / parlioSDR extensions were adopted into the main line; new in 1.2: extended M3U station lists and level adjustment of the live part (`fl2k_live_gain_shift`, modulation depth)
- **v1.2.1** (16.11.2026): real-time pacing of the live output thread in `cohi_native_upconverter`; fixes stuttering COHI-Stream audio (starved live channels, endless decoder restarts) with smiSDR / parlioSDR

- **v1.2.2** (20.11.2026, CPG): installer for Linux platform and sample files in m3u format added
- **v1.2.3** (22.11.2026, RL81): basic support for I/Q baseband streaming with in-band signaling for smiSDR (gateware: FPGA DUC) added 
- **v1.2.4** (23.11.2026, RL81): real-time pacing also in the pure COHI-Player mode (WAV only, no live channels) of `cohi_native_upconverter`; pacing lead raised to 100 ms and reset threshold to 250 ms in all modes (also `smisdr_iq`) for smoother playback with smiSDR / parlioSDR
- **v1.2.5** (26.11.2026, CPG): installer: optional download of sample files (list in `installer/sample_files.txt`) to check the function right after the installation, optional installation of the AMWaveSynthPropagationSimulator, update check and self-update, German/English user interface (`--lang`)
- **v1.2.6** (30.11.2026, RL81): parlioSDR operating mode on the control port: the player switches between `mode raw` (finished RF samples, `smisdr`) and `mode duc` (soft DUC of the ESP32, `smisdr_iq`) by itself, before it opens the data connection (`smisdr_mode_switch`, `smisdr_iq_dsp`, `smisdr_duc_commands`, new module `smisdr_modes.py`); `smisdr_offset` (offset binary for unsigned DACs) now acts on all DAC widths of `smisdr` (8, 816, 10, 12 and 14 bit); unit tests in `sources/tests`
- **v1.2.7** (01.12.2026, RL81): COHI-Stream: the audio bandwidth of a station (`Bandbreite` / `#EXTPARAM_BW`) is now applied to the stream audio as a low-pass filter (ffmpeg, approx. 24 dB/octave) instead of being display only; the decoder log line shows bandwidth and filter
- **v1.2.8** (01.12.2026, RL81): COHI-Stream: In addition to standard AM stations, support for AM stereo using Motorola C-QUAM has been added
- **v1.2.9** (04.12.2026, RL81): broadband noise floor for the live stations on its own UDP port (`live_noise_port`, default `8890`, AMWaveSynth protocol, see 5.6); sferics: the amplitude of a lightning is limited in `cohi_native_upconverter` (protection against integer overflow)
- **v1.2.10** (05.12.2026, RL81): noise floor: switchable ITU-R P.372 spectral tilt as optional 3rd field of the noise datagram (`SNR_DB[:BW_KHZ[:TILT]]`, see 5.6), model taken over from AMWaveSynth; without the 3rd field the noise stays white as before
  
COHI-Player turns a Raspberry Pi or PC into a small "broadcast station" for vintage radios. It replays recordings of complete AM broadcast bands and/or current internet radio streams on several freely selectable carrier frequencies at the same time, so that an old receiver can be tuned across the dial just like in its day. 

COHI-Player is part of the COHIRADIA project. Detailed information for installation, hardware setup and an archive with many recordings from 2006 on can be found on [COHIRADIA](https://www.cohiradia.org/).

The radio frequency signal is generated either by an **STEMlab / Red Pitaya** board, by an inexpensive **FL2K USB-to-VGA dongle** (osmo-fl2k) or by a **smiSDR / parlioSDR** (radiolab81) that is fed with RF samples via the network.

The COHI-Player-Universal does not need any manual interaction for loading or starting the playback of a spectrum file. It starts automatically to play all spectrum wav files stored on an USB stick or any internal directory. Thus, it is an ideal source to simulate antenna signals for historic radio receivers in large collections or museums.

> **Important – please read before use:** The output of this software is a real RF signal in the medium wave band. Transmitting on these frequencies without a licence is illegal in most countries and can disturb other services. Connect the output to the receiver **by cable** and insulating transformer (please carefully read these [instructions](https://www.cohiradia.org/de/docs/getting_started/koppelgeraet/)) to the antenna input or use a coupling loop with negligible radiation. You are responsible for operating the setup in compliance with your local regulations.

---

## 1. Overview

| Program | Purpose |
|---|---|
| **COHI-Player** | Replays SDR band recordings (I/Q WAV files) – e.g. historical recordings of the complete medium wave band |
| **COHI-Stream** | Feeds current internet radio streams (MP3/AAC/M3U) as AM carriers on user-defined frequencies |
| **COHI-Player+Stream** | Both at once: a band recording plus additional live stream carriers |


With COHI-Stream and COHI-Player+Stream the band can also be made **alive**: the field strength of every station, and even thunderstorm crackle, can be controlled in real time by a propagation simulator, so that band openings at dusk, fading skywave stations and thunderstorms are heard on the vintage radio (see 2.5).

The three player modes share one program (`cohi_player_main.py`); the mode is selected in `config_sdr.yaml` (`program_variant`). 

The user interface is available in **English** and **German** (`language` in `config_sdr.yaml`).

---

## 2. Program modes

### 2.1 COHI-Player

Replays I/Q WAV recordings in the SDR formats "auxi" (SDRuno, including chained files) and "rcvr". Several recording directories can be configured; the player steps through all recordings found there.

![COHI-Player](www/cohi_player.png)

> **File naming – important:** COHI-Player only finds recordings whose file name ends with **`_0.wav`** (e.g. `MW_Berlin_1936_0.wav`). All other WAV files are ignored.
>
> - The configured directories are searched **including all subdirectories**; the recordings are played in alphabetical order.
> - On Linux the ending is case-sensitive: `_0.WAV` is **not** found.
> - Long recordings that are split into several files (`…_1.wav`, `…_2.wav`, …) are usually linked via the "nextfilename" entry in the WAV header in case the files have standard wav headers as required for COHIRADIA. Only the first file (`_0.wav`) is listed; the following parts are played automatically.

### 2.2 COHI-Stream

Plays a list of internet radio stations simultaneously, each on its own carrier frequency and with its own audio bandwidth. The station list can be edited directly in the program.

The stations can be maintained either in a CSV list (one stream address per station) or – new in 1.2 – in **one extended M3U file** that contains the stations *and* their playlists of local files or web addresses (see 5.4).

![COHI-Stream](www/cohi_stream.png)

![COHI-Stream – station editor](www/cohi_stream_station_editor.png)

### 2.3 COHI-Player+Stream

Combines both: a band recording plus live stream carriers. On the small 3.5" display (480×320) the two halves of the window are switched with the arrow buttons (▶ / ◀) in the status line.

![COHI-Player+Stream](www/cohi_player_stream.png)

### 2.4 Which mode works with which output hardware

| Output (`hwconfig`) | Upconverter (`fl2k_upconverter`) | COHI-Player | COHI-Stream | COHI-Player+Stream |
|---|---|:-:|:-:|:-:|
| `stemlab` | – | ✔ | ✔ | ✔ |
| `fl2k` | `cpp` (compiled C++ tool, recommended) | ✔ | ✔ | ✔ |
| `fl2k` | `native` (Python/NumPy) | ✔ | – | – |
| `fl2k` | `ffmpeg` | ✔ | – | – |
| `smisdr` | – (always the compiled C++ tool) | ✔ | ✔ | ✔ |
| `smisdr_iq` | – (upconversion in the FPGA of the device) | ✔ | ✔ | ✔ |

### 2.5 Realistic propagation: band openings, skywave and thunderstorms

COHI-Stream (and the live stations of COHI-Player+Stream) can be coupled to the **[AMWaveSynthPropagationSimulator](https://github.com/radiolab81/AMWaveSynthPropagationSimulator)**. The simulator knows where each station is transmitted from, where your receiver stands, and calculates for the chosen date and time of day the field strength with ground wave and skywave. It sends the result over the network to COHI-Player, which sets the level of every station accordingly (protocol and settings: 5.6). The simulator can also place thunderstorm cells on the map; they are heard as crackling lightning (sferics) on all stations.

What you get:

- **Daytime:** only the nearby stations are received by ground wave (`GrW`); the band is almost empty.
- **Dusk and night:** the D layer vanishes, the band opens and many distant stations arrive by skywave (`SkW`). Fast-forwarding through a day lets you hear this like a real evening on the dial.
- **Receiver location:** the same station list sounds different in southern Germany and in the Netherlands, because different transmitters are near.
- **Thunderstorms:** a storm cell moving across the map causes crackling bursts, visible as horizontal stripes in the waterfall.

| Receiver in southern Germany, 12:03 UTC | Receiver in southern Germany, 22:46 UTC |
|---|---|
| ![Day](www/propagation_day.png) | ![Night](www/propagation_night.png) |

![Thunderstorm cell over Switzerland](www/propagation_storm.png)

| Station map (receiver in southern Germany) | Receiver in the Netherlands |
|---|---|
| ![Map](www/propagation_south_germany.png) | ![Netherlands](www/propagation_netherlands.png) |

**Direction-finder scope:** the [DFscope plugin](https://github.com/radiolab81/AMWaveSynthPropagationSimulator/tree/main/plugins/DFscope) of the simulator turns the receiver into a rotating loop antenna (figure-eight pattern, shown around the receiver on the map). The field strength of each station is weighted by its direction, so the stations nearly in line with the lobes get loud, while a station in the null fades away. In the first picture the lobes point towards Groningen (1332 kHz) and Hannover (711 kHz), which dominate the spectrum; in the second the loop has been turned towards Enschede, and Radio Twente Gold (1089 kHz) takes over while 711 and 1332 kHz almost disappear. Just like with a real loop antenna on a vintage radio.

| Loop towards Groningen / Hannover | Loop turned towards Enschede |
|---|---|
| ![DF scope 1](www/propagation_dfscope_1.png) | ![DF scope 2](www/propagation_dfscope_2.png) |

**Setup in short**

1. Set `program_variant: COHI-Stream` (or `COHI-Player+Stream`), keep `live_control_port: 8888` and `live_sferics_port: 8889` in `config_sdr.yaml`, start COHI-Player.
2. Start the AMWaveSynthPropagationSimulator and let it send to the IP address of the COHI-Player computer, UDP port 8888 (and 8889 for lightning).
3. Load the transmitter locations. The example file [`sources/Web-Streams-Locations.csv`](sources/Web-Streams-Locations.csv) fits the example station list `Web-Streams.csv`: it assigns each station a transmitter location, a frequency in kHz and a transmitter power in kW (columns: location, country, frequency, power, programme name). Frequencies must match the station list. The locations are fictitious test transmitter sites for the simulation, not the real locations of these internet streams.
4. Set the receiver location on the map. That's it - move the time slider or let it run in real time.

### 2.6 C-QUAM (AM stereo) stations

In COHI-Stream and COHI-Player+Stream individual live stations can be sent as **C-QUAM** (Motorola AM stereo, ITU / 47 CFR 73.128 system) instead of plain mono AM. C-QUAM and AM stations can be mixed freely in one station list; a normal AM radio receives a C-QUAM station as mono (envelope = L+R), a C-QUAM stereo radio locks to the 25 Hz pilot and plays stereo.

Select the modulation per station in the station editor ("Modulation: C-QUAM"), in the M3U list with `#EXTPARAM_MODE: CQUAM` (inside a station block, or in the header as default for all stations), or in the CSV list with the optional fifth column `Modulation` (`AM` / `C-QUAM`).

Signal chain per C-QUAM station:

- ffmpeg decodes the stream to **stereo, 2 x 8 bit PCM, 88.2 kHz**, band-limited to **10 kHz** (4-pole low-pass). The UDP port carries interleaved u8 L,R.
- The upconverter builds the complex envelope `A = 1 + m(L+R)`, `B = m(L-R) + 0.05 sin(2 pi 25 t)`, `z = A (A + jB) / sqrt(A^2 + B^2)`, i.e. envelope `1+L+R` and carrier phase `arctan(B/A)` (+-0.05 rad pilot = 5 %, 25 Hz). L and R are interpolated (4-point Catmull-Rom) to the output rate *before* the non-linear step.
- Works with all live outputs: `stemlab`, `smisdr_iq` (complex I/Q) as well as `fl2k` (`cpp`) and `smisdr` (real RF). With 8 bit DACs (FL2K) the stereo separation is limited by the quantisation; 12/14 bit (smiSDR / parlioSDR) or the STEMlab are better for many stereo stations.

Notes: a C-QUAM station occupies about +-10 kHz around its carrier (if no bandwidth is given, 10 kHz is used for C-QUAM stations). It needs **noticeably more CPU** than an plain AM station, so its more a desktop feature. The ffmpeg decoder and the upconverter must both be from this version. NRSC-1 pre-emphasis is not applied (the original Motorola system does not require it).

---

## 3. Requirements

### 3.1 Hardware

- **Raspberry Pi 4** (recommended for COHI-Player) or **Raspberry Pi 5** (recommended for COHI-Player+Stream; it also runs on a Pi 4)
- Display: 3.5" touch display with 480×320 pixels (`display_variant: 1`) or 7" and larger (`display_variant: 2`)
- RF output, one of:
  - **STEMlab 125-14 / Red Pitaya** with the COHI STEMlab firmware image (see 4.5), connected via Ethernet
  - **FL2K USB-to-VGA dongle** (chip FL2000), used with osmo-fl2k
  - **smiSDR / parlioSDR** ([smisdr](https://github.com/radiolab81/smisdr) / [parliosdr](https://github.com/radiolab81/parliosdr)), connected via Ethernet (see 5.5); with the FPGA DUC gateware in the I/Q baseband mode (`smisdr_iq`, see 5.5.1) for all three program variants
- Internet connection (only for COHI-Stream / COHI-Player+Stream). It is stronly recommended to use a wired LAN connection to avoid dropouts in the sound signal.

### 3.2 Operating systems

| | Raspberry Pi OS / Linux | Windows |
|---|:-:|:-:|
| COHI-Player with STEMlab | ✔ | ✔ |
| COHI-Player with FL2K (`ffmpeg` or `native`) | ✔ | ✔ |
| COHI-Player with FL2K (`cpp`) | ✔ | – |
| COHI-Player with smiSDR / parlioSDR | ✔ | ✔ |
| COHI-Stream, COHI-Player+Stream | ✔ | – |
| Configuration tools | ✔ | ✔ |

The live stream modes need the compiled C++ tools; a Windows build of these tools is not provided.

### 3.3 Performance depending on Raspberry Pi HW

| Program variant | Raspberry Pi 4 | Raspberry Pi 5 |
|---|:-:|:-:|
| COHI-Player with STEMlab | ✔ | ✔ |
| COHI-Player with FL2K (`ffmpeg` or `native`) | not possible | ✔ |
| COHI-Player with FL2K (`cpp`) | ✔ | ✔ |
| COHI-Stream with STEMlab | < 25 live streams | > 50 live streams |
| COHI-Stream with FL2K (only `cpp`) | < 14 live streamns | > 40 live streams |
| COHI-Player+Stream with STEMlab | WAV + < 25 live streams | WAV + > 50 live streams |
| COHI-Player+Stream with FL2K (only `cpp`) | not possible | WAV + > 40 live streams |

The number of possible carriers in the above table are only estimations, the real achievable capacity may vary on stream data rate and stability and Raspberry Pi memory size. Performance on PC based Linux installations depends heavily on installed CPU. 

---

## 4. Installation

There are preconfigured plug&play-ready images available for Raspberry Pi 4 and Raspberry Pi 5 at the [COHIRADIA webpage](https://www.cohiradia.org/de/docs/getting_started/installation/). These images can be simply copied to a SD card to get a fully working COHIRADIA system.

### Installation with the installer (recommended)

On an existing Raspberry Pi OS or Debian/Ubuntu-based Linux PC (with desktop), the installer `installer/cohi_player_setup.py` does all steps of 4.1 to 4.3 for you. Open a terminal and enter:

```bash
wget https://raw.githubusercontent.com/CPG-Archive/COHI-Player-Universal/master/installer/cohi_player_setup.py
python3 cohi_player_setup.py
```

Start the installer as a normal user, **not** with `sudo` – it asks for administrator rights itself when they are needed. Press Enter to accept the defaults.

The installer speaks German if the system language is German, otherwise English. To choose the language yourself, add `--lang de` or `--lang en`.

**Stage 1 (terminal)** only prepares the installer: it fetches a newer version of the installer from GitHub if there is one, installs PyQt5 (`python3-pyqt5`) for the installer window if it is missing, and opens the window. It asks no questions.

**Stage 2 (window "COHI-Player Setup")** shows two blocks. Select the desired items and click *Install* (or *Update*):

**Block "COHI-Player"** (selected by default; not selected if the installation is already up to date)

- **Version:** compares the installed version with GitHub and shows whether an update is available; the changes since the last installation are listed in the log area
- **Installation directory** (default `~/COHIRADIA`)
- **Python packages:**
  - *system-wide*, as described in 4.1 – recommended for Raspberry Pi (default there)
  - in an own *virtual environment* `~/COHIRADIA/venv` – recommended for a PC (default there)

| Option | Default | Description |
|--------|---------|-------------|
| Program files | always | downloads the repository from GitHub (no `git` needed), installs the missing system packages (`apt`) and the Python packages from `requirements.txt`, copies the content of `sources/` to `~/COHIRADIA/COHI-Player` |
| Desktop icons | on | icons **COHI-Player**, **Config COHI** and **COHI Update** on the desktop and in the start menu |
| C++ tools | on | `make clean && make` (see 4.2) |
| osmo-fl2k driver | off | builds and installs osmo-fl2k (see 4.3) – only needed for the FL2K USB-VGA dongle |

**Block "Optional extensions"**

| Option | Default | Description |
|--------|---------|-------------|
| Download sample files | off | downloads the sample files listed in `installer/sample_files.txt` (see below), to check the function right after the installation |
| AMWaveSynthPropagationSimulator | off | the independent add-on [AMWaveSynthPropagationSimulator](https://github.com/radiolab81/AMWaveSynthPropagationSimulator) (see below) |

Both programs are independent of each other and may also be installed on two different computers.

At the end the installer offers to start **Config COHI** for the basic settings (see 5.1).

**Sample files** (optional extension, not selected by default): after clicking *Install* / *Update* the installer loads the list `installer/sample_files.txt` from GitHub, checks every file on the server and shows the files with their sizes, together with a note that large files may take a long time. Files that are not available on the server are reported as errors. If files already exist, it asks whether to overwrite them; the old files are kept as backup `<name>.bak-<date-time>`. An existing file is only replaced after the new one has been downloaded completely. The downloads run last, after the installation of the programs.

Syntax of `installer/sample_files.txt`:

```
# comment
COHIRADIA: /WAV
https://cohiradia.radiomuseum.org/download/data/samples/AM1_Sample_0.wav
https://cohiradia.radiomuseum.org/download/data/samples/AM1_livestreams.m3u

COHIRADIA: /WAV/MW/1960
https://.../another_file.wav

AMWaveSynthPropagationSimulator: /tx_sites/Example
https://.../scenario.csv
```

- `COHIRADIA: <directory>` – target directory relative to the COHI-Player installation directory (`~/COHIRADIA`); the files listed below it are downloaded there
- `AMWaveSynthPropagationSimulator: <directory>` – target directory relative to `~/AMWaveSynthPropagationSimulator`
- a target applies until the next one; there may be any number of targets, also several for the same program, and subdirectories over several levels, which are created automatically (`..` is not allowed)
- files for a program that is neither installed nor being installed are skipped (with a note)

**AMWaveSynthPropagationSimulator** (optional extension, not selected by default) is installed as described in its own README:

- system packages `build-essential cmake git python3-tk python3-gpxpy python3-geopy` and the package manager `uv` (to `/usr/local/bin`)
- program files to `~/AMWaveSynthPropagationSimulator`, with its own virtual environment `.venv` (Python 3.13, created by `uv`; if the Python 3.13 found has no `tkinter`, `uv` downloads its own Python 3.13)
- desktop icon **AMWaveSynth Propagation Simulator**

Because of the required screen size it only makes sense on a PC, not on the Raspberry Pi (the installer warns). There is no update function: ticking the option again overwrites an existing installation after a warning – the files of the repository and `.venv` are replaced, own additional files (own scenarios in `tx_sites/`, `app_config.json`) are kept.

After installation the directory looks like this:

```
~/COHIRADIA/
├── COHI-Player/            program (content of sources/), config_sdr.yaml, station lists
├── venv/                   only with "virtual environment"
├── icons/                  icon for the desktop entries
├── osmotools/osmo-fl2k/    only with the osmo-fl2k option
├── cohi_player_setup.py    copy of the installer for later updates
└── cohi_player_setup.log   log of all installations
```

**Updating:** double-click the desktop icon **COHI Update**, or enter in a terminal:

```bash
python3 ~/COHIRADIA/cohi_player_setup.py --update
```

The update

- shows in the window whether an update is available and lists the changes since the last installation – if nothing has changed, the block *COHI-Player* is not selected,
- preselects the installation directory and Python variant of the existing installation,
- updates the installer itself first if the repository contains a newer version of it,
- installs Python packages that have been added to `requirements.txt`,
- replaces the program files and removes files that the installer installed earlier but which no longer exist in the repository. Your own files (recordings, logs, compiled programs) are not touched,
- keeps your own `config_sdr.yaml` and station lists (`Web-Streams*.csv`); if the repository contains a newer version of such a file, it is saved next to it as `<name>.new`.

Then select the desired items in the window (*C++ tools* should be ticked after every update) and click *Update*.

Without a desktop (e.g. via SSH) stage 2 runs in the terminal. Useful command line options:

| Option | Meaning |
|--------|---------|
| `--update` | update the existing installation (no questions about directory and Python variant) |
| `--lang auto` / `de` / `en` | language of the installer: `auto` (default) = German if the system language is German, otherwise English |
| `--cohi` / `--no-cohi` | install/update COHI-Player (default: yes, unless already up to date) |
| `--samples` / `--no-samples` | download the sample files (default: no) |
| `--amwave` / `--no-amwave` | install AMWaveSynthPropagationSimulator (default: no) |
| `--target DIR` | installation directory instead of `~/COHIRADIA` |
| `--python-env system` / `venv` | Python packages system-wide or in a virtual environment |
| `--icons` / `--no-icons`, `--make` / `--no-make`, `--fl2k` / `--no-fl2k` | preselect the options |
| `--yes` | no questions, use the defaults (terminal only) |
| `--no-gui` | stage 2 in the terminal instead of a window |
| `--source-zip FILE` | use a downloaded ZIP of the repository instead of downloading it |

### Manual installation

If you are an expert, then you can configure your own system from scratch. In that case please follow the instructions below:

### 4.1 Raspberry Pi OS / Debian-based Linux PC

Download the release (or clone the repository) into a directory of your choice, e.g. `~/cohi-player`, and change into it.

System packages:

```bash
sudo apt update
sudo apt install python3-pyqt5 python3-pip qttranslations5-l10n ffmpeg build-essential
```

- `qttranslations5-l10n` is only needed for German standard buttons (Yes/No, file dialogs).

Python packages:

```bash
pip install -r requirements.txt --break-system-packages
```

This also installs `pyqtgraph`, which is needed for the spectrum/waterfall and waveform windows (`display_variant: 2`).

### 4.2 Compiling the C++ tools

The C++ tools are required for COHI-Stream, COHI-Player+Stream and the FL2K upconverter `cpp`:

```bash
make
```

> **Always compile on the target device.** The tools are optimised for the CPU they are built on (`-march=native`). A binary compiled on a Raspberry Pi 5 crashes silently on a Raspberry Pi 4. If you move the installation to another Pi model, run `make clean && make` there.

### 4.3 Installation of osmo-fl2k drivers

For the correct function of the **FL2K USB-to-VGA dongle** (osmo-fl2k) the correct installation of its driver is essential. Detailed information can be found in the [osmo-fl2k wiki](https://osmocom.org/projects/osmo-fl2k/wiki). 

Step 1: Open a terminal and install the required build tools and libusb headers: 
```bash
sudo apt update
sudo apt install libusb-1.0-0-dev cmake git make gcc -y
```
Step 2: Clone the source code from the official Osmocom Gitea repository into a dedicated directory, e.g. ~/home/YOURUSERNAME/osmotools and build it: 
```bash
git clone https://gitea.osmocom.org/sdr/osmo-fl2k
mkdir osmo-fl2k/build
cd osmo-fl2k/build
cmake ../ -DINSTALL_UDEV_RULES=ON
make -j$(nproc)
sudo make install
sudo ldconfig
```
Step 3: Reload Udev Rules to allow non-root users to access the device:
```bash
sudo udevadm control -R
sudo udevadm trigger
```

### 4.4 Windows

1. Install Python 3 from [python.org](https://www.python.org/) and run `pip install -r requirements.txt` in the program directory.
2. **For FL2K:** install the FL2K driver and the Windows build of osmo-fl2k (`fl2k_file.exe`), and download a Windows build of ffmpeg. Enter both paths in `config_sdr.yaml` (`fl2k_path`, `ffmpeg_path`).
3. Set `fl2k_upconverter` to `ffmpeg` or `native` (the `cpp` tool is not available on Windows).

Note: with `shutdown: true` in `config_sdr.yaml` the program also shuts down the **Windows PC** when it is closed via the shutdown button.

### 4.5 Preparing the STEMlab / Red Pitaya

The STEMlab needs a special firmware image. Download the image and follow its installation guide:

- Firmware image: **[STEMlab125 COHIRADIA V1.0](https://cohiradia.radiomuseum.org/download/software/cohiradia_STEMLAB125_v1.0.img)**
- Installation guide: **[COHIRADIA pages](https://www.cohiradia.org/de/docs/getting_started/installation/raspberry-pi-stemlab-linux-cohi-player-mini)**

The STEMlab is found automatically on the local network (leave `address` empty or set it to `0.0.0.0`), or its IP address can be entered in `config_sdr.yaml`.

---

## 5. Configuration

All settings are stored in **`config_sdr.yaml`** in the program directory. Every entry is explained by comments in the file itself; this chapter gives an overview.

> Always start the programs **from the program directory** (e.g. `cd ~/cohi-player`), because `config_sdr.yaml` is read from the current working directory.

### 5.1 Quick setup with the configuration tools

The three basic settings – output hardware, program mode and display size – are most easily set with one of the two configuration tools. Both change only these entries and keep all comments in the file; a backup of the previous version is saved as `config_sdr.yaml.bak`.

**Graphical version** (touch-friendly, also suitable for the 3.5" display):

```bash
python3 cohi_config_gui.py
```

![Configuration tool](www/cohi_config_gui.png)

**Terminal version** (numbered menus, additionally lets you choose the language):

```bash
python3 cohi_config_setup.py
```

Both tools accept the path to a different configuration file as an optional argument. If a live stream mode is selected together with FL2K, the upconverter is set to `cpp` (the terminal version asks first).

### 5.2 Settings in `config_sdr.yaml`

**General**

| Key | Values | Meaning |
|---|---|---|
| `language` | `en` / `de` / `auto` | Language of the user interface, see 5.3 |
| `hwconfig` | `stemlab` / `fl2k` / `smisdr` / `smisdr_iq` | Output hardware |
| `program_variant` | `COHI-Player` / `COHI-Stream` / `COHI-Player+Stream` | Program mode |
| `display_variant` | `1` / `2` | `1` = 3.5" display (480×320), `2` = 7" or larger |
| `filename`, `filename2`, `filename3`, … | directory | Directories with the WAV recordings (any number; subdirectories are included, see 2.1) |
| `shutdown` | `true` / `false` | `true`: the shutdown button also shuts down the computer |
| `autovol` | number, typically `1.0` | Modulation level; only change it for unusually quiet or loud recordings |
| `agc_interval` | `0` or seconds | `0`: automatic level adjustment once at the start of each track. Values > 0 only write additional level measurements to the log file |
| `log_mode` | `session` / `append` / `off` | Log file `system_log.log`: new at every start / keeps growing / no log file |

**STEMlab**

| Key | Meaning |
|---|---|
| `address` | IP address of the STEMlab. Empty or `0.0.0.0` = search automatically on the local network; the address found is saved here |
| `stemlab_live_lo_freq` | Only for COHI-Stream: centre (LO) frequency in Hz, e.g. `1125000` |
| `stemlab_live_sample_rate` | Only for COHI-Stream: sample rate in Hz. **Recommended: `1250000`** – covers the whole medium wave band; higher rates can cause crackling |
| `stemlab_live_upconverter_path` | Optional path to `cohi_stemlab_live_upconverter` |

In COHI-Player+Stream the LO frequency and sample rate are taken from the WAV recording; the two `stemlab_live_…` entries are then ignored.

**FL2K**

| Key | Meaning |
|---|---|
| `fl2k_upconverter` | `cpp` (recommended, required for live streams), `native` (Python, sufficient on a Pi 5) or `ffmpeg` (high CPU load, mainly for Windows) |
| `fl2k_path`, `ffmpeg_path` | Optional paths to `fl2k_file` and `ffmpeg` (mainly for Windows) |
| `fl2k_cpp_upconverter_path` | Optional path to `cohi_native_upconverter` |
| `fl2k_live_gain_shift` | Only with `fl2k_upconverter: cpp` (and `smisdr`): output level of the COHI-Stream part. Each whole step changes the level by 6 dB: `2` = quiet, `1` = loud, `0` = loudest. With many stations at the same time the sum signal can clip, which is audible as distortion and intermodulation – then use a higher value. Fractions allow fine adjustment: `1.5` (default if the key is missing) is 3 dB below `1`, `1.25` is 1.5 dB below `1`. Fractional values need `cohi_native_upconverter` compiled from the current source (run `make` again). Does not affect WAV playback |

**smiSDR / parlioSDR**

| Key | Meaning |
|---|---|
| `smisdr_address` | IP address or host name of the device (default `127.0.0.1`) |
| `smisdr_data_port`, `smisdr_control_port` | TCP ports for the sample stream (default `1234`) and the width/rate commands (default `5000`). `smisdr_control_port: 0` switches the control port off, see 5.5 |
| `smisdr_sample_rate` | Output sample rate in MSps: `5`, `10`, `12.5` or `auto` (the lowest of these rates at which the recording fits) |
| `smisdr_format` | `8` = 8 bit native (int8), `816` = 8 bit values in 16 bit words (int16, little endian), `10` / `12` / `14` = DAC with 10 / 12 / 14 bit as int16 (little endian, full scale ±511 / ±2047 / ±8191), see 5.5 |
| `smisdr_offset` | Offset binary for DACs with unsigned input, for **all** `smisdr_format` values: `true` = unsigned (`2^(bits-1)` is added: +128 for `8` / `816`, +512 / +2048 / +8192 for `10` / `12` / `14`), `false` = signed (two's complement). Only for raw RF samples (`hwconfig: smisdr`); not used for `smisdr_iq` |
| `smisdr_iq_ref_clock` | Only for `hwconfig: smisdr_iq`: clock of the DUC gateware in Hz (default `50000000`), see 5.5.1 |
| `smisdr_mode_switch` | parlioSDR: switch the operating mode on the control port (default `true`), see "parlioSDR: operating mode" below. `false` = never ask, never switch |
| `smisdr_iq_dsp` | Only for `hwconfig: smisdr_iq`: `auto` (default) = soft DUC of the ESP32 if the device knows modes, else FPGA; `soft` = soft DUC demanded; `fpga` = keep the device in `mode raw` so that the in-band signalling reaches an FPGA |
| `smisdr_duc_commands` | Only for `hwconfig: smisdr_iq`: extra settings for the soft DUC, sent after the switch, e.g. `["duc width 8", "duc offset on"]` |
| `fl2k_cpp_upconverter_path` | Optional path to `cohi_native_upconverter` (is used for smisdr as well) |
| `fl2k_live_gain_shift` | Level of the COHI-Stream part, same meaning as for FL2K (see above) |

**Live streams and debugging**

| Key | Meaning |
|---|---|
| `live_stations_file` | Station list for COHI-Stream: a `.csv` or `.m3u` file, see 5.4 |
| `live_control_port` | UDP port (default `8888`, `0` = off) for remote control of the field strength of each live station, see 5.6 |
| `live_sferics_port` | UDP port (default `8889`, `0` = off) for the sferics / lightning simulation, see 5.6 |
| `live_noise_port` | UDP port (default `8890`, `0` = off) for the broadband noise floor of the live stations, see 5.6 |
| `debug_spectrum_window`, `debug_timedomain_window` | `true` opens additional windows with spectrum/waterfall and waveform of the output signal. Only with `display_variant: 2`; uses `pyqtgraph` (part of `requirements.txt`) |

The debug option is only working at Raspberry Pi OS / Linux.

Changes to `config_sdr.yaml` take effect after restarting the program.

### 5.3 Language

```yaml
language: en     # en = English, de = German, auto = follow the system language
```

With `auto`, a German system language selects German, every other language English. The log file is always written in English.

### 5.4 Station list for COHI-Stream

The station list can be a **CSV file** (5.4.1) or an **extended M3U file** (5.4.2). The format is recognised by the file extension (`.csv` or `.m3u` / `.m3u8`) – when loading and when saving.

#### 5.4.1 CSV list

The stations are stored in a CSV file (semicolon-separated, UTF-8). The column headers must be written exactly as shown (in German):

```csv
Frequenz;Bandbreite;Programmname;URL
558.0 kHz;4.5 kHz;Station A;https://example.com/stream-a.mp3
711.0 kHz;4.5 kHz;Station B;https://example.com/stream-b.m3u
```

| Column | Meaning |
|---|---|
| `Frequenz` | Carrier frequency with unit (`Hz`, `kHz` or `MHz`; decimal point or comma) |
| `Bandbreite` | Audio bandwidth with unit, e.g. `4.5 kHz`; the stream audio is low-pass filtered to this bandwidth (ffmpeg, approx. 24 dB/octave) |
| `Programmname` | Name shown in the program |
| `URL` | Address of the stream (direct stream or M3U playlist) |

An example list with 31 working internet radio stations (many of them with music of the 1920s–1960s) is included as **`Web-Streams.csv`** and is preset in `config_sdr.yaml`. Internet streams change their addresses from time to time – if a station stays silent, check its URL.

The `URL` of a station can also be a local **M3U playlist**. If it contains two or more entries (local files and/or web addresses), the entries are played one after another as an endless playlist. A remote M3U (as used by many radio stations as a pointer to the real stream) and a playlist with a single entry use the first entry only.

#### 5.4.2 Extended M3U list (stations and playlists in one file)

If many stations with many titles are to be maintained, it is easier to keep everything in **one** M3U file instead of a CSV list plus one M3U file per station. Per station there is a `#PLAYLIST` block:

```m3u
#EXTM3U
#EXTPARAM_BW: 7
#EXTPARAM_SILENCE: 2

#PLAYLIST: Station A
#EXTGRP: 576
#EXTINF:-1,Artist 1-Title 1
https://example.com/audio/title1.mp3
#EXTINF:-1,Artist 2-Title 2
https://example.com/audio/title2.mp3

#PLAYLIST: Station B
#EXTGRP: 648
#EXTPARAM_BW: 6
#EXTINF:-1,Artist 3-Title 3
/home/pi/music/title3.mp3
```

| Line | Meaning |
|---|---|
| `#PLAYLIST:<name>` | Starts a station; the name is shown in the program |
| `#EXTGRP:<kHz>` | Carrier frequency of the station in kHz |
| `#EXTPARAM_BW:<kHz>` | Optional, directly after `#PLAYLIST`: audio bandwidth of this station (low-pass filter on the stream audio) |
| `#EXTINF:-1,<artist>-<title>` | Title line (the text is only used for display/editing) |
| file or web address | The audio source; the entries of a station are played one after another as an endless playlist. A single web address is played as a live stream |

**Global parameters.** Optional lines of the form `#EXTPARAM_<NAME>: <value>` **before the first `#PLAYLIST`** apply to the whole file. They take **priority** over the values in `config_sdr.yaml`; a missing (or invalid) parameter simply leaves the value from `config_sdr.yaml` or the default in effect. Invalid values are noted in the log file.

| Parameter | Unit | Meaning in COHI-Stream |
|---|---|---|
| `#EXTPARAM_BW` | kHz | Default audio bandwidth of the stations (low-pass on the stream audio) |
| `#EXTPARAM_FILEPREFIX` | text | Put in front of every entry that is not already a complete web address or absolute path, e.g. `https://example.com/audio/` or `/home/pi/music/` (plain concatenation – include the trailing `/`). The spelling `#EXTPARAM_FILEPREXIX` is accepted as well |
| `#EXTPARAM_LOFREQ` | kHz | STEMlab with COHI-Stream: LO frequency, replaces `stemlab_live_lo_freq` |
| `#EXTPARAM_SAMPLERATE` | kHz | STEMlab with COHI-Stream: sample rate, replaces `stemlab_live_sample_rate` (one of the rates supported by the STEMlab) |
| `#EXTPARAM_SILENCE` | s | Pause between two titles of a playlist |
| `#EXTPARAM_MODDEPTH` | 0 … 1 | Modulation depth of the live stations (default `0.8`; `80` is read as 80 %). STEMlab: set directly. FL2K and smiSDR: the level of the live part changes in proportion to `MODDEPTH / 0.8` (relative to `fl2k_live_gain_shift`) |
| `#EXTPARAM_RECLENGTH`, `#EXTPARAM_OUTPUTFILE` | | Ignored by COHI-Stream |

Notes:

- LO frequency and sample rate are applied when the program starts. If a list with different values is loaded later, they take effect after a restart (a note is shown in the status line). In COHI-Player+Stream both are taken from the WAV recording; the entries are then ignored. For STEMlab with COHI-Stream the entries `stemlab_live_lo_freq` and `stemlab_live_sample_rate` must still be present in `config_sdr.yaml`.
- Pauses between titles need `ffmpeg`.
- An M3U list is saved again in the same format (including the global parameters). When a station with several entries is edited in the station editor, its playlist is kept as long as the URL field is not changed; a changed URL replaces the whole playlist by that single address. Saving as CSV keeps only the first address of each station.

The list can be loaded, edited and saved directly in the program (buttons *Load*, *Save*, *Edit*). The program remembers the last list used and loads it again at the next start; `live_stations_file` is only used if no list has been loaded before. Faulty lines are skipped and noted in the log file.

### 5.5 smiSDR / parlioSDR (and fl2k_tcp)

With `hwconfig: smisdr` COHI-Player feeds a [smiSDR / parlioSDR](https://github.com/radiolab81/smisdr) with ready-made RF samples, using the same network interface as the COHIRADIAStreamer (classic mode, not the I/Q in-band mode):

1. For every recording the player sends `width 8` (or `width 16` for `smisdr_format: 816`, `10`, `12` and `14`) and `rate 5.0`, `rate 10.0` or `rate 12.5` to the **control port** (TCP, one short connection per command).
2. Then it opens one connection to the **data port** and streams the RF samples in real time. The output of `cohi_native_upconverter` is paced to the real time of the output rate in all three program modes (100 ms lead, no burst after a gap); the player is slowed down by the pipe accordingly, so that pause and track change take effect without a long lag.

The digital upconversion is done by the same C++ tool as for FL2K (`cohi_native_upconverter`, compile with `make`), which is started with a target rate of exactly 5, 10 or 12.5 MHz. Without the new option `--output-bits` the tool behaves exactly as before (8 bit, byte-identical output, also for FL2K); only for `smisdr_format: 10`, `12` and `14` the player adds `--output-bits 10|12|14`. All three program modes (COHI-Player, COHI-Stream, COHI-Player+Stream) are supported; on Windows only COHI-Player.

Which rate is possible depends on the recording: the highest signal frequency (centre frequency + sample rate / 2) must lie below 95 % of the Nyquist frequency of the output rate, i.e. below approx. 2.4 MHz at 5 MSps, 4.75 MHz at 10 MSps and 5.9 MHz at 12.5 MSps. Longwave and mediumwave recordings need only 5 MSps. If the recording does not fit the configured rate, an error is shown; `smisdr_sample_rate: auto` chooses the rate automatically.

**parlioSDR: operating mode.** parlioSDR has two modes on its control port: `mode duc` (the ESP32 mixes the I/Q stream up in software and replaces the FPGA) and `mode raw` (the stream goes 1:1 to the DAC: finished RF samples, or I/Q with in-band signalling for a real FPGA behind the ESP32). The player asks `mode` and switches by itself, *before* it opens the data connection (a switch ends a running data connection; the answer comes after the switch is complete, `mode raw` can take up to 3 s):

| `hwconfig` / `smisdr_iq_dsp` | device in `raw` | device in `duc` | device without modes (smiSDR on a Pi) |
|---|---|---|---|
| `smisdr` | as is, then `width`, `rate` | `mode raw`, then `width`, `rate` | `width`, `rate` as before |
| `smisdr_iq`, `auto` (default) | `mode duc`, no width / rate, then `smisdr_duc_commands` | as is, `smisdr_duc_commands` | `width 16`, `rate` as before |
| `smisdr_iq`, `soft` | as `auto` | as `auto` | **error** (no software DUC) |
| `smisdr_iq`, `fpga` | `width 16`, `rate` | `mode raw`, then `width 16`, `rate` | as before |

In the soft DUC mode `width` and `rate` are not sent (the device ignores them, the rate comes from the in-band command `R`). DAC width, offset and gain of the soft DUC are settings of the ESP32 (`duc width 8|16`, `duc offset on|off`, `duc gain auto|<x>`); they stay there or are sent with every start through `smisdr_duc_commands`. With `smisdr_control_port: 0` or `smisdr_mode_switch: false` nothing is asked or switched.

**Hardware with a fixed configuration:** if the target hardware is already set to its rate and width and has no (or no needed) control port, set `smisdr_control_port: 0`. The player then starts without touching port 5000 - no width/rate commands are sent and the control port is not tested at start. Because nothing can be set on the device any more, `smisdr_sample_rate` must then be given explicitly (not `auto`) and, together with `smisdr_format`, has to match the hardware; recordings that do not fit the fixed rate are reported as an error.

**Sample formats and DAC width:**

| `smisdr_format` | Command `width` | Data on the data port |
|---|---|---|
| `8` | 8 | int8, ±127 (with `smisdr_offset: true` unsigned 1…255) |
| `816` | 16 | int16 little endian, values in the 8 bit range (±127; with `smisdr_offset: true` 1…255) |
| `10` / `12` / `14` | 16 | int16 little endian, full scale ±511 / ±2047 / ±8191 (with `smisdr_offset: true` unsigned 16 bit words 1…1023 / 1…4095 / 1…16383) |

**Offset binary (`smisdr_offset: true`)** adds the middle of the range, `2^(bits-1)`, to the signed samples (128 / 128 / 512 / 2048 / 8192), so that the DAC middle, i.e. silence and the pause, is that value. It acts on every format in the same way; with `smisdr_format: 8` it is the former "DC offset +128". The in-band signalling of `smisdr_iq` is not affected (always 14 bit two's complement; the DUC applies width and offset).

With `10`, `12` and `14`, `cohi_native_upconverter --output-bits N` scales the already existing mixer result to the larger full scale. At the same signal level the waveform is therefore identical to the 8 bit output (the 8 bit output equals the N bit output shifted right), only the quantisation is finer. The debug windows always receive an 8 bit copy.

Notes on the wide formats:

- **Data rate:** two bytes per sample (also for `816`), i.e. 10 / 20 / 25 MByte/s (80 / 160 / 200 Mbit/s) at 5 / 10 / 12.5 MSps. Fast Ethernet (100 Mbit/s) is only sufficient at 5 MSps; at 10 and 12.5 MSps a Gigabit connection is required.
- **Resolution of the signal:** measurements of the existing DSP chain (interpolation, FIR filter, mixer) with a 1 MHz test carrier at 5 MSps showed an SNR of approx. 59 dB (8 bit), 64 dB (10 bit) and 65 dB (12 and 14 bit) in a 200 kHz band around the carrier, and a spurious-free range of approx. 70 dB. Beyond 10 bit the output quantisation therefore is no longer the limiting factor; the remaining limit comes from the existing DSP chain (most likely the interpolation/filter structure - a finer sine table made no difference in a test). 12 and 14 bit DACs can be driven with their full word width, but the signal does not get 12 or 14 bit of dynamic range from that.

**fl2k_tcp as a “fake” smiSDR/parlioSDR**: While the COHI Player's pure fl2k mode uses the fl2k_file playback process, a remote or local fl2k_tcp process from the osmo-fl2k package can be used as a “fake” smiSDR/parlioSDR for testing purpose. All methods using raw RF samples over TCP/IP.

To do this, set the output hardware to smisdr in the config_sdr.yaml file. 

```bash
hwconfig: smisdr
```

For a local fl2k_tcp process, leave the IP address set to localhost (127.0.0.1); otherwise, make changes here:

```bash
# IP address (or host name) of the smiSDR / parlioSDR:
smisdr_address: 127.0.0.1

```

An fl2k_tcp process is not normally configured dynamically via port 5000, which is why smisdr_control_port is set to 0. Select a sample rate of 10 MSps and an 8-bit (native) format.


```bash
# TCP ports of the device (data = sample stream, control = width/rate).
# smisdr_control_port: 0 switches the control port OFF - for target hardware
# that is already fixed to its rate and width. Then nothing is sent to it,
# smisdr_sample_rate and smisdr_format must match the hardware, and
# smisdr_sample_rate must not be "auto".
smisdr_data_port: 1234
smisdr_control_port: 0

# Output sample rate in MSps - exactly one of:
#   5    - 5 MSps (all of LW/MW and the lower part of SW)
#   10   - 10 MSps (up to approx. 4.7 MHz)
#   12.5 - 12.5 MSps (needed above approx. 4.7 MHz, e.g. SW bands)
#   auto - the lowest of these rates at which the recording fits
#          (not possible without control port)
smisdr_sample_rate: 10

# Sample format on the data port:
#   8   - 8 bit native (int8)
#   816 - 8 bit values in 16 bit words (int16, little endian)
smisdr_format: 8
```

Start the fl2k_tcp process and socat before (!) establishing the connection with COHI-Player-Universal

```bash
socat -u TCP4-LISTEN:1234,reuseaddr TCP4-LISTEN:1235,reuseaddr
sudo fl2k_tcp -s 10000000 -p 1235

```

#### 5.5.1 smiSDR / parlioSDR with FPGA DUC: baseband I/Q (`hwconfig: smisdr_iq`)

For devices with the DUC gateware ([smisdr/gateware](https://github.com/radiolab81/smisdr/tree/main/gateware), smiSDR, parlioSDR, rmiiSDR) the player does not send ready-made RF samples, but only the **I/Q baseband at its own sample rate**. NCO, rate conversion and mixing to the RF carrier are done by the FPGA. The host needs no `cohi_native_upconverter`, and the network data rate is only that of the baseband (250 kSps → approx. 8 MBit/s). All three program variants are supported:

| Variant | Source of the baseband | NCO / input rate of the DUC |
|---|---|---|
| COHI-Player | I/Q of the WAV file | centre frequency and sample rate from the WAV header |
| COHI-Stream | internet stations, mixed by `cohi_stemlab_live_upconverter` (as for the STEMlab) | `stemlab_live_lo_freq` / `stemlab_live_sample_rate` or `LOFREQ` / `SAMPLERATE` of the station list |
| COHI-Player+Stream | WAV baseband + stations, added in the baseband | from the WAV header |

The transfer follows the in-band protocol of the gateware (`gateware/README.md`):

1. For every track whose centre frequency or sample rate differs from the previous one, the player sends `width 16` and `rate <MSps>` to the **control port** (TCP, one short connection per command). The bus rate is **twice** the I/Q sample rate, because I and Q are sent one after the other (250 kSps → `rate 0.5`, 500 kSps → `rate 1.0`, 1.25 MSps → `rate 2.5`).
2. It then opens the **data port** and sends, in-band at the start of the stream, two commands: `S` (NCO frequency = centre frequency / LO) and `R` (sample rate of the I/Q data). Both carry a 32 bit phase tuning word `f / ref_clk * 2^32`.
3. The I/Q samples follow as 16 bit little endian words with a 2 bit tag (bit 15:14 = `00` for I, `01` for Q) and 14 bit signed data. WAV samples (16 bit) are reduced to 14 bit with the level adjustment of the player (`autovol`, AGC) and limited to the 14 bit range. Pauses and the muted WAV player send I/Q zero samples, so the stream continues.

The output is paced to the real time of the baseband in the same way as the RF output of `hwconfig: smisdr` (100 ms lead, no burst after a gap); one I/Q sample are two bus words, so the bus runs at twice the sample rate. This keeps the buffers of the device from running over.

```yaml
hwconfig: smisdr_iq
program_variant: COHI-Stream          # or COHI-Player / COHI-Player+Stream
smisdr_address: 192.168.1.50
smisdr_data_port: 1234
smisdr_control_port: 5000
stemlab_live_lo_freq: 1125000         # only COHI-Stream (like for the STEMlab)
stemlab_live_sample_rate: 1250000     # only COHI-Stream; 250000 / 500000 / 1250000
# smisdr_iq_ref_clock: 50000000
```

- `smisdr_address`, `smisdr_data_port` and `smisdr_control_port` are shared with `hwconfig: smisdr`. With `smisdr_control_port: 0` no width/rate commands are sent; the device must then already be set to 16 bit and to twice the sample rate of the baseband.
- `smisdr_iq_ref_clock`: clock of the gateware in Hz. The gateware runs with 50 MHz by default, which allows RF up to 25 MHz; with a PLL clock (e.g. 250 MHz) enter the real value here, otherwise frequency and sample rate would be wrong (the rate thresholds of the gateware must then fit the clock, too). The highest signal frequency (centre frequency + sample rate / 2) must lie below 95 % of half the clock (23.75 MHz at 50 MHz), otherwise an error is shown.
- The DUC gateware knows exactly **three input rates: 250 kSps, 500 kSps and 1.25 MSps** (it selects them by thresholds on the rate word). Recordings or settings with any other sample rate are refused with an error message, because the gateware would play them at the wrong speed and frequency.
- COHI-Stream and COHI-Player+Stream need the compiled `cohi_stemlab_live_upconverter` (`make`, or `stemlab_live_upconverter_path`), the same tool and the same station lists as for the STEMlab, and `ffmpeg` for the decoders. LO frequency and sample rate: see the table above; the station frequencies must lie within LO ± sample rate / 2.
- Level: the live upconverter delivers carriers with peaks of up to approx. 1.8 times the carrier amplitude. The 14 bit interface is therefore driven such that the sum of the live stations (and in COHI-Player+Stream additionally the WAV baseband) has headroom; the WAV baseband keeps the level it has in COHI-Player. If the sum would still overload the interface, a slow peak limiter reduces the gain (message `level limiter active` in the log file) instead of clipping, which would produce heterodyne whistles. The field strength control (see 5.6) and `autovol` work as usual.
- The debug windows (spectrum/waterfall, waveform) work as with the STEMlab: they show the complex baseband around the centre frequency.

### 5.6 Remote control of the station field strength (AMWaveSynth protocol)

In COHI-Stream and COHI-Player+Stream the field strength of every live station can be changed in real time over the network, using the same protocol as [AMWaveSynth](https://github.com/radiolab81/AMWaveSynthPropagationSimulator). This allows, e.g., the AMWaveSynthPropagationSimulator to simulate band openings and closings around sunrise/sunset.

- The C++ upconverter listens on the UDP port `live_control_port` (default `8888`, all network interfaces; `0` switches it off).
- One text datagram per command: `FREQ_HZ:GAIN`, e.g. `603000:0.35`.
- The station is identified by its carrier frequency in Hz (tolerance < 1 Hz, as in the station list; `603.0 kHz` = `603000`). Frequencies that match no station are ignored.
- `GAIN` scales carrier and modulation of the station together: `1.0` = unchanged (start value), `0` = station silent, negative values are treated as `0`.
- Works with `stemlab`, `fl2k` (upconverter `cpp`) and `smisdr`.

Test from a shell:

```bash
echo -n "603000:0.3" | nc -u -w0 127.0.0.1 8888
```

**Sferics / lightning simulation** (`live_sferics_port`, default `8889`, `0` = off): one datagram `AMPLITUDE:DURATION_MS` per lightning, e.g. `800:12.5`. A noise burst with an exponentially decaying envelope (falling to 1 % after `DURATION_MS`) is added to the RF signal. `AMPLITUDE` is relative to a carrier with gain 1.0 (`AMPLITUDE/128` = peak noise level), as in AMWaveSynth; with FL2K / smiSDR the burst follows the live level set by `fl2k_live_gain_shift`, like the carriers; very high values are clipped by the DAC width. Active only while live stations are running. With STEMlab the noise is generated as complex noise inside the transmitted band, so the same value is not exactly the same level as with FL2K / smiSDR - adjust the amplitude by ear.

```bash
echo -n "800:12.5" | nc -u -w0 127.0.0.1 8889
```

**Noise floor** (`live_noise_port`, default `8890`, `0` = off): one datagram `SNR_DB[:BW_KHZ[:TILT]]` or `off`, e.g. `35`, `35:9` or `35:9:1`. `SNR_DB` is the ratio of an unmodulated carrier with gain 1.0 to the noise in the reference bandwidth `BW_KHZ` (default 9 kHz); `off` (or 100 dB and more) switches the noise off, it is off until the first command. Without `TILT` (or with `TILT` = `0`) it is continuous white noise (Gaussian approximation) over the whole transmitted band, in front of the DAC scaling, so it works for every DAC width and also dithers the quantisation of 8 bit outputs. Like the sferics it follows the live level (`fl2k_live_gain_shift`) and is active only while live stations are running; the noise of a band recording in COHI-Player+Stream is not changed, so only the live part gets the extra noise. With STEMlab / `smisdr_iq` the noise is complex baseband noise within the transmitted band (SNR relative to the carrier in the same bandwidth). Typical values: 40-50 dB local station by day, 20-30 dB in the evening, below 20 dB for night-time DX; at 8 bit the quantisation noise limits the usable SNR to roughly 45-50 dB.

```bash
echo -n "35" | nc -u -w0 127.0.0.1 8890
echo -n "off" | nc -u -w0 127.0.0.1 8890
```

**Spectral tilt** (`TILT` = `1`, optional 3rd field, same protocol and model as the AMWaveSynth modulators): man-made noise falls with frequency according to ITU-R P.372 (`Fam = c - d*log10(f)`, `d` = 27.7, i.e. power density ~ f^-2.77) instead of being white. The model is two cascaded one-pole low-passes at 150 kHz and 400 kHz (flat below 150 kHz). `SNR_DB` then applies at **1 MHz** (the reference frequency of the P.372 values): the noise is stronger below, weaker above, e.g. at 600 kHz roughly +8 dB and at 1.6 MHz roughly -8 dB relative to 1 MHz. `TILT` = `0` switches back to white at runtime, a datagram without the 3rd field is always white (backward compatible). Realisation: `cohi_native_upconverter` generates a real signal directly on the transmit frequency and uses the two one-pole filters exactly as in AMWaveSynth. `cohi_stemlab_live_upconverter` works in complex baseband around the LO, so the low-passes (at RF 0 Hz) cannot be built as one-pole filters there; it applies a 17-tap complex FIR to the white noise whose magnitude response follows the same model over the absolute frequency `LO + f_baseband` (deviation from the model about 0.8 dB rms for the default `stemlab_live_lo_freq` / `stemlab_live_sample_rate`; larger only for a very wide band reaching 0 Hz RF). The FIR costs 17 complex multiply-accumulates per output sample and is only active with `TILT` = `1`. Implementation notes and constants (`NOISE_TILT_*`) are documented at the noise code in both `.cpp` files.

```bash
echo -n "35:9:1" | nc -u -w0 127.0.0.1 8890
```

A small generator with location x time-of-day profiles and slow level drift is available as `noise_generator.py` in the AMWaveSynth project (`amtxgui/`); it works here unchanged (`-i <IP of the player> -p 8890`), including its `--tilt` option.

Note: the values are held in the running upconverter process only. It is restarted when the station list is changed (and in COHI-Player+Stream when the recording / sample rate changes); the gains then return to `1.0` and the noise floor to `off` until the next command, so the simulator / generator should repeat its values periodically.

---

## 6. Usage

### 6.1 Starting the program

After installation with the installer: double-click the desktop icon **COHI-Player** (basic settings: **Config COHI**).

Manually:

```bash
cd ~/cohi-player
python3 cohi_player_main.py
```

(after installation with the installer: `cd ~/COHIRADIA/COHI-Player`; with a virtual environment start it with `~/COHIRADIA/venv/bin/python cohi_player_main.py`)

The program connects to the output hardware (with STEMlab: searches for it on the network if necessary), scans the WAV directories and starts the output. The status line shows the connection state; details are written to `system_log.log`.

### 6.2 COHI-Player

- **WAV file list** (only with `display_variant: 2`): all recordings found, with duration and source (`(1)` = `filename`, `(2)` = `filename2`, …). Clicking a line starts that recording. On the 3.5" display the name of the current recording is shown instead.
- **Previous WAV / Next WAV / Restart:** change the recording or start it again from the beginning.
- **Pause / Continue:** interrupt and resume playback.
- **Time slider:** jump to any position within the recording.
- **Shutdown / Quit:** ends the program after a confirmation prompt. With STEMlab the button is labelled *Shutdown* and also shuts down the STEMlab; with `shutdown: true` the computer is shut down as well.

### 6.3 COHI-Stream

- The table shows all stations of the station list with frequency, bandwidth and a status indicator (green = stream is running, red = no data).
- **Load / Save:** open another station list (CSV or M3U) or save the current one (in the format of the loaded list; the file extension decides).
- **Edit** (or double-tap a line): opens the station editor to add, modify or delete a station. Changes take effect immediately.
- When the program is closed with unsaved changes, it asks whether they should be saved.

### 6.4 COHI-Player+Stream

Combines the controls of 6.2 and 6.3. The **ON/OFF** switch mutes or unmutes all live stream carriers without interrupting the WAV playback. On the 3.5" display, the arrow buttons (▶ / ◀) switch between the player half and the stream half of the window.


## 7. WAV file format

COHI-Player replays I/Q recordings (16-bit, stereo = I and Q) with an SDR header:

- **"auxi"** – the format of SDRuno and other SDR programs. Centre frequency and sample rate are taken from the header. Long recordings can be split into several files that are linked via the header entry "nextfilename".
- **"rcvr"** – an alternative SDR header format.

The sample rate of the recording must be supported by the output hardware; for STEMlab these are 20, 50, 100, 250, 500, 1250 and 2500 kHz. Please also note the file naming rule in section 2.1 (`_0.wav`).

---

## 8. Troubleshooting

| Problem | Cause / solution |
|---|---|
| The C++ tool crashes immediately or the program reports a crash (e.g. SIGILL) | The tool was compiled on a different Raspberry Pi model. Run `make clean && make` on this device. |
| "C++ tool not found" | The C++ tools have not been compiled yet: run `make` in the program directory. |
| No WAV files are found | File names must end with `_0.wav` (lower case on Linux); check `filename`, `filename2`, … in `config_sdr.yaml`. |
| Crackling with STEMlab in COHI-Stream | Use `stemlab_live_sample_rate: 1250000` instead of `2500000`. |
| Audio stutters or the player runs ahead of the sound with smiSDR / parlioSDR | The output is paced in `cohi_native_upconverter.cpp` (`PACE_LEAD_S`, default 0.100 s, and `PACE_MAX_BEHIND_S`, default 0.250 s, once in the COHI-Player and once in the COHI-Stream/Player+Stream part); for `smisdr_iq` the same values are `PACING_LEAD_S` / `PACING_MAX_BEHIND_S` in `smisdr_iq_backend.py`. A larger lead tolerates more network jitter but delays pause and track change; recompile with `make` after a change. |
| smiSDR/parlioSDR is not reachable | Check `smisdr_address` and the ports in `config_sdr.yaml` and that the device is running; the control port is tested at program start. |
| "recording does not fit the smisdr output rate" | Set a higher `smisdr_sample_rate` or `auto` (see 5.5). |
| STEMlab is not found | Check the network connection and the STEMlab firmware; alternatively enter the IP address in `address`. |
| A live station stays silent (red status) | The stream address may have changed – check the URL in the station list. |
| Live stations (COHI-Stream) are distorted or sound as if intermodulating, or are too quiet with FL2K / smiSDR | Adjust `fl2k_live_gain_shift` (higher = quieter, see 5.2); fractions such as `1.25` or `1.5` allow fine steps |
| A playlist in the M3U list stops after the first title or restarts | Make sure the station has at least two entries; for local playlists with web addresses the connection must stay available. Check the log file for the line “recognized as playlist” |
| Standard buttons (Yes/No) remain English with `language: de` | Install `qttranslations5-l10n`. |
| High CPU load with FL2K | Use `fl2k_upconverter: cpp`. |

For any problem, the log file `system_log.log` in the program directory is the first place to look (with `log_mode: append` it covers several program runs).

---

## 9. Author and license

**Author:** Claus Peter Gallenmiller – cpg-radio@gmx.de

COHI-Player-Universal is free software: you can redistribute it and/or modify it under the terms of the **GNU General Public License, version 3** as published by the Free Software Foundation. It is distributed in the hope that it will be useful, but **without any warranty**; see the file [LICENSE](LICENSE) for details.

This project uses, among others: [PyQt5](https://www.riverbankcomputing.com/software/pyqt/), [NumPy](https://numpy.org/), [PyYAML](https://pyyaml.org/), [Paramiko](https://www.paramiko.org/), [python-zeroconf](https://github.com/python-zeroconf/python-zeroconf), [psutil](https://github.com/giampaolo/psutil), [FFmpeg](https://ffmpeg.org/) and [osmo-fl2k](https://osmocom.org/projects/osmo-fl2k).
