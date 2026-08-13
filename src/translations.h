#pragma once

#include <obs.h>

static inline int tr_is_de(void)
{
	const char *loc = obs_get_locale();
	return loc && loc[0] == 'd' && loc[1] == 'e';
}

static inline const char *tr_source_name(void)
{
	return "Easy IRL Stream";
}

/* ---- Connection ---- */

static inline const char *tr_protocol(void)
{
	return tr_is_de() ? "Protokoll" : "Protocol";
}

static inline const char *tr_url_lan(void)
{
	return tr_is_de() ? "URL im Heimnetz" : "URL on your network";
}

static inline const char *tr_url_wan(void)
{
	return tr_is_de() ? "URL aus dem Internet" : "URL from the internet";
}

static inline const char *tr_url_detecting(void)
{
	return tr_is_de() ? "wird ermittelt \xe2\x80\xa6" : "detecting \xe2\x80\xa6";
}

static inline const char *tr_copy_url_button(void)
{
	return tr_is_de() ? "Internet-URL kopieren" : "Copy internet URL";
}

static inline const char *tr_url_hint(void)
{
	return tr_is_de()
		       ? "Diese Adresse in Moblin, Larix o. \xc3\xa4. eintragen. "
			 "Die Internet-URL ben\xc3\xb6tigt eine Portfreigabe im Router."
		       : "Enter this address in Moblin, Larix or similar. "
			 "The internet URL requires port forwarding on your router.";
}

static inline const char *tr_passphrase_warning(void)
{
	return tr_is_de()
		       ? "\xe2\x9a\xa0 Passphrase muss 10\xe2\x80\x93""79 Zeichen lang sein "
			 "\xe2\x80\x93 sie wird sonst ignoriert."
		       : "\xe2\x9a\xa0 Passphrase must be 10\xe2\x80\x93""79 characters "
			 "\xe2\x80\x93 it will be ignored otherwise.";
}

static inline const char *tr_port(void)
{
	return tr_is_de() ? "Port" : "Port";
}

static inline const char *tr_stream_key(void)
{
	return tr_is_de() ? "Stream-Key" : "Stream Key";
}

static inline const char *tr_srt_streamid(void)
{
	return "SRT Stream ID";
}

static inline const char *tr_srt_passphrase(void)
{
	return tr_is_de() ? "SRT-Passphrase (10\xe2\x80\x93""79 Zeichen)"
			  : "SRT Passphrase (10\xe2\x80\x93""79 chars)";
}

static inline const char *tr_srt_latency(void)
{
	return tr_is_de() ? "SRT-Latenz (ms)" : "SRT Latency (ms)";
}

static inline const char *tr_low_latency(void)
{
	return tr_is_de() ? "Modus mit geringer Latenz"
			  : "Low latency mode";
}

static inline const char *tr_low_latency_hint(void)
{
	return tr_is_de()
		       ? "Zeigt jedes Bild sofort an, statt es in der Warteschlange "
			 "von OBS zu puffern. Aus: etwas ruhigeres Bild bei "
			 "schwankender Verbindung, daf\xc3\xbcr mehr Verz\xc3\xb6gerung."
		       : "Show each frame as it arrives instead of buffering it in "
			 "the OBS queue. Off: slightly smoother playback on a "
			 "jittery connection, at the cost of more delay.";
}

static inline const char *tr_srtla_group(void)
{
	return tr_is_de() ? "SRTLA aktivieren (Link Aggregation)"
			  : "Enable SRTLA (Link Aggregation)";
}

static inline const char *tr_srtla_port(void)
{
	return tr_is_de() ? "SRTLA-Port" : "SRTLA Port";
}

static inline const char *tr_srt_latency_hint(void)
{
	return tr_is_de()
		       ? "Puffer gegen Paketverlust. H\xc3\xb6her = stabiler, aber mehr "
			 "Verz\xc3\xb6gerung. Muss zur Einstellung im Sender passen. "
			 "\xc3\x9c""blich: 200\xe2\x80\x93""2000 ms."
		       : "Buffer against packet loss. Higher = more stable but more "
			 "delay. Must match the sender's setting. Typical: "
			 "200\xe2\x80\x93""2000 ms.";
}

static inline const char *tr_srtla_port_hint(void)
{
	return tr_is_de()
		       ? "Der Port, auf den das Handy sendet \xe2\x80\x93 nicht der "
			 "SRT-Port oben. Muss ebenfalls im Router freigegeben sein."
		       : "The port your phone sends to \xe2\x80\x93 not the SRT port "
			 "above. It needs port forwarding too.";
}

/* ---- Disconnect actions ---- */

static inline const char *tr_disconnect_group(void)
{
	return tr_is_de() ? "Aktionen bei Verbindungsabbruch"
			  : "Disconnect Actions";
}

static inline const char *tr_disconnect_timeout(void)
{
	return tr_is_de() ? "Wartezeit vor Abbruch-Aktionen (Sekunden)"
			  : "Wait before disconnect actions (seconds)";
}

static inline const char *tr_disconnect_timeout_hint(void)
{
	return tr_is_de()
		       ? "Kurze Aussetzer werden so ignoriert. 0 = sofort reagieren."
		       : "Rides out brief dropouts. 0 = react immediately.";
}

