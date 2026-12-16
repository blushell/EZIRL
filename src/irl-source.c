#include "irl-source.h"
#include "ingest-thread.h"
#include "event-handler.h"
#include "translations.h"
#include "help-dialog.hpp"

#define DEFAULT_RTMP_PORT 1935
#define DEFAULT_SRT_PORT  9000

struct irl_source_data *g_irl_sources[MAX_IRL_SOURCES] = {0};
int g_irl_source_count = 0;
pthread_mutex_t g_irl_sources_mutex = PTHREAD_MUTEX_INITIALIZER;

/* ---- helpers ---- */

static inline void safe_bfree(char **ptr)
{
	bfree(*ptr);
	*ptr = NULL;
}

static void load_settings(struct irl_source_data *data, obs_data_t *settings)
{
	pthread_mutex_lock(&data->mutex);

	data->protocol = (int)obs_data_get_int(settings, "protocol");
	data->port = (int)obs_data_get_int(settings, "port");

	safe_bfree(&data->stream_key);
	data->stream_key =
		bstrdup(obs_data_get_string(settings, "stream_key"));

	safe_bfree(&data->srt_passphrase);
	data->srt_passphrase =
		bstrdup(obs_data_get_string(settings, "srt_passphrase"));

	safe_bfree(&data->srt_streamid);
	data->srt_streamid =
		bstrdup(obs_data_get_string(settings, "srt_streamid"));

	data->srt_latency_ms =
		(int)obs_data_get_int(settings, "srt_latency");

	data->low_latency = obs_data_get_bool(settings, "low_latency");

	data->disconnect_timeout_sec =
		(int)obs_data_get_int(settings, "disconnect_timeout");

	safe_bfree(&data->disconnect_scene_name);
	data->disconnect_scene_name =
		bstrdup(obs_data_get_string(settings, "disconnect_scene"));

	safe_bfree(&data->reconnect_scene_name);
	data->reconnect_scene_name =
		bstrdup(obs_data_get_string(settings, "reconnect_scene"));

	safe_bfree(&data->overlay_source_name);
	data->overlay_source_name =
		bstrdup(obs_data_get_string(settings, "overlay_source"));

	data->disconnect_recording_action =
		(int)obs_data_get_int(settings, "recording_action");

	data->low_quality_enabled =
		obs_data_get_bool(settings, "low_quality_enabled");
	data->low_quality_bitrate_kbps =
		(int)obs_data_get_int(settings, "low_quality_bitrate");
	data->low_quality_timeout_sec =
		(int)obs_data_get_int(settings, "low_quality_timeout");

	safe_bfree(&data->low_quality_scene_name);
	data->low_quality_scene_name =
		bstrdup(obs_data_get_string(settings, "low_quality_scene"));

	safe_bfree(&data->low_quality_overlay_name);
	data->low_quality_overlay_name =
		bstrdup(obs_data_get_string(settings, "low_quality_overlay"));

	data->srtla_enabled =
		obs_data_get_bool(settings, "srtla_enabled");
	data->srtla_port =
		(int)obs_data_get_int(settings, "srtla_port");

	safe_bfree(&data->duckdns_domain);
	data->duckdns_domain =
		bstrdup(obs_data_get_string(settings, "duckdns_domain"));

	safe_bfree(&data->duckdns_token);
	data->duckdns_token =
		bstrdup(obs_data_get_string(settings, "duckdns_token"));

	safe_bfree(&data->webhook_url);
	data->webhook_url =
		bstrdup(obs_data_get_string(settings, "webhook_url"));

	safe_bfree(&data->custom_command);
	data->custom_command =
		bstrdup(obs_data_get_string(settings, "custom_command"));

	pthread_mutex_unlock(&data->mutex);
}

/* ---- source callbacks ---- */

static const char *irl_source_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return tr_source_name();
}

/* OBS holds async frames in a jitter queue before rendering them, which is
 * delay we pay on top of whatever the transport already buffers -- SRT has its
 * own latency window for exactly that job. Unbuffered renders each frame as it
 * arrives. */
static void apply_latency_mode(struct irl_source_data *data)
{
	obs_source_set_async_unbuffered(data->source, data->low_latency);
}

