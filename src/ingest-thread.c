#include "ingest-thread.h"
#include "media-decoder.h"
#include "event-handler.h"

#ifdef _WIN32
#include <intrin.h>
#define atomic_add_long(ptr, val) _InterlockedExchangeAdd((ptr), (val))
#else
#define atomic_add_long(ptr, val) __sync_fetch_and_add((ptr), (val))
#endif

static int interrupt_cb(void *opaque)
{
	struct irl_source_data *data = opaque;
	return !data->active ? 1 : 0;
}

/* Retry back-off that still lets ingest_thread_stop() join promptly: OBS's UI
 * thread waits on that join when closing, and the graphics thread waits on it
 * when settings change. */
static void sleep_while_active(struct irl_source_data *data, unsigned ms)
{
	data->ingest_phase = "retry back-off";
	for (unsigned t = 0; t < ms && data->active; t += 50)
		os_sleep_ms(50);
}

/* One place that knows the URL shape, used both to open the listener and to
 * show the user what to type into their phone. The client form takes a real
 * host, drops the listener-only options, and never echoes the passphrase. */
void irl_build_url(char *buf, size_t sz, bool listener, int protocol,
		   bool srtla, const char *host, int port,
		   const char *stream_key, const char *srt_streamid,
		   int srt_latency_ms, const char *srt_passphrase)
{
	if (protocol == PROTOCOL_RTMP) {
		const char *key = (stream_key && stream_key[0]) ? stream_key
								: "stream";
		snprintf(buf, sz, "rtmp://%s:%d/live/%s", host, port, key);
		return;
	}

	struct dstr url;
	dstr_init(&url);
	/* The bonding proxy speaks SRTLA on the wire; ffmpeg still opens a
	 * plain srt:// listener behind it. */
	dstr_printf(&url, "%s://%s:%d?", srtla ? "srtla" : "srt", host, port);

	if (listener)
		dstr_cat(&url, "mode=listener&");

	dstr_catf(&url, "latency=%d", srt_latency_ms * 1000);

	if (listener && srt_passphrase && srt_passphrase[0]) {
		size_t plen = strlen(srt_passphrase);
		if (plen >= 10 && plen <= 79) {
			dstr_catf(&url, "&passphrase=%s", srt_passphrase);
		} else {
			dbg_log(LOG_WARNING,
			     "[%s] SRT passphrase ignored: "
			     "must be 10-79 characters (got %zu)",
			     PLUGIN_NAME, plen);
		}
	}

	if (srt_streamid && srt_streamid[0])
		dstr_catf(&url, "&streamid=%s", srt_streamid);

	snprintf(buf, sz, "%s", url.array);
	dstr_free(&url);
}

static void build_url(struct irl_source_data *data, char *buf, size_t sz)
{
	pthread_mutex_lock(&data->mutex);

	irl_build_url(buf, sz, true, data->protocol, false, "0.0.0.0",
		      data->port, data->stream_key, data->srt_streamid,
		      data->srt_latency_ms, data->srt_passphrase);

	pthread_mutex_unlock(&data->mutex);
}

