#include "media-decoder.h"

/* A PTS discontinuity larger than this means the encoder restarted, its clock
 * reset, or the timestamp wrapped -- re-anchor instead of handing OBS a value
 * far outside its async queue window. */
#define TS_JUMP_THRESHOLD_NS (10LL * 1000000000LL)

/* Enough to cover a stream that appears late; past this the stream is one we
 * can't open at all and retrying per packet would just burn CPU. */
#define AUDIO_OPEN_MAX_TRIES 3

/* Split out of decoder_open because the audio stream is not always there when
 * we probe -- see the late pickup in decoder_decode_packet. */
static bool open_audio_stream(struct irl_source_data *data, unsigned idx)
{
	AVCodecParameters *par = data->fmt_ctx->streams[idx]->codecpar;

	const AVCodec *codec = avcodec_find_decoder(par->codec_id);
	if (!codec) {
		dbg_log(LOG_WARNING, "[%s] No decoder for audio codec %d",
		     PLUGIN_NAME, par->codec_id);
		return false;
	}

	AVCodecContext *ctx = avcodec_alloc_context3(codec);
	if (!ctx)
		return false;

	avcodec_parameters_to_context(ctx, par);
	ctx->thread_count = 1;

	if (avcodec_open2(ctx, codec, NULL) < 0) {
		dbg_log(LOG_WARNING, "[%s] Failed to open audio decoder %s",
		     PLUGIN_NAME, codec->name);
		avcodec_free_context(&ctx);
		return false;
	}

	data->audio_dec_ctx = ctx;
	data->audio_stream_idx = (int)idx;
	snprintf(data->stats_audio_codec, sizeof(data->stats_audio_codec), "%s",
		 codec->name);
	data->stats_audio_sample_rate = par->sample_rate;
	dbg_log(LOG_DEBUG, "[%s] Audio stream #%u: %s %dHz", PLUGIN_NAME, idx,
	     codec->name, par->sample_rate);
	return true;
}

bool decoder_open(struct irl_source_data *data)
{
	data->video_stream_idx = -1;
	data->audio_stream_idx = -1;
	data->audio_open_tries = 0;

	for (unsigned i = 0; i < data->fmt_ctx->nb_streams; i++) {
		AVCodecParameters *par = data->fmt_ctx->streams[i]->codecpar;

		if (par->codec_type == AVMEDIA_TYPE_VIDEO &&
		    data->video_stream_idx < 0) {
			const AVCodec *codec =
				avcodec_find_decoder(par->codec_id);
			if (!codec)
				continue;

			AVCodecContext *ctx = avcodec_alloc_context3(codec);
			if (!ctx)
				continue;

			avcodec_parameters_to_context(ctx, par);

			/* Slice threading adds no frame latency, unlike frame
			 * threading which delays output by thread_count-1
			 * frames. Decoders that can't do it fall back on their
			 * own. */
			int cores = (int)os_get_physical_cores();
			if (cores < 2)
				cores = 2;
			else if (cores > 8)
				cores = 8;

			ctx->thread_type = FF_THREAD_SLICE;
			ctx->thread_count = cores;

			if (avcodec_open2(ctx, codec, NULL) < 0) {
				avcodec_free_context(&ctx);
				continue;
			}

		data->video_dec_ctx = ctx;
		data->video_stream_idx = (int)i;
		snprintf(data->stats_video_codec,
			 sizeof(data->stats_video_codec), "%s",
			 codec->name);
		data->stats_video_width = par->width;
		data->stats_video_height = par->height;
		data->stats_video_pixfmt[0] = '\0';
		dbg_log(LOG_DEBUG,
		     "[%s] Video stream #%u: %s %dx%d (%d slice threads)",
		     PLUGIN_NAME, i, codec->name, par->width,
		     par->height, cores);
		} else if (par->codec_type == AVMEDIA_TYPE_AUDIO &&
			   data->audio_stream_idx < 0) {
			open_audio_stream(data, i);
		}
	}

	if (data->video_stream_idx < 0) {
		dbg_log(LOG_WARNING, "[%s] No video stream found", PLUGIN_NAME);
		return false;
	}

	if (data->audio_stream_idx < 0)
		dbg_log(LOG_WARNING,
		     "[%s] No audio stream at probe time; waiting for the first audio packet",
		     PLUGIN_NAME);

	/* Allocated once per connection so the packet loop allocates nothing */
	if (!data->dec_video_frame)
		data->dec_video_frame = av_frame_alloc();
	if (!data->dec_audio_frame)
		data->dec_audio_frame = av_frame_alloc();

	if (!data->dec_video_frame || !data->dec_audio_frame) {
		dbg_log(LOG_ERROR, "[%s] Failed to allocate decode frames",
		     PLUGIN_NAME);
		return false;
	}

	return true;
}

