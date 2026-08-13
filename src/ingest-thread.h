#pragma once

#include "irl-source.h"

void ingest_thread_start(struct irl_source_data *data);
void ingest_thread_stop(struct irl_source_data *data);

/* Build an ingest URL. listener=true produces the bind URL used to open the
 * server; listener=false produces the address the user gives their phone. */
void irl_build_url(char *buf, size_t sz, bool listener, int protocol,
		   bool srtla, const char *host, int port,
		   const char *stream_key, const char *srt_streamid,
		   int srt_latency_ms, const char *srt_passphrase);
