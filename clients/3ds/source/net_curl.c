// libcurl transport for the 3DS (devkitPro portlibs 3ds-curl + 3ds-mbedtls). The 3DS's own httpc/ssl
// services only speak old TLS, so modern HTTPS (Cloudflare) goes through mbedTLS with a bundled CA list.
#include "net.h"
#include <3ds.h>
#include <curl/curl.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#define SOC_ALIGN 0x1000
#define SOC_BUFFERSIZE 0x100000

static u32 *g_soc_buffer;

int net_init(void) {
	g_soc_buffer = (u32 *)memalign(SOC_ALIGN, SOC_BUFFERSIZE);
	if (!g_soc_buffer) return -1;
	if (R_FAILED(socInit(g_soc_buffer, SOC_BUFFERSIZE))) { free(g_soc_buffer); g_soc_buffer = NULL; return -2; }
	return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK ? 0 : -3;
}

void net_exit(void) {
	curl_global_cleanup();
	if (g_soc_buffer) { socExit(); free(g_soc_buffer); g_soc_buffer = NULL; }
}

static size_t on_data(char *ptr, size_t size, size_t nmemb, void *user) {
	net_response *r = (net_response *)user;
	size_t n = size * nmemb;
	if (r->len + n > 512 * 1024) return 0; // responses are small; refuse anything absurd
	char *grown = (char *)realloc(r->body, r->len + n + 1);
	if (!grown) return 0;
	r->body = grown;
	memcpy(r->body + r->len, ptr, n);
	r->len += n;
	r->body[r->len] = 0;
	return n;
}

void net_request(const char *method, const char *url, const char *json_body, const char *bearer, net_response *out) {
	memset(out, 0, sizeof *out);
	CURL *curl = curl_easy_init();
	if (!curl) { strcpy(out->error, "curl init failed"); return; }
	struct curl_slist *headers = curl_slist_append(NULL, "Content-Type: application/json");
	char auth[96];
	if (bearer && *bearer) {
		snprintf(auth, sizeof auth, "Authorization: Bearer %s", bearer);
		headers = curl_slist_append(headers, auth);
	}
	curl_easy_setopt(curl, CURLOPT_URL, url);
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "PocketMortysRE-3DS/0.1");
	curl_easy_setopt(curl, CURLOPT_CAINFO, "romfs:/cacert.pem");
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_data);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, out);
	if (strcmp(method, "POST") == 0) curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json_body ? json_body : "{}");
	CURLcode rc = curl_easy_perform(curl);
	if (rc == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &out->status);
	else snprintf(out->error, sizeof out->error, "%s", curl_easy_strerror(rc));
	curl_slist_free_all(headers);
	curl_easy_cleanup(curl);
}

void net_free(net_response *r) {
	free(r->body);
	r->body = NULL;
	r->len = 0;
}
