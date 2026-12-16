#pragma once

/* Thin names for the keys in data/locale/<lang>.ini, so call sites read the same
 * as before. obs_module_text() falls back to en-US for missing keys. */

#include <obs-module.h>

static inline const char *tr_source_name(void)
{
	return obs_module_text("SourceName");
}

static inline const char *tr_protocol(void)
{
	return obs_module_text("Protocol");
}

static inline const char *tr_url_lan(void)
{
	return obs_module_text("UrlLan");
}

static inline const char *tr_url_wan(void)
{
	return obs_module_text("UrlWan");
}

static inline const char *tr_url_detecting(void)
{
	return obs_module_text("UrlDetecting");
}

static inline const char *tr_copy_url_button(void)
{
	return obs_module_text("CopyUrlButton");
}

static inline const char *tr_url_hint(void)
{
	return obs_module_text("UrlHint");
}

static inline const char *tr_passphrase_warning(void)
{
	return obs_module_text("PassphraseWarning");
}

static inline const char *tr_port(void)
{
	return obs_module_text("Port");
}

static inline const char *tr_stream_key(void)
{
	return obs_module_text("StreamKey");
}

static inline const char *tr_srt_streamid(void)
{
	return obs_module_text("SrtStreamid");
}

static inline const char *tr_srt_passphrase(void)
{
	return obs_module_text("SrtPassphrase");
}

static inline const char *tr_srt_latency(void)
{
	return obs_module_text("SrtLatency");
}

static inline const char *tr_low_latency(void)
{
	return obs_module_text("LowLatency");
}

static inline const char *tr_low_latency_hint(void)
{
	return obs_module_text("LowLatencyHint");
}

static inline const char *tr_srtla_group(void)
{
	return obs_module_text("SrtlaGroup");
}

static inline const char *tr_srtla_port(void)
{
	return obs_module_text("SrtlaPort");
}

static inline const char *tr_srt_latency_hint(void)
{
	return obs_module_text("SrtLatencyHint");
}

static inline const char *tr_srtla_port_hint(void)
{
	return obs_module_text("SrtlaPortHint");
}

static inline const char *tr_disconnect_group(void)
{
	return obs_module_text("DisconnectGroup");
}

static inline const char *tr_disconnect_timeout(void)
{
	return obs_module_text("DisconnectTimeout");
}

static inline const char *tr_disconnect_timeout_hint(void)
{
	return obs_module_text("DisconnectTimeoutHint");
}

static inline const char *tr_disconnect_scene(void)
{
	return obs_module_text("DisconnectScene");
}

static inline const char *tr_reconnect_scene(void)
{
	return obs_module_text("ReconnectScene");
}

static inline const char *tr_overlay_source(void)
{
	return obs_module_text("OverlaySource");
}

static inline const char *tr_recording_action(void)
{
	return obs_module_text("RecordingAction");
}

static inline const char *tr_recording_none(void)
{
	return obs_module_text("RecordingNone");
}

static inline const char *tr_recording_start(void)
{
	return obs_module_text("RecordingStart");
}

static inline const char *tr_recording_stop(void)
{
	return obs_module_text("RecordingStop");
}

static inline const char *tr_low_quality_group(void)
{
	return obs_module_text("LowQualityGroup");
}

static inline const char *tr_low_quality_bitrate(void)
{
	return obs_module_text("LowQualityBitrate");
}

static inline const char *tr_low_quality_timeout(void)
{
	return obs_module_text("LowQualityTimeout");
}

static inline const char *tr_low_quality_timeout_hint(void)
{
	return obs_module_text("LowQualityTimeoutHint");
}

static inline const char *tr_low_quality_bitrate_hint(void)
{
	return obs_module_text("LowQualityBitrateHint");
}

static inline const char *tr_low_quality_scene(void)
{
	return obs_module_text("LowQualityScene");
}

static inline const char *tr_low_quality_overlay(void)
{
	return obs_module_text("LowQualityOverlay");
}

static inline const char *tr_duckdns_group(void)
{
	return obs_module_text("DuckdnsGroup");
}

static inline const char *tr_duckdns_domain(void)
{
	return obs_module_text("DuckdnsDomain");
}

static inline const char *tr_duckdns_token(void)
{
	return obs_module_text("DuckdnsToken");
}

static inline const char *tr_duckdns_domain_hint(void)
{
	return obs_module_text("DuckdnsDomainHint");
}

static inline const char *tr_notify_group(void)
{
	return obs_module_text("NotifyGroup");
}

static inline const char *tr_webhook_url(void)
{
	return obs_module_text("WebhookUrl");
}

static inline const char *tr_custom_command(void)
{
	return obs_module_text("CustomCommand");
}

static inline const char *tr_webhook_url_hint(void)
{
	return obs_module_text("WebhookUrlHint");
}

static inline const char *tr_custom_command_hint(void)
{
	return obs_module_text("CustomCommandHint");
}

static inline const char *tr_scene_hint(void)
{
	return obs_module_text("SceneHint");
}

static inline const char *tr_help_button(void)
{
	return obs_module_text("HelpButton");
}

static inline const char *tr_tools_menu_help(void)
{
	return obs_module_text("ToolsMenuHelp");
}

static inline const char *tr_tools_menu_stats(void)
{
	return obs_module_text("ToolsMenuStats");
}