void decoder_close(struct irl_source_data *data)
{
	if (data->video_dec_ctx) {
		avcodec_free_context(&data->video_dec_ctx);
		data->video_dec_ctx = NULL;
	}
	if (data->audio_dec_ctx) {
		avcodec_free_context(&data->audio_dec_ctx);
		data->audio_dec_ctx = NULL;
	}
	if (data->dec_video_frame)
		av_frame_free(&data->dec_video_frame);
	if (data->dec_audio_frame)
		av_frame_free(&data->dec_audio_frame);
	if (data->sws_ctx) {
		sws_freeContext(data->sws_ctx);
		data->sws_ctx = NULL;
	}
	if (data->swr_ctx) {
		swr_free(&data->swr_ctx);
		data->swr_ctx = NULL;
	}
	if (data->video_dst_data[0]) {
		av_freep(&data->video_dst_data[0]);
		memset(data->video_dst_data, 0, sizeof(data->video_dst_data));
		memset(data->video_dst_linesize, 0,
		       sizeof(data->video_dst_linesize));
	}
	if (data->audio_buf[0])
		av_freep(&data->audio_buf[0]);
	data->audio_buf[0] = NULL;
	data->audio_buf[1] = NULL;
	data->audio_buf_samples = 0;
	data->audio_buf_linesize = 0;

	data->video_stream_idx = -1;
	data->audio_stream_idx = -1;
	data->audio_open_tries = 0;
	data->sws_width = 0;
	data->sws_height = 0;
	data->sws_src_range = 0;
	data->swr_sample_rate = 0;
	data->swr_channels = 0;

	/* Force a fresh PTS anchor and colour recalculation on reconnect */
	data->ts_anchored = false;
	data->cached_color_valid = false;
}

/* Map the decoded PTS onto the OBS wallclock timeline. Video and audio share
 * one anchor, which is what keeps them locked to each other -- stamping each
 * stream with its own os_gettime_ns() at decode-completion time makes drift
 * structural. */
static uint64_t frame_timestamp_ns(struct irl_source_data *data, AVFrame *frame,
				   int stream_idx)
{
	int64_t pts = frame->best_effort_timestamp;
	if (pts == AV_NOPTS_VALUE)
		pts = frame->pts;

	if (pts == AV_NOPTS_VALUE || !data->fmt_ctx || stream_idx < 0 ||
	    stream_idx >= (int)data->fmt_ctx->nb_streams) {
		/* Unusable PTS: fall back to wallclock and drop the anchor so
		 * the next good timestamp re-establishes it. */
		data->ts_anchored = false;
		return os_gettime_ns();
	}

	const AVRational ns_tb = {1, 1000000000};
	int64_t pts_ns = av_rescale_q(
		pts, data->fmt_ctx->streams[stream_idx]->time_base, ns_tb);

	if (data->ts_anchored) {
		int64_t out = (int64_t)data->ts_base_wall_ns +
			      (pts_ns - data->ts_base_pts_ns);
		int64_t drift = out - data->ts_last_out_ns;

		if (drift >= -TS_JUMP_THRESHOLD_NS &&
		    drift <= TS_JUMP_THRESHOLD_NS) {
			data->ts_last_out_ns = out;
			return (uint64_t)out;
		}
	}

	data->ts_base_wall_ns = os_gettime_ns();
	data->ts_base_pts_ns = pts_ns;
	data->ts_last_out_ns = (int64_t)data->ts_base_wall_ns;
	data->ts_anchored = true;
	return data->ts_base_wall_ns;
}

