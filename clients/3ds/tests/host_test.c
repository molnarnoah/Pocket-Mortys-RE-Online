// Host-side tests for the 3DS client's portable code: the JSON reader and the API client, run against a
// fake transport that records requests and replays responses shaped like the real server's.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "api.h"
#include "json.h"
#include "net.h"

// ---- fake transport ----
static char last_method[8], last_url[256], last_body[512], last_bearer[96];
static long next_status;
static const char *next_body;

int net_init(void) { return 0; }
void net_exit(void) {}

void net_request(const char *method, const char *url, const char *json_body, const char *bearer, net_response *out) {
	memset(out, 0, sizeof *out);
	snprintf(last_method, sizeof last_method, "%s", method);
	snprintf(last_url, sizeof last_url, "%s", url);
	snprintf(last_body, sizeof last_body, "%s", json_body ? json_body : "");
	snprintf(last_bearer, sizeof last_bearer, "%s", bearer ? bearer : "");
	out->status = next_status;
	if (next_status == 0) { snprintf(out->error, sizeof out->error, "Couldn't resolve host"); return; }
	out->len = strlen(next_body);
	out->body = malloc(out->len + 1);
	memcpy(out->body, next_body, out->len + 1);
}

void net_free(net_response *r) { free(r->body); r->body = NULL; }

static void reply(long status, const char *body) { next_status = status; next_body = body; }

static int passed;
#define CHECK(name) do { printf("ok %d - %s\n", ++passed, name); } while (0)

static void test_json(void) {
	const char *s = "{ \"a\": 1, \"b\": [true, {\"c\": \"x\\\"y\\u00e9\"}, -42], \"d\": {}, \"e\": [], \"f\": null }";
	jtok tok[64]; jdoc d;
	assert(json_parse(&d, s, strlen(s), tok, 64));
	assert(json_get_int(&d, 0, "a", 0) == 1);
	int b = json_get(&d, 0, "b");
	assert(d.tok[b].size == 3);
	assert(json_bool(&d, json_at(&d, b, 0), false));
	char out[32];
	json_get_str(&d, json_at(&d, b, 1), "c", out, sizeof out);
	assert(strcmp(out, "x\"y\xc3\xa9") == 0);
	assert(json_int(&d, json_at(&d, b, 2), 0) == -42);
	assert(json_at(&d, b, 3) == -1);
	assert(d.tok[json_get(&d, 0, "d")].size == 0 && d.tok[json_get(&d, 0, "e")].size == 0);
	assert(json_get_bool(&d, 0, "f", true) == false);
	assert(json_get(&d, 0, "missing") == -1);
	assert(!json_parse(&d, "{\"a\":", 5, tok, 64));
	assert(!json_parse(&d, s, strlen(s), tok, 3)); // too few tokens
	char esc[64];
	assert(json_escape("he said \"hi\"\\\n", esc, sizeof esc) && strcmp(esc, "\"he said \\\"hi\\\"\\\\\\n\"") == 0);
	assert(!json_escape("abcdef", esc, 5));
	CHECK("json reader and escaping");
}