static void *irl_source_create(obs_data_t *settings, obs_source_t *source)
{
	struct irl_source_data *data = bzalloc(sizeof(*data));
	data->source = source;
	data->video_stream_idx = -1;
	data->audio_stream_idx = -1;
	data->active = true;

	pthread_mutex_init(&data->mutex, NULL);

	load_settings(data, settings);
	apply_latency_mode(data);
	ingest_thread_start(data);

	pthread_mutex_lock(&g_irl_sources_mutex);
	if (g_irl_source_count < MAX_IRL_SOURCES)
		g_irl_sources[g_irl_source_count++] = data;
	pthread_mutex_unlock(&g_irl_sources_mutex);

	return data;
}

static void irl_source_destroy(void *vdata)
{
	struct irl_source_data *data = vdata;

	/* Unlist first: once this returns, neither the stats dock nor the IP
	 * thread can reach data any more */
	pthread_mutex_lock(&g_irl_sources_mutex);
	for (int i = 0; i < g_irl_source_count; i++) {
		if (g_irl_sources[i] == data) {
			g_irl_sources[i] =
				g_irl_sources[--g_irl_source_count];
			g_irl_sources[g_irl_source_count] = NULL;
			break;
		}
	}
	pthread_mutex_unlock(&g_irl_sources_mutex);

	data->active = false;
	ingest_thread_stop(data);

	obs_source_output_video(data->source, NULL);

	safe_bfree(&data->stream_key);
	safe_bfree(&data->srt_passphrase);
	safe_bfree(&data->srt_streamid);
	safe_bfree(&data->disconnect_scene_name);
	safe_bfree(&data->reconnect_scene_name);
	safe_bfree(&data->overlay_source_name);
	safe_bfree(&data->low_quality_scene_name);
	safe_bfree(&data->low_quality_overlay_name);
	safe_bfree(&data->duckdns_domain);
	safe_bfree(&data->duckdns_token);
	safe_bfree(&data->webhook_url);
	safe_bfree(&data->custom_command);

	pthread_mutex_destroy(&data->mutex);
	bfree(data);
}

static inline bool str_differs(const char *a, const char *b)
{
	return strcmp(a ? a : "", b ? b : "") != 0;
}

/*
 * Settings that define the listening server: changing any of them means the
 * ingest thread has to be torn down and restarted on the new endpoint.
 * Everything else (scenes, overlays, webhooks...) is read live by the event
 * handler and needs no restart.
 *
 * OBS defers updates of video sources to the graphics thread and fires one per
 * keystroke, so the restart itself is debounced and done in video_tick instead
 * of here - joining the ingest thread on every character would stutter OBS.
 */
static void irl_source_update(void *vdata, obs_data_t *settings)
{
	struct irl_source_data *data = vdata;

	pthread_mutex_lock(&data->mutex);
	int old_protocol = data->protocol;
	int old_port = data->port;
	int old_latency = data->srt_latency_ms;
	bool old_srtla = data->srtla_enabled;
	int old_srtla_port = data->srtla_port;
	char *old_key = bstrdup(data->stream_key);
	char *old_pass = bstrdup(data->srt_passphrase);
	char *old_streamid = bstrdup(data->srt_streamid);
	pthread_mutex_unlock(&data->mutex);

	load_settings(data, settings);
	apply_latency_mode(data);

	pthread_mutex_lock(&data->mutex);
	bool restart = data->protocol != old_protocol ||
		       data->port != old_port ||
		       data->srt_latency_ms != old_latency ||
		       data->srtla_enabled != old_srtla ||
		       data->srtla_port != old_srtla_port ||
		       str_differs(data->stream_key, old_key) ||
		       str_differs(data->srt_passphrase, old_pass) ||
		       str_differs(data->srt_streamid, old_streamid);
	pthread_mutex_unlock(&data->mutex);

	bfree(old_key);
	bfree(old_pass);
	bfree(old_streamid);

	if (restart) {
		dbg_log(LOG_DEBUG, "[%s] Connection settings changed, "
		     "ingest restart pending", PLUGIN_NAME);
		data->restart_request_ns = os_gettime_ns();
	}
}