static enum video_format ffmpeg_to_obs_format(enum AVPixelFormat fmt,
					       bool *full_range)
{
	*full_range = false;
	switch (fmt) {
	case AV_PIX_FMT_YUV420P:
		return VIDEO_FORMAT_I420;
	case AV_PIX_FMT_YUVJ420P:
		*full_range = true;
		return VIDEO_FORMAT_I420;
	case AV_PIX_FMT_NV12:
		return VIDEO_FORMAT_NV12;
	case AV_PIX_FMT_YUV422P:
		return VIDEO_FORMAT_I422;
	case AV_PIX_FMT_YUVJ422P:
		*full_range = true;
		return VIDEO_FORMAT_I422;
	case AV_PIX_FMT_YUV444P:
		return VIDEO_FORMAT_I444;
	case AV_PIX_FMT_YUVJ444P:
		*full_range = true;
		return VIDEO_FORMAT_I444;
	case AV_PIX_FMT_UYVY422:
		return VIDEO_FORMAT_UYVY;
	case AV_PIX_FMT_YUYV422:
		return VIDEO_FORMAT_YUY2;
	/* 10-bit: without these the frame is converted down to 8-bit NV12,
	 * losing depth and costing a full-frame sws pass plus a second copy */
	case AV_PIX_FMT_P010LE:
		return VIDEO_FORMAT_P010;
	case AV_PIX_FMT_YUV420P10LE:
		return VIDEO_FORMAT_I010;
	case AV_PIX_FMT_RGBA:
		return VIDEO_FORMAT_RGBA;
	case AV_PIX_FMT_BGRA:
		return VIDEO_FORMAT_BGRA;
	case AV_PIX_FMT_BGR24:
		return VIDEO_FORMAT_BGR3;
	default:
		return VIDEO_FORMAT_NONE;
	}
}

/* Trust what the bitstream signals; only guess when it says "unspecified". */
static enum video_colorspace pick_colorspace(const AVFrame *frame, int h)
{
	switch (frame->colorspace) {
	case AVCOL_SPC_BT709:
		return VIDEO_CS_709;
	case AVCOL_SPC_BT470BG:
	case AVCOL_SPC_SMPTE170M:
		return VIDEO_CS_601;
	case AVCOL_SPC_BT2020_NCL:
	case AVCOL_SPC_BT2020_CL:
		if (frame->color_trc == AVCOL_TRC_SMPTE2084)
			return VIDEO_CS_2100_PQ;
		if (frame->color_trc == AVCOL_TRC_ARIB_STD_B67)
			return VIDEO_CS_2100_HLG;
		return VIDEO_CS_709;
	default:
		return (h >= 720) ? VIDEO_CS_709 : VIDEO_CS_601;
	}
}

/* video_format_get_parameters_for_format builds and inverts a float matrix
 * inside libobs. Its inputs only change when the stream format changes, so
 * cache the result instead of recomputing it on every frame. */
static void apply_color_params(struct irl_source_data *data,
			       struct obs_source_frame *obs_frame,
			       enum video_colorspace cs,
			       enum video_format obs_fmt, bool full_range)
{
	if (!data->cached_color_valid || data->cached_cs != cs ||
	    data->cached_obs_fmt != obs_fmt ||
	    data->cached_full_range != full_range) {
		video_format_get_parameters_for_format(
			cs,
			full_range ? VIDEO_RANGE_FULL : VIDEO_RANGE_PARTIAL,
			obs_fmt, data->cached_color_matrix,
			data->cached_color_range_min,
			data->cached_color_range_max);
		data->cached_cs = cs;
		data->cached_obs_fmt = obs_fmt;
		data->cached_full_range = full_range;
		data->cached_color_valid = true;
	}

