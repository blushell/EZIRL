#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/threading.h>
#include <string.h>
#include <stdio.h>
#include <curl/curl.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#endif

#include "irl-source.h"
#include "obfuscation.h"
#include "translations.h"
#include "help-dialog.hpp"
#include "stats-dialog.hpp"
#include "webhook.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("ezirl", "en-US")

/* ---- IP detection (global) ---- */

char g_local_ip[64] = "";
char g_external_ip[64] = "";

static void detect_local_ip(void)
{
#ifdef _WIN32
	WSADATA wsa;
	WSAStartup(MAKEWORD(2, 2), &wsa);

	ULONG buf_size = 15000;
	PIP_ADAPTER_ADDRESSES addrs = (PIP_ADAPTER_ADDRESSES)malloc(buf_size);
	if (!addrs) {
		snprintf(g_local_ip, sizeof(g_local_ip), "?.?.?.?");
		return;
	}

	ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS;
	ULONG ret = GetAdaptersAddresses(AF_INET, flags, NULL, addrs,
					 &buf_size);
	if (ret == ERROR_BUFFER_OVERFLOW) {
		free(addrs);
		addrs = (PIP_ADAPTER_ADDRESSES)malloc(buf_size);
		if (!addrs) {
			snprintf(g_local_ip, sizeof(g_local_ip), "?.?.?.?");
			return;
		}
		ret = GetAdaptersAddresses(AF_INET, flags, NULL, addrs,
					  &buf_size);
	}
	if (ret != NO_ERROR) {
		free(addrs);
		snprintf(g_local_ip, sizeof(g_local_ip), "?.?.?.?");
		return;
	}

	for (PIP_ADAPTER_ADDRESSES a = addrs; a; a = a->Next) {
		if (a->OperStatus != IfOperStatusUp)
			continue;
		if (!a->FirstGatewayAddress)
			continue;
		if (a->IfType != IF_TYPE_ETHERNET_CSMACD &&
		    a->IfType != IF_TYPE_IEEE80211)
			continue;

		PIP_ADAPTER_UNICAST_ADDRESS ua = a->FirstUnicastAddress;
		for (; ua; ua = ua->Next) {
			struct sockaddr_in *sa =
				(struct sockaddr_in *)ua->Address.lpSockaddr;
			if (sa->sin_family == AF_INET) {
				inet_ntop(AF_INET, &sa->sin_addr, g_local_ip,
					  sizeof(g_local_ip));
				free(addrs);
				return;
			}
		}
	}
	free(addrs);
	snprintf(g_local_ip, sizeof(g_local_ip), "?.?.?.?");

#else
	struct ifaddrs *ifas, *ifa;
	if (getifaddrs(&ifas) == -1) {
		snprintf(g_local_ip, sizeof(g_local_ip), "?.?.?.?");
		return;
	}
	for (ifa = ifas; ifa; ifa = ifa->ifa_next) {
		if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET)
			continue;
		if (ifa->ifa_flags & IFF_LOOPBACK)
			continue;
		if (!(ifa->ifa_flags & IFF_UP))
			continue;
		struct sockaddr_in *sa =
			(struct sockaddr_in *)ifa->ifa_addr;
		inet_ntop(AF_INET, &sa->sin_addr, g_local_ip,
			  sizeof(g_local_ip));
		break;
	}
	freeifaddrs(ifas);
	if (!g_local_ip[0])
		snprintf(g_local_ip, sizeof(g_local_ip), "?.?.?.?");
#endif
}

struct http_body {
	char *buf;
	size_t cap;
	size_t len;
};

static size_t http_write_cb(char *ptr, size_t size, size_t nmemb, void *ud)
{
	struct http_body *b = ud;
	size_t n = size * nmemb;
	size_t room = b->cap - 1 - b->len;
	size_t take = n < room ? n : room;

	memcpy(b->buf + b->len, ptr, take);
	b->len += take;
	b->buf[b->len] = '\0';
	return n;
}

