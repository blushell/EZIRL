#include "webhook.h"
#include <obs-module.h>
#include "debug-log.h"
#include <util/threading.h>
#include <util/platform.h>
#include <util/dstr.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <curl/curl.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <errno.h>
#ifdef __APPLE__
#include <crt_externs.h>
#define environ (*_NSGetEnviron()) /* bundles can't link environ directly */
#else
extern char **environ;
#endif
#endif

struct webhook_args {
	char *url;
	char *json_body;
};


/* Webhook threads are detached; these let module unload cancel them and wait
 * until none is left inside curl */
static volatile long g_webhooks_inflight = 0;
static volatile bool g_webhooks_shutdown = false;

static size_t discard_response(void *ptr, size_t size, size_t nmemb,
			       void *userdata)
{
	(void)ptr;
	(void)userdata;
	return size * nmemb;
}

static int abort_on_shutdown_cb(void *p, curl_off_t dltotal, curl_off_t dlnow,
				curl_off_t ultotal, curl_off_t ulnow)
{
	(void)p;
	(void)dltotal;
	(void)dlnow;
	(void)ultotal;
	(void)ulnow;
	return g_webhooks_shutdown ? 1 : 0;
}

#ifdef DEBUG_BUILD
static int webhook_curl_debug_cb(CURL *handle, curl_infotype type, char *data,
				size_t size, void *userptr)
{
	(void)handle;
	(void)userptr;

	const char *prefix;
	switch (type) {
	case CURLINFO_TEXT:
		prefix = "* ";
		break;
	case CURLINFO_SSL_DATA_IN:
	case CURLINFO_SSL_DATA_OUT:
	case CURLINFO_DATA_IN:
	case CURLINFO_DATA_OUT:
		return 0;
	case CURLINFO_HEADER_IN:
		prefix = "< ";
		break;
	case CURLINFO_HEADER_OUT:
		prefix = "> ";
		break;
	default:
		return 0;
	}

	char buf[1024];
	size_t len = size < sizeof(buf) - 1 ? size : sizeof(buf) - 1;
	memcpy(buf, data, len);
	while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r'))
		len--;
	buf[len] = '\0';

	dbg_log(LOG_INFO, "[EZIRL] curl: %s%s", prefix, buf);
	return 0;
}
#endif

static void webhook_do_send(const char *url, const char *json_body)
{
	CURL *curl = curl_easy_init();
	if (!curl) {
		dbg_log(LOG_WARNING, "[%s] Webhook: curl_easy_init failed",
		     "EZIRL");
		return;
	}

	struct curl_slist *headers = NULL;
	headers = curl_slist_append(headers, "Content-Type: application/json");

	char errbuf[CURL_ERROR_SIZE] = "";

	curl_easy_setopt(curl, CURLOPT_URL, url);
	curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json_body);
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, discard_response);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "ezirl-webhook/1.0");
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, abort_on_shutdown_cb);
#ifdef _WIN32
	curl_easy_setopt(curl, CURLOPT_SSLVERSION,
			 CURL_SSLVERSION_TLSv1_2 | CURL_SSLVERSION_MAX_TLSv1_2);
	curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NO_REVOKE);
	curl_easy_setopt(curl, CURLOPT_HTTP_VERSION,
			 (long)CURL_HTTP_VERSION_1_1);
	curl_easy_setopt(curl, CURLOPT_SSL_ENABLE_ALPN, 0L);
	curl_easy_setopt(curl, CURLOPT_IPRESOLVE, (long)CURL_IPRESOLVE_V4);
#endif
#ifdef DEBUG_BUILD
	/* Verbose tracing formats every header line; only worth it when the
	 * log calls aren't compiled out */
	curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);
	curl_easy_setopt(curl, CURLOPT_DEBUGFUNCTION, webhook_curl_debug_cb);
#endif
	curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);

	CURLcode res = curl_easy_perform(curl);
	if (res != CURLE_OK) {
		dbg_log(LOG_WARNING, "[%s] Webhook failed (%s): %s (%s)",
		     "EZIRL", url, curl_easy_strerror(res),
		     errbuf[0] ? errbuf : "no details");
	} else {
		long http_code = 0;
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
		dbg_log(LOG_DEBUG, "[%s] Webhook sent: %s (HTTP %ld)",
		     "EZIRL", url, http_code);
	}

	curl_slist_free_all(headers);
	curl_easy_cleanup(curl);
}

static void *webhook_thread_func(void *arg)
{
	struct webhook_args *wa = arg;
	webhook_do_send(wa->url, wa->json_body);
	bfree(wa->url);
	bfree(wa->json_body);
	bfree(wa);
	os_atomic_dec_long(&g_webhooks_inflight);
	return NULL;
}

/* Appends s as a JSON string literal. Source names are user-typed, so a quote
 * or backslash in one would otherwise produce a body receivers reject. */