	memcpy(obs_frame->color_matrix, data->cached_color_matrix,
	       sizeof(obs_frame->color_matrix));
	memcpy(obs_frame->color_range_min, data->cached_color_range_min,
	       sizeof(obs_frame->color_range_min));
	memcpy(obs_frame->color_range_max, data->cached_color_range_max,
	       sizeof(obs_frame->color_range_max));
}

static void output_video_frame(struct irl_source_data *data, AVFrame *frame)
{
	int w = frame->width;
	int h = frame->height;
	enum AVPixelFormat src_fmt = (enum AVPixelFormat)frame->format;
	bool full_range = false;

	enum video_format obs_fmt = ffmpeg_to_obs_format(src_fmt, &full_range);

	/* A modern phone encoder signals full range via AVCOL_RANGE_JPEG on a
	 * plain YUV420P frame rather than using the deprecated YUVJ formats */
	if (frame->color_range == AVCOL_RANGE_JPEG)
		full_range = true;

	if (!data->stats_video_pixfmt[0])
		snprintf(data->stats_video_pixfmt,
			 sizeof(data->stats_video_pixfmt), "%s",
			 av_get_pix_fmt_name(src_fmt));

	if (obs_fmt != VIDEO_FORMAT_NONE) {
		if (w != data->sws_width || h != data->sws_height ||
		    src_fmt != data->sws_src_fmt) {
			data->sws_width = w;
			data->sws_height = h;
			data->sws_src_fmt = src_fmt;
			dbg_log(LOG_DEBUG,
			     "[%s] Video: %s %dx%d -> direct output (fmt=%d, full_range=%d)",
			     PLUGIN_NAME,
			     av_get_pix_fmt_name(src_fmt), w, h,
			     obs_fmt, full_range);
		}

		enum video_colorspace cs = pick_colorspace(frame, h);

		struct obs_source_frame obs_frame = {0};
		for (int i = 0; i < MAX_AV_PLANES && frame->data[i]; i++) {
			obs_frame.data[i] = frame->data[i];
			obs_frame.linesize[i] =
				(uint32_t)frame->linesize[i];
		}
		obs_frame.width = (uint32_t)w;
		obs_frame.height = (uint32_t)h;
		obs_frame.format = obs_fmt;
		obs_frame.full_range = full_range;
		obs_frame.timestamp = frame_timestamp_ns(
			data, frame, data->video_stream_idx);

		apply_color_params(data, &obs_frame, cs, obs_fmt, full_range);

		obs_source_output_video(data->source, &obs_frame);
		data->last_frame_time_ns = obs_frame.timestamp;
		return;
	}

	enum video_colorspace cs = pick_colorspace(frame, h);
	int src_range = full_range ? 1 : 0;

	if (w != data->sws_width || h != data->sws_height ||
	    src_fmt != data->sws_src_fmt || src_range != data->sws_src_range) {
		sws_freeContext(data->sws_ctx);
		/* Dimensions match, but this path is only reached for formats
		 * that need chroma resampling on the way to NV12, and point
		 * sampling aliases colour edges there. */
		data->sws_ctx = sws_getContext(w, h, src_fmt, w, h,
					       AV_PIX_FMT_NV12,
					       SWS_BILINEAR, NULL, NULL,
					       NULL);

		/* swscale can only see the pixel format, so a full-range frame
		 * tagged via AVCOL_RANGE_JPEG would otherwise pass through
		 * unconverted. Normalise to limited-range NV12 here and hand
		 * OBS a frame whose range we know. */
		if (data->sws_ctx) {
			const int *coeff = sws_getCoefficients(
				cs == VIDEO_CS_601 ? SWS_CS_ITU601
						   : SWS_CS_ITU709);
			sws_setColorspaceDetails(data->sws_ctx, coeff,
						 src_range, coeff, 0, 0,
						 1 << 16, 1 << 16);
		}

		av_freep(&data->video_dst_data[0]);
		memset(data->video_dst_data, 0, sizeof(data->video_dst_data));
		av_image_alloc(data->video_dst_data, data->video_dst_linesize,
			       w, h, AV_PIX_FMT_NV12, 32);

		data->sws_width = w;
		data->sws_height = h;
		data->sws_src_fmt = src_fmt;
		data->sws_src_range = src_range;

		dbg_log(LOG_DEBUG,
		     "[%s] Video: %s %dx%d (range=%d) -> NV12 sws conversion",
		     PLUGIN_NAME,
		     av_get_pix_fmt_name(src_fmt), w, h, src_range);
	}

	if (!data->sws_ctx || !data->video_dst_data[0])
		return;

	sws_scale(data->sws_ctx, (const uint8_t *const *)frame->data,
		  frame->linesize, 0, h, data->video_dst_data,
		  data->video_dst_linesize);

	struct obs_source_frame obs_frame = {0};
	obs_frame.data[0] = data->video_dst_data[0];
	obs_frame.data[1] = data->video_dst_data[1];
	obs_frame.linesize[0] = (uint32_t)data->video_dst_linesize[0];
	obs_frame.linesize[1] = (uint32_t)data->video_dst_linesize[1];
	obs_frame.width = (uint32_t)w;
	obs_frame.height = (uint32_t)h;
	obs_frame.format = VIDEO_FORMAT_NV12;
	obs_frame.full_range = false;
	obs_frame.timestamp =
		frame_timestamp_ns(data, frame, data->video_stream_idx);

	apply_color_params(data, &obs_frame, cs, VIDEO_FORMAT_NV12, false);

	obs_source_output_video(data->source, &obs_frame);
	data->last_frame_time_ns = obs_frame.timestamp;
}