static void irl_source_get_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "protocol", PROTOCOL_RTMP);
	obs_data_set_default_int(settings, "port", DEFAULT_RTMP_PORT);
	obs_data_set_default_string(settings, "stream_key", "stream");
	obs_data_set_default_string(settings, "srt_streamid", "stream");
	obs_data_set_default_int(settings, "srt_latency", 200);
	obs_data_set_default_bool(settings, "low_latency", true);
	obs_data_set_default_int(settings, "disconnect_timeout", 5);
	obs_data_set_default_int(settings, "recording_action",
				 RECORDING_ACTION_NONE);
	obs_data_set_default_bool(settings, "low_quality_enabled", false);
	obs_data_set_default_int(settings, "low_quality_bitrate", 500);
	obs_data_set_default_int(settings, "low_quality_timeout", 3);
	obs_data_set_default_bool(settings, "srtla_enabled", false);
	obs_data_set_default_int(settings, "srtla_port", 5000);
}


/* ---- properties ---- */

static void fill_scene_list(obs_property_t *p)
{
	struct obs_frontend_source_list scenes = {0};
	obs_frontend_get_scenes(&scenes);

	for (size_t i = 0; i < scenes.sources.num; i++) {
		const char *name =
			obs_source_get_name(scenes.sources.array[i]);
		if (name && name[0])
			obs_property_list_add_string(p, name, name);
	}

	obs_frontend_source_list_free(&scenes);
}

static bool enum_video_source_cb(void *param, obs_source_t *source)
{
	obs_property_t *p = param;

	if (obs_source_get_output_flags(source) & OBS_SOURCE_VIDEO) {
		const char *name = obs_source_get_name(source);
		if (name && name[0])
			obs_property_list_add_string(p, name, name);
	}

	return true;
}

/* Scene/source pickers stay editable so a name that isn't in OBS (yet) is
 * kept instead of being silently reset. Empty means "no action". */
static obs_property_t *add_scene_list(obs_properties_t *props,
				      const char *name, const char *desc)
{
	obs_property_t *p = obs_properties_add_list(props, name, desc,
						    OBS_COMBO_TYPE_EDITABLE,
						    OBS_COMBO_FORMAT_STRING);
	fill_scene_list(p);
	obs_property_set_long_description(p, tr_scene_hint());
	return p;
}

static obs_property_t *add_source_list(obs_properties_t *props,
				       const char *name, const char *desc)
{
	obs_property_t *p = obs_properties_add_list(props, name, desc,
						    OBS_COMBO_TYPE_EDITABLE,
						    OBS_COMBO_FORMAT_STRING);
	obs_enum_sources(enum_video_source_cb, p);
	obs_property_set_long_description(p, tr_scene_hint());
	return p;
}

static void apply_protocol_visibility(obs_properties_t *props,
				      obs_data_t *settings)
{
	bool srt = obs_data_get_int(settings, "protocol") == PROTOCOL_SRT;

	obs_property_set_visible(obs_properties_get(props, "stream_key"), !srt);
	obs_property_set_visible(obs_properties_get(props, "srt_streamid"), srt);
	obs_property_set_visible(obs_properties_get(props, "srt_passphrase"),
				 srt);
	obs_property_set_visible(obs_properties_get(props, "srt_latency"), srt);
	obs_property_set_visible(obs_properties_get(props, "srtla_enabled"),
				 srt);
}

/* The IP thread writes "?.?.?.?" when detection fails, which would otherwise
 * end up in a URL we tell the user to type in. */
static inline bool ip_is_usable(const char *ip)
{
	return ip && ip[0] && ip[0] != '?';
}

#define DUCKDNS_SUFFIX ".duckdns.org"

/* A DuckDNS name survives the ISP handing out a new address, so it beats the
 * raw public IP for anything the user types into their phone. The field asks
 * for the bare subdomain, but pasting the whole host is the obvious slip, so
 * accept either. Returns NULL when no domain is configured. */
static const char *duckdns_host(obs_data_t *settings, char *buf, size_t sz)
{
	const char *dom = obs_data_get_string(settings, "duckdns_domain");
	if (!dom)
		return NULL;

	while (*dom == ' ' || *dom == '\t')
		dom++;

	size_t len = strlen(dom);
	while (len && (dom[len - 1] == ' ' || dom[len - 1] == '\t' ||
		       dom[len - 1] == '.'))
		len--;
	if (!len)
		return NULL;

	size_t suffix = strlen(DUCKDNS_SUFFIX);
	if (len > suffix &&
	    astrcmpi_n(dom + len - suffix, DUCKDNS_SUFFIX, suffix) == 0)
		snprintf(buf, sz, "%.*s", (int)len, dom);
	else
		snprintf(buf, sz, "%.*s" DUCKDNS_SUFFIX, (int)len, dom);

	return buf;
}