static void json_cat_string(struct dstr *out, const char *s)
{
	dstr_cat_ch(out, '"');
	for (const unsigned char *p = (const unsigned char *)(s ? s : "");
	     *p; p++) {
		if (*p == '"' || *p == '\\') {
			dstr_cat_ch(out, '\\');
			dstr_cat_ch(out, (char)*p);
		} else if (*p < 0x20) {
			dstr_catf(out, "\\u%04x", *p);
		} else {
			dstr_cat_ch(out, (char)*p);
		}
	}
	dstr_cat_ch(out, '"');
}

static char *build_json_body(const char *event_name, const char *source_name,
			     const struct webhook_event_data *extra)
{
	struct dstr body = {0};

	dstr_cat(&body, "{\"event\":");
	json_cat_string(&body, event_name);
	dstr_cat(&body, ",\"source\":");
	json_cat_string(&body, source_name);
	dstr_catf(&body, ",\"timestamp\":%lld", (long long)time(NULL));

	if (extra) {
		dstr_catf(&body,
			  ",\"bitrate_kbps\":%lld"
			  ",\"uptime_sec\":%lld"
			  ",\"video_width\":%d"
			  ",\"video_height\":%d"
			  ",\"video_codec\":",
			  (long long)extra->bitrate_kbps,
			  (long long)extra->uptime_sec, extra->video_width,
			  extra->video_height);
		json_cat_string(&body, extra->video_codec);
	}

	dstr_cat_ch(&body, '}');
	return body.array; /* bmalloc'd: freed with bfree like before */
}

void webhook_send_async(const char *url, const char *event_name,
			const char *source_name,
			const struct webhook_event_data *extra)
{
	if (!url || !url[0] || g_webhooks_shutdown)
		return;

	struct webhook_args *wa = bzalloc(sizeof(*wa));
	wa->url = bstrdup(url);
	wa->json_body = build_json_body(event_name, source_name, extra);

	os_atomic_inc_long(&g_webhooks_inflight);

	pthread_t thread;
	if (pthread_create(&thread, NULL, webhook_thread_func, wa) == 0) {
		pthread_detach(thread);
	} else {
		os_atomic_dec_long(&g_webhooks_inflight);
		bfree(wa->url);
		bfree(wa->json_body);
		bfree(wa);
	}
}

void webhook_shutdown(void)
{
	g_webhooks_shutdown = true;

	/* The abort callback fires within about a second; the cap only guards
	 * against a resolver that ignores it */
	for (int i = 0; i < 300 && os_atomic_load_long(&g_webhooks_inflight) > 0;
	     i++)
		os_sleep_ms(10);
}

/* Starts the command through the system shell, the same way system() would,
 * but without waiting for it: no thread per command, and on Windows no
 * console window. The command is not tied to OBS and keeps running after
 * OBS exits. */
void webhook_execute_command_async(const char *command)
{
	if (!command || !command[0])
		return;

	dbg_log(LOG_DEBUG, "[%s] Executing command: %s", "EZIRL", command);

#ifdef _WIN32
	/* system() runs "%COMSPEC% /c <command>" */
	wchar_t *wcmd = NULL;
	if (!os_utf8_to_wcs_ptr(command, 0, &wcmd) || !wcmd)
		return;

	wchar_t comspec[MAX_PATH];
	DWORD n = GetEnvironmentVariableW(L"COMSPEC", comspec, MAX_PATH);
	if (n == 0 || n >= MAX_PATH)
		wcscpy(comspec, L"cmd.exe");

	size_t len = wcslen(comspec) + wcslen(wcmd) + 16;
	wchar_t *cmdline = bmalloc(len * sizeof(wchar_t));
	swprintf(cmdline, len, L"\"%ls\" /c %ls", comspec, wcmd);

	STARTUPINFOW si = {0};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi = {0};

	if (CreateProcessW(NULL, cmdline, NULL, NULL, FALSE, CREATE_NO_WINDOW,
			   NULL, NULL, &si, &pi)) {
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
	} else {
		dbg_log(LOG_WARNING, "[%s] Command failed to start (err=%lu)",
		     "EZIRL", (unsigned long)GetLastError());
	}

	bfree(cmdline);
	bfree(wcmd);
#else
	/* The outer shell backgrounds an inner one running the command
	 * verbatim and exits at once, so it can be reaped here without
	 * waiting on the command, and the command never becomes a zombie
	 * of OBS. Passing the command as $1 avoids any quoting. */
	char *argv[] = {"sh", "-c", "sh -c \"$1\" &", "sh", (char *)command,
			NULL};
	pid_t pid;
	int err = posix_spawn(&pid, "/bin/sh", NULL, NULL, argv, environ);
	if (err != 0) {
		dbg_log(LOG_WARNING, "[%s] Command failed to start (err=%d)",
		     "EZIRL", err);
		return;
	}
	while (waitpid(pid, NULL, 0) < 0 && errno == EINTR)
		;
#endif
}