/* curl polls this at least once a second, connect and DNS included */
static int http_abort_cb(void *p, curl_off_t dltotal, curl_off_t dlnow,
			 curl_off_t ultotal, curl_off_t ulnow)
{
	UNUSED_PARAMETER(dltotal);
	UNUSED_PARAMETER(dlnow);
	UNUSED_PARAMETER(ultotal);
	UNUSED_PARAMETER(ulnow);
	const volatile bool *keep_going = p;
	return *keep_going ? 0 : 1;
}

/* Plain-HTTP GET that writes the first token of the response body to out, or
 * "?" on failure. Bounded by timeouts and abandoned as soon as *keep_going
 * turns false: these run on threads that OBS waits for when it closes. */
static void http_get_body(const char *host, const char *path, char *out,
			  size_t out_sz, const volatile bool *keep_going)
{
	snprintf(out, out_sz, "?");

	CURL *curl = curl_easy_init();
	if (!curl)
		return;

	char url[768];
	snprintf(url, sizeof(url), "http://%s%s", host, path);

	char body[512] = "";
	struct http_body b = {body, sizeof(body), 0};

	curl_easy_setopt(curl, CURLOPT_URL, url);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, http_write_cb);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &b);
	curl_easy_setopt(curl, CURLOPT_IPRESOLVE, (long)CURL_IPRESOLVE_V4);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, http_abort_cb);
	curl_easy_setopt(curl, CURLOPT_XFERINFODATA, (void *)keep_going);

	CURLcode res = curl_easy_perform(curl);
	curl_easy_cleanup(curl);
	if (res != CURLE_OK)
		return;

	char *tok = body;
	while (*tok == ' ' || *tok == '\r' || *tok == '\n')
		tok++;
	char *end = tok;
	while (*end && *end != '\r' && *end != '\n' && *end != ' ')
		end++;
	*end = '\0';
	if (*tok)
		snprintf(out, out_sz, "%s", tok);
}

/* ---- DuckDNS update ---- */

void duckdns_update(const char *domain, const char *token,
		    const volatile bool *keep_going)
{
	if (!domain || !domain[0] || !token || !token[0])
		return;

	char path[512];
	snprintf(path, sizeof(path), obf_duckdns_update_fmt(), domain, token);

	char result[256] = {0};
	http_get_body(obf_duckdns_host(), path, result, sizeof(result),
		      keep_going);

	if (strncmp(result, "OK", 2) == 0 || strncmp(result, "KO", 2) == 0) {
		dbg_log(LOG_DEBUG, "[%s] DuckDNS update for %s.duckdns.org: %s",
		     PLUGIN_NAME, domain, result);
	} else {
		dbg_log(LOG_WARNING, "[%s] DuckDNS update failed: %s",
		     PLUGIN_NAME, result);
	}
}

/* ---- IP monitoring ---- */

static volatile bool g_ip_thread_active = false;
static bool g_ip_thread_created = false;
static pthread_t g_ip_thread;

static void trigger_duckdns_update(void)
{
	char *dd = NULL;
	char *dt = NULL;

	/* Copy the first configured domain out under the list lock; the HTTP
	 * call happens without it so a source can be destroyed meanwhile */
	pthread_mutex_lock(&g_irl_sources_mutex);
	for (int i = 0; i < g_irl_source_count && !dd; i++) {
		struct irl_source_data *d = g_irl_sources[i];
		if (!d)
			continue;

		pthread_mutex_lock(&d->mutex);
		if (d->duckdns_domain && d->duckdns_domain[0] &&
		    d->duckdns_token && d->duckdns_token[0]) {
			dd = bstrdup(d->duckdns_domain);
			dt = bstrdup(d->duckdns_token);
		}
		pthread_mutex_unlock(&d->mutex);
	}
	pthread_mutex_unlock(&g_irl_sources_mutex);

	if (dd)
		duckdns_update(dd, dt, &g_ip_thread_active);
	bfree(dd);
	bfree(dt);
}

#define IP_CHECK_INTERVAL_SEC 60