/* Assemble the address the user has to enter on their phone. Nothing else in
 * the UI reveals it, and getting it wrong by hand is the most common reason a
 * connection never arrives. */
static void update_url_display(obs_data_t *settings)
{
	int protocol = (int)obs_data_get_int(settings, "protocol");
	bool srtla = protocol == PROTOCOL_SRT &&
		     obs_data_get_bool(settings, "srtla_enabled");

	/* With SRTLA on, the phone talks to the bonding proxy, not the SRT
	 * port behind it */
	int port = srtla ? (int)obs_data_get_int(settings, "srtla_port")
			 : (int)obs_data_get_int(settings, "port");

	const char *key = obs_data_get_string(settings, "stream_key");
	const char *sid = obs_data_get_string(settings, "srt_streamid");
	int latency = (int)obs_data_get_int(settings, "srt_latency");

	char url[1024];

	if (ip_is_usable(g_local_ip)) {
		irl_build_url(url, sizeof(url), false, protocol, srtla,
			      g_local_ip, port, key, sid, latency, NULL);
		obs_data_set_string(settings, "url_lan", url);
	} else {
		obs_data_set_string(settings, "url_lan", tr_url_detecting());
	}

	char host[256];
	const char *wan = duckdns_host(settings, host, sizeof(host));
	if (!wan && ip_is_usable(g_external_ip))
		wan = g_external_ip;

	if (wan) {
		irl_build_url(url, sizeof(url), false, protocol, srtla, wan,
			      port, key, sid, latency, NULL);
		obs_data_set_string(settings, "url_wan", url);
	} else {
		obs_data_set_string(settings, "url_wan", tr_url_detecting());
	}
}

/* libsrt silently drops a passphrase outside 10-79 characters, so the phone
 * just fails to connect with no explanation. Say so in the dialog. */
static void update_passphrase_warning(obs_properties_t *props,
				      obs_data_t *settings)
{
	const char *pass = obs_data_get_string(settings, "srt_passphrase");
	size_t plen = pass ? strlen(pass) : 0;
	bool srt = obs_data_get_int(settings, "protocol") == PROTOCOL_SRT;
	bool invalid = plen > 0 && (plen < 10 || plen > 79);

	obs_property_set_visible(
		obs_properties_get(props, "passphrase_warning"),
		srt && invalid);
}

static bool settings_modified(obs_properties_t *props, obs_property_t *prop,
			      obs_data_t *settings)
{
	UNUSED_PARAMETER(prop);

	apply_protocol_visibility(props, settings);
	update_url_display(settings);
	update_passphrase_warning(props, settings);
	return true;
}

static bool protocol_modified(obs_properties_t *props, obs_property_t *prop,
			      obs_data_t *settings)
{
	/* Follow the protocol's default port unless the user picked their own */
	int port = (int)obs_data_get_int(settings, "port");
	if (obs_data_get_int(settings, "protocol") == PROTOCOL_SRT) {
		if (port == DEFAULT_RTMP_PORT)
			obs_data_set_int(settings, "port", DEFAULT_SRT_PORT);
	} else if (port == DEFAULT_SRT_PORT) {
		obs_data_set_int(settings, "port", DEFAULT_RTMP_PORT);
	}

	return settings_modified(props, prop, settings);
}

static bool copy_url_clicked(obs_properties_t *props, obs_property_t *prop,
			     void *vdata)
{
	UNUSED_PARAMETER(props);
	UNUSED_PARAMETER(prop);

	struct irl_source_data *data = vdata;
	if (!data || !data->source)
		return false;

	obs_data_t *settings = obs_source_get_settings(data->source);
	irl_clipboard_set_text(obs_data_get_string(settings, "url_wan"));
	obs_data_release(settings);
	return false;
}

