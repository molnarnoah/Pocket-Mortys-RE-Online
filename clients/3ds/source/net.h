// HTTP transport. net_curl.c implements it with libcurl + mbedTLS on the 3DS; the host tests swap in a fake.
#pragma once
#include <stddef.h>

typedef struct {
	long status;      // HTTP status, 0 when the request never reached the server
	char *body;       // NUL-terminated, owned by the response (free with net_free)
	size_t len;
	char error[128];  // transport error text when status == 0
} net_response;

int net_init(void);
void net_exit(void);

// method "GET" or "POST"; json_body may be NULL; bearer may be NULL or "".
void net_request(const char *method, const char *url, const char *json_body, const char *bearer, net_response *out);

void net_free(net_response *r);