static void *ip_detect_thread(void *arg)
{
	UNUSED_PARAMETER(arg);

	detect_local_ip();
	http_get_body(obf_ipify_host(), "/", g_external_ip,
		      sizeof(g_external_ip), &g_ip_thread_active);
	dbg_log(LOG_DEBUG, "[%s] Local IP: %s, External IP: %s", PLUGIN_NAME,
	     g_local_ip, g_external_ip);

	while (g_ip_thread_active) {
		for (int i = 0; i < IP_CHECK_INTERVAL_SEC * 10 &&
				g_ip_thread_active; i++)
			os_sleep_ms(100);

		if (!g_ip_thread_active)
			break;

		char new_ip[64] = {0};
		http_get_body(obf_ipify_host(), "/", new_ip, sizeof(new_ip),
			      &g_ip_thread_active);

		if (new_ip[0] && strcmp(new_ip, "?") != 0 &&
		    strcmp(new_ip, g_external_ip) != 0) {
			dbg_log(LOG_DEBUG,
			     "[%s] External IP changed: %s -> %s",
			     PLUGIN_NAME, g_external_ip, new_ip);
			snprintf(g_external_ip, sizeof(g_external_ip),
				 "%s", new_ip);
			trigger_duckdns_update();
		}
	}

	return NULL;
}

/* ---- Tools menu ---- */

static void tools_menu_cb(void *private_data)
{
	UNUSED_PARAMETER(private_data);
	help_dialog_show(g_local_ip, g_external_ip, PLUGIN_VERSION);
}

static void tools_stats_cb(void *private_data)
{
	UNUSED_PARAMETER(private_data);
	stats_dialog_show();
}

/* ---- module lifecycle ---- */

static void frontend_event_cb(enum obs_frontend_event event, void *priv)
{
	UNUSED_PARAMETER(priv);
	if (event != OBS_FRONTEND_EVENT_EXIT)
		return;

	/* The frontend API is torn down right after EXIT, before
	 * obs_module_unload runs, so the dock has to go now */
	stats_dock_unregister();

	/* Start winding the IP thread down while OBS finishes closing */
	g_ip_thread_active = false;
	blog(LOG_INFO, "[%s] OBS exiting", PLUGIN_NAME);
}

bool obs_module_load(void)
{
	curl_global_init(CURL_GLOBAL_DEFAULT);

	curl_version_info_data *vi = curl_version_info(CURLVERSION_NOW);
	if (vi) {
		dbg_log(LOG_INFO,
		     "[%s] curl %s, SSL: %s, features: 0x%x",
		     PLUGIN_NAME, vi->version,
		     vi->ssl_version ? vi->ssl_version : "none",
		     (unsigned)vi->features);
	}

	obs_register_source(&irl_source_info);

	g_ip_thread_active = true;
	g_ip_thread_created =
		pthread_create(&g_ip_thread, NULL, ip_detect_thread, NULL) == 0;
	if (!g_ip_thread_created)
		g_ip_thread_active = false;

	dbg_log(LOG_INFO, "[%s] Plugin loaded (v%s)", PLUGIN_NAME, PLUGIN_VERSION);
	return true;
}

void obs_module_post_load(void)
{
	obs_frontend_add_tools_menu_item(tr_tools_menu_help(),
					 tools_menu_cb, NULL);
	obs_frontend_add_tools_menu_item(tr_tools_menu_stats(),
					 tools_stats_cb, NULL);

	/* Registered up front so it shows in View -> Docks and restores its
	 * position on the next OBS start */
	stats_dock_register();
	obs_frontend_add_event_callback(frontend_event_cb, NULL);

	dbg_log(LOG_DEBUG, "[%s] Tools menu registered", PLUGIN_NAME);
}

void obs_module_unload(void)
{
	blog(LOG_INFO, "[%s] Unloading", PLUGIN_NAME);
	uint64_t t0 = os_gettime_ns();

	if (g_ip_thread_created) {
		g_ip_thread_active = false;
		pthread_join(g_ip_thread, NULL);
		g_ip_thread_created = false;
	}

	/* No curl handle may outlive curl_global_cleanup */
	webhook_shutdown();
	curl_global_cleanup();
	blog(LOG_INFO, "[%s] Unloaded in %llu ms", PLUGIN_NAME,
	     (unsigned long long)((os_gettime_ns() - t0) / 1000000));
}