static inline const char *tr_disconnect_scene(void)
{
	return tr_is_de() ? "Szene bei Abbruch" : "Scene on disconnect";
}

static inline const char *tr_reconnect_scene(void)
{
	return tr_is_de() ? "Szene bei Wiederverbindung"
			  : "Scene on reconnect";
}

static inline const char *tr_overlay_source(void)
{
	return tr_is_de() ? "Overlay-Quelle" : "Overlay source";
}

static inline const char *tr_recording_action(void)
{
	return tr_is_de() ? "Aufnahme-Aktion" : "Recording action";
}

static inline const char *tr_recording_none(void)
{
	return tr_is_de() ? "Nichts tun" : "Do nothing";
}

static inline const char *tr_recording_start(void)
{
	return tr_is_de() ? "Aufnahme starten" : "Start recording";
}

static inline const char *tr_recording_stop(void)
{
	return tr_is_de() ? "Aufnahme stoppen" : "Stop recording";
}

/* ---- Low quality actions ---- */

static inline const char *tr_low_quality_group(void)
{
	return tr_is_de() ? "Aktionen bei schlechter Qualit\xc3\xa4t"
			  : "Low Bitrate Actions";
}

static inline const char *tr_low_quality_bitrate(void)
{
	return tr_is_de() ? "Schwellenwert (kbps)" : "Threshold (kbps)";
}

static inline const char *tr_low_quality_timeout(void)
{
	return tr_is_de() ? "Wartezeit unter dem Schwellenwert (Sekunden)"
			  : "Time below threshold before acting (seconds)";
}

static inline const char *tr_low_quality_timeout_hint(void)
{
	return tr_is_de()
		       ? "Die Bitrate muss so lange durchgehend zu niedrig sein, "
			 "bevor die Aktionen ausgel\xc3\xb6st werden."
		       : "The bitrate must stay below the threshold for this long "
			 "before the actions fire.";
}

static inline const char *tr_low_quality_bitrate_hint(void)
{
	return tr_is_de()
		       ? "Unterhalb dieser Bitrate gilt der Stream als schlecht. "
			 "Der aktuelle Wert steht im Stream Monitor."
		       : "Below this bitrate the stream counts as degraded. "
			 "The current value is shown in the Stream Monitor.";
}

static inline const char *tr_low_quality_scene(void)
{
	return tr_is_de() ? "Szene bei schlechter Qualit\xc3\xa4t"
			  : "Scene on low bitrate";
}

static inline const char *tr_low_quality_overlay(void)
{
	return tr_is_de() ? "Overlay-Quelle" : "Overlay source";
}

/* ---- DuckDNS ---- */

static inline const char *tr_duckdns_group(void)
{
	return tr_is_de() ? "DuckDNS (dynamisches DNS)"
			  : "DuckDNS (Dynamic DNS)";
}

static inline const char *tr_duckdns_domain(void)
{
	return tr_is_de() ? "Subdomain (ohne .duckdns.org)"
			  : "Subdomain (without .duckdns.org)";
}

static inline const char *tr_duckdns_token(void)
{
	return "DuckDNS Token";
}

static inline const char *tr_duckdns_domain_hint(void)
{
	return tr_is_de()
		       ? "Nur der Name eintragen: bei \"meinstream.duckdns.org\" "
			 "also \"meinstream\". Leer lassen = deaktiviert."
		       : "Enter the name only: for \"mystream.duckdns.org\" enter "
			 "\"mystream\". Leave empty to disable.";
}

/* ---- Notifications ---- */

static inline const char *tr_notify_group(void)
{
	return tr_is_de() ? "Benachrichtigungen" : "Notifications";
}

static inline const char *tr_webhook_url(void)
{
	return tr_is_de() ? "Webhook-URL (Discord o. \xc3\xa4.)"
			  : "Webhook URL (Discord etc.)";
}

static inline const char *tr_custom_command(void)
{
	return tr_is_de() ? "Eigener Befehl" : "Custom command";
}

static inline const char *tr_webhook_url_hint(void)
{
	return tr_is_de()
		       ? "Erh\xc3\xa4lt bei jedem Ereignis ein JSON-POST "
			 "(disconnect, reconnect, low_quality, quality_recovered). "
			 "Leer lassen = deaktiviert."
		       : "Receives a JSON POST on every event (disconnect, "
			 "reconnect, low_quality, quality_recovered). "
			 "Leave empty to disable.";
}

static inline const char *tr_custom_command_hint(void)
{
	return tr_is_de()
		       ? "Wird bei jedem Ereignis in der Shell ausgef\xc3\xbchrt. "
			 "Leer lassen = deaktiviert."
		       : "Run in the shell on every event. Leave empty to disable.";
}

/* ---- Misc ---- */

static inline const char *tr_scene_hint(void)
{
	return tr_is_de() ? "Leer lassen = deaktiviert"
			  : "Leave empty to disable";
}

static inline const char *tr_help_button(void)
{
	return tr_is_de() ? "Hilfe & Netzwerk-Infos \xc3\xb6""ffnen"
			  : "Open Help & Network Info";
}

static inline const char *tr_tools_menu_help(void)
{
	return tr_is_de() ? "Easy IRL Stream - Hilfe"
			  : "Easy IRL Stream - Help";
}

static inline const char *tr_tools_menu_stats(void)
{
	return "Easy IRL Stream - Stream Monitor";
}