static void output_audio_frame(struct irl_source_data *data, AVFrame *frame)
{
	int in_rate = frame->sample_rate;
	int in_ch = frame->ch_layout.nb_channels;

	if (!data->swr_ctx || in_rate != data->swr_sample_rate ||
	    in_ch != data->swr_channels) {
		swr_free(&data->swr_ctx);

		AVChannelLayout out_layout = AV_CHANNEL_LAYOUT_STEREO;

		int ret = swr_alloc_set_opts2(
			&data->swr_ctx, &out_layout, AV_SAMPLE_FMT_FLTP,
			48000, &frame->ch_layout,
			(enum AVSampleFormat)frame->format, in_rate, 0, NULL);
		if (ret < 0 || swr_init(data->swr_ctx) < 0) {
			swr_free(&data->swr_ctx);
			return;
		}

		data->swr_sample_rate = in_rate;
		data->swr_channels = in_ch;
	}

	int out_samples =
		swr_get_out_samples(data->swr_ctx, frame->nb_samples);
	if (out_samples <= 0)
		return;

	/* Reused across frames; only reallocated when a frame needs more room
	 * than the last one did. */
	if (out_samples > data->audio_buf_samples) {
		if (data->audio_buf[0])
			av_freep(&data->audio_buf[0]);
		data->audio_buf[0] = NULL;
		data->audio_buf[1] = NULL;
		data->audio_buf_samples = 0;

		if (av_samples_alloc(data->audio_buf, &data->audio_buf_linesize,
				     2, out_samples, AV_SAMPLE_FMT_FLTP,
				     0) < 0) {
			data->audio_buf[0] = NULL;
			data->audio_buf[1] = NULL;
			return;
		}
		data->audio_buf_samples = out_samples;
	}

	if (!data->audio_buf[0])
		return;

	out_samples = swr_convert(data->swr_ctx, data->audio_buf, out_samples,
				  (const uint8_t **)frame->extended_data,
				  frame->nb_samples);
	if (out_samples <= 0)
		return;

	struct obs_source_audio obs_audio = {0};
	obs_audio.data[0] = data->audio_buf[0];
	obs_audio.data[1] = data->audio_buf[1];
	obs_audio.frames = (uint32_t)out_samples;
	obs_audio.speakers = SPEAKERS_STEREO;
	obs_audio.format = AUDIO_FORMAT_FLOAT_PLANAR;
	obs_audio.samples_per_sec = 48000;
	obs_audio.timestamp =
		frame_timestamp_ns(data, frame, data->audio_stream_idx);

	obs_source_output_audio(data->source, &obs_audio);
}

