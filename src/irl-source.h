#pragma once

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/threading.h>
#include <util/platform.h>
#include <util/dstr.h>

#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/channel_layout.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>

#include "srtla-server.h"

#define PLUGIN_NAME "EZIRL"
#define SOURCE_ID   "ezirl_source"

#include "debug-log.h"

/* IP detection globals (filled by plugin-main.c on startup) */
extern char g_local_ip[64];
extern char g_external_ip[64];

#define PROTOCOL_RTMP 0
#define PROTOCOL_SRT  1

#define RECORDING_ACTION_NONE  0
#define RECORDING_ACTION_START 1
#define RECORDING_ACTION_STOP  2

enum connection_state {
	CONN_STATE_IDLE,
	CONN_STATE_LISTENING,
	CONN_STATE_CONNECTED,
	CONN_STATE_DISCONNECTED,
};

struct irl_source_data {
	obs_source_t *source;

	/* Settings */
	int protocol;
	int port;
	char *stream_key;
	char *srt_passphrase;
	char *srt_streamid;
	int srt_latency_ms;

	/* Ingest thread */
	pthread_t ingest_thread;
	volatile bool active;
	bool thread_created;

	/* Pending ingest restart after a settings change (graphics thread only) */
	uint64_t restart_request_ns;

	/* Connection state */
	volatile long connection_state;

	/* What the ingest thread is blocked in, logged at shutdown so a slow
	 * stop can be pinned to one step even in release builds */
	const char *volatile ingest_phase;
	uint64_t last_frame_time_ns;

	/* Render newest-frame-wins instead of via the OBS async jitter queue */
	bool low_latency;

	/* PTS->wallclock anchor, shared by video and audio so the two stay
	 * locked to each other (ingest thread only) */
	uint64_t ts_base_wall_ns;
	int64_t ts_base_pts_ns;
	int64_t ts_last_out_ns;
	bool ts_anchored;

	/* FFmpeg decoder context (owned by ingest thread) */
	AVFormatContext *fmt_ctx;
	AVCodecContext *video_dec_ctx;
	AVCodecContext *audio_dec_ctx;
	int video_stream_idx;
	int audio_stream_idx;

	/* Reused across packets so the hot path does no frame allocation */
	AVFrame *dec_video_frame;
	AVFrame *dec_audio_frame;

	/* Pixel-format conversion */
	struct SwsContext *sws_ctx;
	int sws_width;
	int sws_height;
	enum AVPixelFormat sws_src_fmt;
	int sws_src_range;
	uint8_t *video_dst_data[4];
	int video_dst_linesize[4];

	/* Colour parameters, recomputed only when the (colorspace, format,
	 * range) triple actually changes */
	float cached_color_matrix[16];
	float cached_color_range_min[3];
	float cached_color_range_max[3];
	enum video_colorspace cached_cs;
	enum video_format cached_obs_fmt;
	bool cached_full_range;
	bool cached_color_valid;

	/* Audio resampler */
	struct SwrContext *swr_ctx;
	int swr_sample_rate;
	int swr_channels;

	/* Reused resample output, grown on demand */
	uint8_t *audio_buf[2];
	int audio_buf_samples;
	int audio_buf_linesize;

	/* Bitrate tracking (written by ingest thread, read by tick) */
	volatile long bytes_window;
	uint64_t last_bitrate_check_ns;
	int64_t current_bitrate_kbps;

	/* Event handler settings: disconnect */
	int disconnect_timeout_sec;
	char *disconnect_scene_name;
	char *reconnect_scene_name;
	char *overlay_source_name;
	int disconnect_recording_action;
	bool disconnect_actions_fired;
	uint64_t disconnect_time_ns;

	/* Event handler settings: low quality */
	bool low_quality_enabled;
	int low_quality_bitrate_kbps;
	int low_quality_timeout_sec;
	char *low_quality_scene_name;
	char *low_quality_overlay_name;
	bool low_quality_active;
	bool low_quality_actions_fired;
	uint64_t low_quality_start_ns;

	/* SRTLA */
	bool srtla_enabled;
	int srtla_port;
	struct srtla_state srtla;

	/* DuckDNS */
	char *duckdns_domain;
	char *duckdns_token;

	/* Webhook / custom command */
	char *webhook_url;
	char *custom_command;

	/* Decoder debug counters (per-source) */
	int dec_vid_pkt_count;
	int dec_vid_frame_count;

	/* RTMP/FLV only creates a stream once its first tag arrives, so audio
	 * can show up after the probe window closed. Retries are capped so a
	 * stream we genuinely can't decode isn't re-probed on every packet. */
	int audio_open_tries;

	/* Stats (written by ingest thread, read by UI) */
	char stats_video_codec[32];
	char stats_audio_codec[32];
	char stats_video_pixfmt[32];
	int stats_video_width;
	int stats_video_height;
	int stats_audio_sample_rate;
	uint64_t stats_connect_time_ns;
	int64_t stats_total_frames;
	uint64_t stats_total_bytes;

	pthread_mutex_t mutex;
};

#define MAX_IRL_SOURCES 8
/* Sources are destroyed on libobs' destruction thread while the stats dock
 * (UI thread) and the IP thread walk this list, so every access to the list,
 * and to a source reached through it, happens under g_irl_sources_mutex.
 * Lock order: g_irl_sources_mutex, then irl_source_data.mutex. */
extern struct irl_source_data *g_irl_sources[MAX_IRL_SOURCES];
extern int g_irl_source_count;
extern pthread_mutex_t g_irl_sources_mutex;

/* Blocking HTTP update; returns early once *keep_going turns false so a
 * thread being joined on shutdown isn't held up by the network. */
void duckdns_update(const char *domain, const char *token,
		    const volatile bool *keep_going);

extern struct obs_source_info irl_source_info;
