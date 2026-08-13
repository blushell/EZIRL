# Easy IRL Stream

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

## Setup

Add an **Easy IRL Stream** source to a scene and configure it in its properties:
protocol (RTMP/SRT), port, stream key, disconnect and low-bitrate actions,
SRTLA, DuckDNS and webhooks.

Port forwarding help and your local/external IP are available via
*Tools → Easy IRL Stream - Help* or the **Open Help & Network Info** button in
the source properties.

## License

This project is licensed under the [GNU General Public License v2.0](LICENSE).