static bool help_button_clicked(obs_properties_t *props, obs_property_t *prop,
				void *data)
{
	UNUSED_PARAMETER(props);
	UNUSED_PARAMETER(prop);
	UNUSED_PARAMETER(data);

	help_dialog_show(g_local_ip, g_external_ip, PLUGIN_VERSION,
			 obs_get_locale());
	return false;
}

static obs_properties_t *irl_source_get_properties(void *vdata)
{
	struct irl_source_data *data = vdata;

	obs_properties_t *props = obs_properties_create();

	/* --- What to enter on the phone --- */

	obs_property_t *url_lan = obs_properties_add_text(
		props, "url_lan", tr_url_lan(), OBS_TEXT_INFO);
	obs_property_set_long_description(url_lan, tr_url_hint());

	obs_property_t *url_wan = obs_properties_add_text(
		props, "url_wan", tr_url_wan(), OBS_TEXT_INFO);
	obs_property_set_long_description(url_wan, tr_url_hint());

	obs_properties_add_button2(props, "copy_url", tr_copy_url_button(),
				   copy_url_clicked, data);

	/* --- Connection --- */

	obs_property_t *proto = obs_properties_add_list(
		props, "protocol", tr_protocol(), OBS_COMBO_TYPE_LIST,
		OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(proto, "RTMP", PROTOCOL_RTMP);
	obs_property_list_add_int(proto, "SRT", PROTOCOL_SRT);
	obs_property_set_modified_callback(proto, protocol_modified);

	obs_property_t *port =
		obs_properties_add_int(props, "port", tr_port(), 1, 65535, 1);
	obs_property_set_modified_callback(port, settings_modified);

	obs_property_t *key = obs_properties_add_text(
		props, "stream_key", tr_stream_key(), OBS_TEXT_DEFAULT);
	obs_property_set_modified_callback(key, settings_modified);

	obs_property_t *sid = obs_properties_add_text(
		props, "srt_streamid", tr_srt_streamid(), OBS_TEXT_DEFAULT);
	obs_property_set_modified_callback(sid, settings_modified);

	obs_property_t *pass = obs_properties_add_text(
		props, "srt_passphrase", tr_srt_passphrase(),
		OBS_TEXT_PASSWORD);
	obs_property_set_modified_callback(pass, settings_modified);

	obs_property_t *pass_warn = obs_properties_add_text(
		props, "passphrase_warning", tr_passphrase_warning(),
		OBS_TEXT_INFO);
	obs_property_text_set_info_type(pass_warn, OBS_TEXT_INFO_WARNING);

	obs_property_t *lat = obs_properties_add_int(
		props, "srt_latency", tr_srt_latency(), 20, 8000, 10);
	obs_property_set_long_description(lat, tr_srt_latency_hint());
	obs_property_set_modified_callback(lat, settings_modified);

	obs_property_t *lowlat = obs_properties_add_bool(
		props, "low_latency", tr_low_latency());
	obs_property_set_long_description(lowlat, tr_low_latency_hint());

	/* --- SRTLA --- */

	obs_properties_t *srtla = obs_properties_create();
	obs_property_t *srtla_p = obs_properties_add_int(
		srtla, "srtla_port", tr_srtla_port(), 1, 65535, 1);
	obs_property_set_long_description(srtla_p, tr_srtla_port_hint());
	obs_property_set_modified_callback(srtla_p, settings_modified);

	obs_property_t *srtla_grp = obs_properties_add_group(
		props, "srtla_enabled", tr_srtla_group(), OBS_GROUP_CHECKABLE,
		srtla);
	obs_property_set_modified_callback(srtla_grp, settings_modified);

	/* --- Disconnect actions --- */

	obs_properties_t *disc = obs_properties_create();
	obs_property_t *disc_to = obs_properties_add_int(
		disc, "disconnect_timeout", tr_disconnect_timeout(), 0, 600, 1);
	obs_property_set_long_description(disc_to, tr_disconnect_timeout_hint());
	add_scene_list(disc, "disconnect_scene", tr_disconnect_scene());
	add_scene_list(disc, "reconnect_scene", tr_reconnect_scene());
	add_source_list(disc, "overlay_source", tr_overlay_source());

	obs_property_t *rec = obs_properties_add_list(
		disc, "recording_action", tr_recording_action(),
		OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(rec, tr_recording_none(),
				  RECORDING_ACTION_NONE);
	obs_property_list_add_int(rec, tr_recording_start(),
				  RECORDING_ACTION_START);
	obs_property_list_add_int(rec, tr_recording_stop(),
				  RECORDING_ACTION_STOP);

	obs_properties_add_group(props, "disconnect_group",
				 tr_disconnect_group(), OBS_GROUP_NORMAL, disc);

	/* --- Low bitrate actions --- */

	obs_properties_t *low = obs_properties_create();
	obs_property_t *low_br = obs_properties_add_int(
		low, "low_quality_bitrate", tr_low_quality_bitrate(), 0, 100000,
		50);
	obs_property_set_long_description(low_br, tr_low_quality_bitrate_hint());

	obs_property_t *low_to = obs_properties_add_int(
		low, "low_quality_timeout", tr_low_quality_timeout(), 0, 600, 1);
	obs_property_set_long_description(low_to, tr_low_quality_timeout_hint());

	add_scene_list(low, "low_quality_scene", tr_low_quality_scene());
	add_source_list(low, "low_quality_overlay", tr_low_quality_overlay());
	obs_properties_add_group(props, "low_quality_enabled",
				 tr_low_quality_group(), OBS_GROUP_CHECKABLE,
				 low);

	/* --- DuckDNS --- */

	obs_properties_t *duck = obs_properties_create();
	obs_property_t *duck_dom = obs_properties_add_text(
		duck, "duckdns_domain", tr_duckdns_domain(), OBS_TEXT_DEFAULT);
	obs_property_set_long_description(duck_dom, tr_duckdns_domain_hint());
	obs_property_set_modified_callback(duck_dom, settings_modified);
	obs_properties_add_text(duck, "duckdns_token", tr_duckdns_token(),
				OBS_TEXT_PASSWORD);
	obs_properties_add_group(props, "duckdns_group", tr_duckdns_group(),
				 OBS_GROUP_NORMAL, duck);

	/* --- Notifications --- */

	obs_properties_t *notify = obs_properties_create();
	obs_property_t *hook = obs_properties_add_text(
		notify, "webhook_url", tr_webhook_url(), OBS_TEXT_DEFAULT);
	obs_property_set_long_description(hook, tr_webhook_url_hint());

	obs_property_t *cmd = obs_properties_add_text(
		notify, "custom_command", tr_custom_command(),
		OBS_TEXT_DEFAULT);
	obs_property_set_long_description(cmd, tr_custom_command_hint());
	obs_properties_add_group(props, "notify_group", tr_notify_group(),
				 OBS_GROUP_NORMAL, notify);

	obs_properties_add_button2(props, "help_button", tr_help_button(),
				   help_button_clicked, NULL);

	if (data && data->source) {
		obs_data_t *settings = obs_source_get_settings(data->source);
		apply_protocol_visibility(props, settings);
		update_url_display(settings);
		update_passphrase_warning(props, settings);
		obs_data_release(settings);
	}

	return props;
}

/* Wait for the user to stop typing before restarting the server */
#define RESTART_DEBOUNCE_NS 750000000ULL

static void irl_source_video_tick(void *vdata, float seconds)
{
	UNUSED_PARAMETER(seconds);
	struct irl_source_data *data = vdata;

	if (data->restart_request_ns &&
	    os_gettime_ns() - data->restart_request_ns >= RESTART_DEBOUNCE_NS) {
		data->restart_request_ns = 0;
		dbg_log(LOG_DEBUG, "[%s] Restarting ingest", PLUGIN_NAME);
		ingest_thread_start(data);
	}

	event_handler_tick(data);
}

/* ---- source info ---- */

struct obs_source_info irl_source_info = {
	.id = SOURCE_ID,
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_AUDIO |
			OBS_SOURCE_DO_NOT_DUPLICATE,
	.get_name = irl_source_get_name,
	.create = irl_source_create,
	.destroy = irl_source_destroy,
	.update = irl_source_update,
	.get_defaults = irl_source_get_defaults,
	.get_properties = irl_source_get_properties,
	.video_tick = irl_source_video_tick,
	.icon_type = OBS_ICON_TYPE_CAMERA,
};