static void test_api(void) {
	const char *token_file = "build/host/token.txt";
	remove(token_file);
	api_client c;
	api_init(&c, NULL, token_file);
	assert(strcmp(c.base_url, API_DEFAULT_URL) == 0 && !api_logged_in(&c));

	reply(0, NULL);
	api_result r = api_health(&c);
	assert(!r.ok && r.status == 0 && strstr(api_error_text(&r), "resolve"));
	reply(200, "{\"ok\":true,\"db\":\"up\",\"time\":1}");
	assert(api_health(&c).ok && strcmp(last_url, API_DEFAULT_URL "/health") == 0 && strcmp(last_method, "GET") == 0);
	CHECK("health / network error");

	reply(401, "{\"ok\":false,\"error\":\"bad_credentials\",\"message\":\"Wrong username or password.\"}");
	r = api_login(&c, "rick", "nope", false);
	assert(!r.ok && strcmp(api_error_text(&r), "Wrong username or password.") == 0 && !api_logged_in(&c));
	assert(strcmp(last_body, "{\"username\":\"rick\",\"password\":\"nope\",\"platform\":\"3ds\"}") == 0);
	CHECK("bad login");

	const char *tok64 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
	char ok_body[512];
	snprintf(ok_body, sizeof ok_body, "{\"ok\":true,\"token\":\"%s\",\"user\":{\"id\":\"u1\",\"username\":\"morty_3ds\",\"avatarId\":null,\"coins\":5,\"coupons\":1,\"rating\":1000,\"wins\":2,\"losses\":3}}", tok64);
	reply(201, ok_body);
	r = api_login(&c, "morty_3ds", "pa\"ss\\word", true);
	assert(r.ok && api_logged_in(&c) && strcmp(c.user.username, "morty_3ds") == 0 && c.user.rating == 1000 && c.user.losses == 3);
	assert(strstr(last_url, "/user/register") && strstr(last_body, "\"pa\\\"ss\\\\word\""));
	api_client c2;
	api_init(&c2, "https://example.test", token_file);
	assert(strcmp(c2.token, tok64) == 0);
	CHECK("register, token saved and reloaded");

	reply(200, "{\"ok\":true,\"serverTime\":1,\"user\":{\"id\":\"u1\",\"username\":\"morty_3ds\",\"rating\":1016,\"wins\":3,\"losses\":3,\"coins\":55,\"coupons\":1},"
		"\"ownedMortys\":[{\"id\":\"m1\",\"mortyId\":\"MortyDefault\",\"level\":5,\"xp\":0,\"data\":{\"json\":\"{}\"},\"locked\":false},{\"id\":\"m2\"}],"
		"\"decks\":[{\"slot\":0,\"mortyIds\":[\"m1\"],\"active\":false},{\"slot\":1,\"mortyIds\":[\"m1\",\"m2\"],\"active\":true}]}");
	assert(api_refresh_state(&c).ok);
	assert(c.user.rating == 1016 && c.user.coins == 55 && c.owned_mortys == 2 && c.deck_size == 2);
	assert(strcmp(last_bearer, tok64) == 0);
	reply(200, "{\"ok\":true,\"energy\":4,\"max\":5,\"nextPointInSeconds\":1200}");
	assert(api_refresh_energy(&c).ok && c.energy == 4 && c.energy_max == 5 && c.energy_next_seconds == 1200);
	CHECK("state and energy");

	reply(200, "{\"ok\":true,\"entries\":[{\"rank\":1,\"username\":\"rick_c137\",\"avatarId\":\"x\",\"rating\":1200,\"wins\":9,\"losses\":1},"
		"{\"rank\":2,\"username\":\"morty_3ds\",\"avatarId\":null,\"rating\":1016,\"wins\":3,\"losses\":3}],\"me\":{\"rank\":2,\"rating\":1016}}");
	assert(api_refresh_scores(&c).ok && c.score_count == 2 && c.my_rank == 2);
	assert(strcmp(c.scores[0].username, "rick_c137") == 0 && c.scores[1].rating == 1016);
	reply(200, "{\"ok\":true,\"entries\":[],\"me\":null}");
	assert(api_refresh_scores(&c).ok && c.score_count == 0 && c.my_rank == 0);
	CHECK("leaderboard");

	reply(401, "{\"ok\":false,\"error\":\"unauthorized\",\"message\":\"Log in first.\"}");
	assert(!api_refresh_state(&c).ok && !api_logged_in(&c));
	api_init(&c2, NULL, token_file);
	assert(!api_logged_in(&c2));
	reply(502, "<html>bad gateway</html>");
	r = api_health(&c);
	assert(!r.ok && strcmp(r.error, "bad_response") == 0);
	CHECK("expired token is forgotten, non-JSON replies");
	remove(token_file);
}

int main(void) {
	test_json();
	test_api();
	printf("all %d checks passed\n", passed);
	return 0;
}