static void *ingest_thread_func(void *arg)
{
	struct irl_source_data *data = arg;

	os_set_thread_name("ezirl-ingest");

	/* Update DuckDNS on startup */
	pthread_mutex_lock(&data->mutex);
	if (data->duckdns_domain && data->duckdns_domain[0] &&
	    data->duckdns_token && data->duckdns_token[0]) {
		char *dd = bstrdup(data->duckdns_domain);
		char *dt = bstrdup(data->duckdns_token);
		pthread_mutex_unlock(&data->mutex);
		data->ingest_phase = "DuckDNS update";
		duckdns_update(dd, dt, &data->active);
		bfree(dd);
		bfree(dt);
	} else {
		pthread_mutex_unlock(&data->mutex);
	}

	/* Start SRTLA proxy if enabled and SRT selected */
	pthread_mutex_lock(&data->mutex);
	bool start_srtla = data->srtla_enabled &&
			   data->protocol == PROTOCOL_SRT;
	int srtla_port = data->srtla_port;
	int srt_port_val = data->port;
	pthread_mutex_unlock(&data->mutex);

	if (start_srtla)
		srtla_server_start(&data->srtla, srtla_port, srt_port_val);

	while (data->active) {
		char url[1024];
		build_url(data, url, sizeof(url));

		os_atomic_set_long(&data->connection_state,
				   CONN_STATE_LISTENING);
		dbg_log(LOG_DEBUG, "[%s] Listening: %s", PLUGIN_NAME, url);

		AVFormatContext *fmt_ctx = avformat_alloc_context();
		if (!fmt_ctx) {
			sleep_while_active(data, 2000);
			continue;
		}

		fmt_ctx->interrupt_callback.callback = interrupt_cb;
		fmt_ctx->interrupt_callback.opaque = data;

		AVDictionary *opts = NULL;
		if (data->protocol == PROTOCOL_RTMP)
			av_dict_set(&opts, "listen", "1", 0);
		av_dict_set(&opts, "rw_timeout", "5000000", 0);

		/* Keep stream probing short so connect and reconnect are
		 * fast, whichever latency mode is in use. */
		av_dict_set(&opts, "probesize", "500000", 0);
		av_dict_set(&opts, "analyzeduration", "500000", 0);

		/* Zero-buffer demuxing is the whole point of low latency mode.
		 * With it off the user has asked for smoothness over delay, so
		 * leave ffmpeg its own jitter buffer as well -- handing OBS a
		 * buffer while the demuxer still runs dry only fixes half the
		 * stutter on a jittery mobile link. */
		if (data->low_latency) {
			av_dict_set(&opts, "fflags", "nobuffer", 0);
			av_dict_set(&opts, "flags", "low_delay", 0);
			av_dict_set(&opts, "max_delay", "0", 0);
		}

		data->ingest_phase = "waiting for a connection";
		int ret = avformat_open_input(&fmt_ctx, url, NULL, &opts);
		av_dict_free(&opts);

		if (ret < 0) {
			avformat_free_context(fmt_ctx);
			if (!data->active)
				break;
			char errbuf[256];
			av_strerror(ret, errbuf, sizeof(errbuf));
			dbg_log(LOG_WARNING,
			     "[%s] avformat_open_input failed: %s",
			     PLUGIN_NAME, errbuf);
			sleep_while_active(data, 2000);
			continue;
		}

		data->fmt_ctx = fmt_ctx;

		/* The dictionary options above are consumed by open_input; the
		 * probe call needs its own clamp or it can block for seconds
		 * on every connect. */
		fmt_ctx->probesize = 500000;
		fmt_ctx->max_analyze_duration = 500000;

		data->ingest_phase = "probing the stream";
		ret = avformat_find_stream_info(fmt_ctx, NULL);
		if (ret < 0) {
			dbg_log(LOG_WARNING, "[%s] Could not find stream info",
			     PLUGIN_NAME);
			avformat_close_input(&data->fmt_ctx);
			data->fmt_ctx = NULL;
			if (!data->active)
				break;
			sleep_while_active(data, 2000);
			continue;
		}

		if (!decoder_open(data)) {
			/* Release whatever it managed to allocate before
			 * bailing (audio context, decode frames) */
			decoder_close(data);
			avformat_close_input(&data->fmt_ctx);
			data->fmt_ctx = NULL;
			if (!data->active)
				break;
			sleep_while_active(data, 2000);
			continue;
		}

		os_atomic_set_long(&data->connection_state,
				   CONN_STATE_CONNECTED);
		data->last_frame_time_ns = os_gettime_ns();
		data->stats_connect_time_ns = os_gettime_ns();
		data->stats_total_frames = 0;
		data->stats_total_bytes = 0;
		data->dec_vid_pkt_count = 0;
		data->dec_vid_frame_count = 0;
		event_handler_on_connect(data);

		AVPacket *pkt = av_packet_alloc();
		data->ingest_phase = "receiving";

		while (data->active) {
			ret = av_read_frame(fmt_ctx, pkt);
			if (ret < 0)
				break;

			atomic_add_long(&data->bytes_window,
					(long)pkt->size);
			data->stats_total_bytes += (uint64_t)pkt->size;

			decoder_decode_packet(data, pkt);
			av_packet_unref(pkt);
		}

		av_packet_free(&pkt);
		data->ingest_phase = "closing the stream";
		decoder_close(data);
		avformat_close_input(&data->fmt_ctx);
		data->fmt_ctx = NULL;

		if (data->active) {
			os_atomic_set_long(&data->connection_state,
					   CONN_STATE_DISCONNECTED);
			data->stats_connect_time_ns = 0;
			event_handler_on_disconnect(data);
			sleep_while_active(data, 500);
		}
	}

	data->ingest_phase = "stopping SRTLA";
	srtla_server_stop(&data->srtla);

	os_atomic_set_long(&data->connection_state, CONN_STATE_IDLE);
	data->ingest_phase = "exited";
	dbg_log(LOG_DEBUG, "[%s] Ingest thread exited", PLUGIN_NAME);
	return NULL;
}

void ingest_thread_start(struct irl_source_data *data)
{
	if (data->thread_created)
		ingest_thread_stop(data);

	data->active = true;
	data->disconnect_actions_fired = false;

	if (pthread_create(&data->ingest_thread, NULL, ingest_thread_func,
			   data) == 0) {
		data->thread_created = true;
	} else {
		dbg_log(LOG_ERROR, "[%s] Failed to create ingest thread",
		     PLUGIN_NAME);
		data->active = false;
	}
}

void ingest_thread_stop(struct irl_source_data *data)
{
	if (!data->thread_created)
		return;

	data->active = false;

	const char *phase = data->ingest_phase;
	blog(LOG_INFO, "[%s] Stopping ingest (was: %s)", PLUGIN_NAME,
	     phase ? phase : "starting");
	uint64_t t0 = os_gettime_ns();

	pthread_join(data->ingest_thread, NULL);
	data->thread_created = false;

	os_atomic_set_long(&data->connection_state, CONN_STATE_IDLE);
	blog(LOG_INFO, "[%s] Ingest stopped in %llu ms", PLUGIN_NAME,
	     (unsigned long long)((os_gettime_ns() - t0) / 1000000));
}