/* FLV/RTMP creates a stream the first time it sees a tag of that type, and the
 * probe window is deliberately short (plus nobuffer in low latency mode), so
 * the audio stream regularly turns up only once packets are already flowing.
 * Without this the source stays silent for the whole session. */
static void try_late_audio_open(struct irl_source_data *data, int stream_idx)
{
	if (data->audio_stream_idx >= 0 || !data->fmt_ctx ||
	    data->audio_open_tries >= AUDIO_OPEN_MAX_TRIES)
		return;

	if (stream_idx < 0 || stream_idx >= (int)data->fmt_ctx->nb_streams)
		return;

	if (data->fmt_ctx->streams[stream_idx]->codecpar->codec_type !=
	    AVMEDIA_TYPE_AUDIO)
		return;

	data->audio_open_tries++;

	if (open_audio_stream(data, (unsigned)stream_idx))
		dbg_log(LOG_INFO,
		     "[%s] Audio stream #%d appeared after the probe window",
		     PLUGIN_NAME, stream_idx);
}

bool decoder_decode_packet(struct irl_source_data *data, AVPacket *pkt)
{
	try_late_audio_open(data, pkt->stream_index);

	if (pkt->stream_index == data->video_stream_idx &&
	    data->video_dec_ctx && data->dec_video_frame) {
		int send_ret =
			avcodec_send_packet(data->video_dec_ctx, pkt);
		data->dec_vid_pkt_count++;

		if (send_ret < 0) {
			if (data->dec_vid_pkt_count <= 5)
				dbg_log(LOG_WARNING,
				     "[%s] avcodec_send_packet failed: %d (pkt #%d, size=%d)",
				     PLUGIN_NAME, send_ret,
				     data->dec_vid_pkt_count, pkt->size);
			return true;
		}

		AVFrame *frame = data->dec_video_frame;
		while (avcodec_receive_frame(data->video_dec_ctx, frame) == 0) {
			data->dec_vid_frame_count++;
			if (data->dec_vid_frame_count <= 3 ||
			    (data->dec_vid_frame_count % 300 == 0))
				dbg_log(LOG_DEBUG,
				     "[%s] Video frame #%d decoded (fmt=%d %dx%d)",
				     PLUGIN_NAME,
				     data->dec_vid_frame_count,
				     frame->format,
				     frame->width, frame->height);
			output_video_frame(data, frame);
			data->stats_total_frames++;
			av_frame_unref(frame);
		}

		if (data->dec_vid_pkt_count == 30 &&
		    data->dec_vid_frame_count == 0)
			dbg_log(LOG_WARNING,
			     "[%s] 30 video packets sent but 0 frames decoded",
			     PLUGIN_NAME);

		return true;

	} else if (pkt->stream_index == data->audio_stream_idx &&
		   data->audio_dec_ctx && data->dec_audio_frame) {
		if (avcodec_send_packet(data->audio_dec_ctx, pkt) < 0)
			return true;

		AVFrame *frame = data->dec_audio_frame;
		while (avcodec_receive_frame(data->audio_dec_ctx, frame) ==
		       0) {
			output_audio_frame(data, frame);
			av_frame_unref(frame);
		}
		return true;
	}

	return false;
}
