# EZIRL

OBS Studio plugin for IRL streamers. Receives an RTMP or SRT stream directly in OBS and automatically reacts to connection events.

## Features

- Built-in RTMP/SRT server — no external server needed
- Automatic scene switching on disconnect or low quality
- Overlay control, recording control, webhooks & custom commands
- SRTLA support (bond WiFi + mobile data)
- Real-time stream monitor dock
- DuckDNS integration
- Cross-platform (Windows, macOS, Linux)
- Fully offline — everything is configured in the source properties, no account or web service required

## Requirements

OBS Studio 33.0 or newer.

## Install

- **Windows:** run the installer, or extract the zip into `C:\ProgramData\obs-studio\plugins\`
  so you end up with `plugins\ezirl\ezirl.dll`.
- **macOS:** move `ezirl.plugin` into `~/Library/Application Support/obs-studio/plugins/`.
- **Linux:** extract the tarball into `~/.local/share/obs-studio/plugins/`
  so you end up with `plugins/ezirl/ezirl.so`.

Older versions went into the OBS program folder (`obs-plugins/64bit`). OBS 33 flags
plugins there as *Legacy* and OBS 34 stops loading them, so remove any old copy.

## Setup

Add an **EZIRL** source to a scene and configure it in its properties:
protocol (RTMP/SRT), port, stream key, disconnect and low-bitrate actions,
SRTLA, DuckDNS and webhooks.

Port forwarding help and your local/external IP are available via
*Tools → EZIRL - Help* or the **Open Help & Network Info** button in
the source properties.

## License

This project is licensed under the [GNU General Public License v2.0](LICENSE).
