# EZIRL

## Unreleased — Local Settings

### OBS Studio 33
- **Built against OBS 33.0.3** with obs-deps 2026-10-23 (FFmpeg 8, Qt 6.11). OBS 33 is now the minimum version; OBS refuses to load a plugin built for a newer release, so this build won't load in OBS 32.
- **New plugin location** — OBS 33 marks plugins in the old `obs-plugins/64bit` folder as Legacy and OBS 34 stops loading them. The Windows installer now installs to `C:\ProgramData\obs-studio\plugins\ezirl\` and removes the old copy from the OBS program folder. The Windows zip and Linux tarball now contain an `ezirl` folder for the new per-plugin layout, and `cmake --install` on Linux targets `obs-modules/plugins`.
- **Linux builds run on Ubuntu 26.04**, since the OBS PPA dropped 24.04.

### Changes
- **All settings are configured in the plugin** — The stools.cc web dashboard has shut down, so the API token, the login button and the background settings sync were removed. Protocol, port, stream key, SRT/SRTLA options, disconnect and low-bitrate actions, DuckDNS and webhooks are now edited directly in the source properties and stored in the scene collection.
- **Scene and source pickers** — Scene/overlay fields are drop-downs populated from the current OBS scene collection, and stay editable so names that don't exist (yet) are preserved.
- **Removed the mandatory update check** and the update/SSL dialogs that existed only for the web API.
- **Ingest restarts on change** — Changing protocol, port, stream key, passphrase, stream ID, latency or SRTLA settings restarts the built-in server automatically (debounced so typing doesn't stutter OBS).

### Latency & A/V sync
- **Frames are timed from the stream's own timestamps** instead of from when decoding happened to finish. Video and audio share a single anchor, which removes the audio drift that built up over a long stream and lets OBS pace frames properly.
- **Faster connect and less buffering** — Stream probing is clamped and the demuxer runs in low-delay mode, so the picture appears sooner after the phone starts sending and the end-to-end delay is lower.
- **Low-delay decoding** — The decoder now uses slice threading scaled to the CPU instead of a fixed two frame-threads, which removes the extra frames of delay frame threading introduced.

### Performance
- **Less work per frame** — Decode buffers and the colour conversion matrix are reused instead of being allocated and recomputed for every frame, leaving more headroom before a busy CPU starts causing dropped packets.
- **10-bit streams no longer get converted** — P010 and 10-bit 4:2:0 are passed straight to OBS instead of being downconverted to 8-bit.
- **Correct colour levels** — Full-range video is now detected from what the stream actually signals, fixing washed-out or crushed levels from phone encoders.
- **Larger SRTLA socket buffers** — The bonding proxy no longer relies on the small default UDP buffer, reducing packet loss during high-bitrate bursts.

### Usability
- **The connect URL is shown in the source properties** — Both the local-network and internet addresses are displayed ready to paste into Moblin or Larix, with a copy button. They account for SRTLA using its own port.
- **SRT passphrase validation** — A passphrase outside 10–79 characters is silently ignored by SRT; the properties panel now says so instead of leaving you with a phone that won't connect.
- **Tooltips** on latency, SRTLA port, thresholds, delays, DuckDNS, webhook and custom command, and the two "Delay" fields now have distinct names.
- **Stream Monitor is a proper dock** — It appears under View → Docks and remembers its position across restarts. IP and server lines can be selected and copied.
- Help dialog: the DuckDNS example and window title are now localized.

---

## v1.1.1 — SSL Fix

### Bug Fixes
- **Fixed SSL connect errors on IPv6 networks** — Forced IPv4 resolution (`CURL_IPRESOLVE_V4`) to avoid broken IPv6 TLS handshakes that caused `SEC_E_INVALID_TOKEN` errors with Schannel.
- **Additional SSL hardening** — TLS 1.2 is enforced as both minimum and maximum version, Schannel revocation checks are disabled (`CURLSSLOPT_NO_REVOKE`), and HTTP/1.1 is forced to prevent ALPN-related handshake failures with MITM proxies.

### Improvements
- **Verbose curl logging** — All HTTPS requests now log the full TLS handshake process (DNS resolution, IP used, SSL backend, cipher, errors) to the OBS log for easier diagnostics.
- **curl version info on startup** — The OBS log now shows the curl version and SSL backend when the plugin loads.

---

## v1.1.0 — Update Check, Watermark & SSL Fix

### New Features
- **Mandatory update check** — The plugin checks for updates on startup. If a newer version is available, a dialog is shown, the download page opens, and the plugin stays disabled until updated.
- **Watermark for free users** — Non-Patreon users now see a small "Easy IRL Stream - stools.cc" watermark in the bottom-right corner of the video. Patreon supporters get it removed automatically via the server API.
- **SSL error dialog** — When the plugin can't connect to stools.cc due to TLS/SSL issues, a one-time dialog now explains possible causes (antivirus HTTPS scanning, firewall, VPN) with the detailed error message.

### Bug Fixes
- **Fixed SSL connect errors** — Disabled certificate verification and forced TLS 1.2 to work around Schannel `SEC_E_INVALID_TOKEN` errors caused by antivirus HTTPS inspection or TLS 1.3 incompatibilities. Added `CURLOPT_ERRORBUFFER` for detailed error diagnostics in the OBS log.

### Improvements
- **Patreon hint in FAQ** — The Help & FAQ dialog now includes an entry explaining the watermark and linking directly to the Patreon checkout page.

---

## v1.0.1 — Bug Fixes & Improvements

### Bug Fixes
- **Fixed HTTPS webhooks** — Webhooks to `https://` URLs were silently failing because the plugin used raw TCP sockets without TLS. Replaced with libcurl, which properly handles HTTPS, and added connect/request timeouts to prevent hangs.
- **Fixed shared decoder counters** — Debug counters for video packets/frames were shared across all source instances (static variables). They are now per-source and reset on each new connection.
- **Fixed SRT streamid not applied** — The `streamid` setting was loaded from the remote config but never actually appended to the SRT listener URL. It is now included when set.

### Improvements
- **Enriched webhook payload** — Webhook POST body now includes `bitrate_kbps`, `uptime_sec`, `video_width`, `video_height`, and `video_codec` alongside the existing `event`, `source`, and `timestamp` fields.
- **IP addresses in Stream Monitor** — The monitor dock now shows your local (LAN) and external (WAN) IP at the bottom, so you don't have to open the Help dialog to check them.
