#include "api.h"
#include "json.h"
#include "net.h"
#include <stdio.h>
#include <string.h>

#define MAX_TOKENS 2048

static jtok g_tokens[MAX_TOKENS];

void api_init(api_client *c, const char *base_url, const char *token_path) {
	memset(c, 0, sizeof *c);
	snprintf(c->base_url, sizeof c->base_url, "%s", base_url && *base_url ? base_url : API_DEFAULT_URL);
	snprintf(c->token_path, sizeof c->token_path, "%s", token_path ? token_path : "");
	if (c->token_path[0]) {
		FILE *f = fopen(c->token_path, "r");
		if (f) {
			if (fgets(c->token, sizeof c->token, f)) c->token[strcspn(c->token, "\r\n")] = 0;
			fclose(f);
		}
	}
}

bool api_logged_in(const api_client *c) { return c->token[0] != 0; }

static void save_token(api_client *c) {
	if (!c->token_path[0]) return;
	FILE *f = fopen(c->token_path, "w");
	if (!f) return;
	fputs(c->token, f);
	fclose(f);
}

void api_logout(api_client *c) {
	c->token[0] = 0;
	memset(&c->user, 0, sizeof c->user);
	save_token(c);
}

// Sends the request and parses the JSON reply into doc (tokens in g_tokens). The caller frees *resp.
static api_result call(api_client *c, const char *method, const char *path, const char *body, net_response *resp, jdoc *doc) {
	api_result r;
	memset(&r, 0, sizeof r);
	char url[256];
	snprintf(url, sizeof url, "%s%s", c->base_url, path);
	net_request(method, url, body, c->token, resp);
	r.status = resp->status;
	if (resp->status == 0) {
		snprintf(r.error, sizeof r.error, "network");
		snprintf(r.message, sizeof r.message, "%s", resp->error[0] ? resp->error : "Can't reach the server.");
		return r;
	}
	if (!resp->body || !json_parse(doc, resp->body, resp->len, g_tokens, MAX_TOKENS) || doc->tok[0].type != J_OBJECT) {
		snprintf(r.error, sizeof r.error, "bad_response");
		snprintf(r.message, sizeof r.message, "Unexpected server reply (HTTP %ld).", resp->status);
		return r;
	}
	r.ok = json_get_bool(doc, 0, "ok", false);
	json_get_str(doc, 0, "error", r.error, sizeof r.error);
	json_get_str(doc, 0, "message", r.message, sizeof r.message);
	// The server no longer accepts this token: forget it so the login screen comes back.
	if (resp->status == 401 && strcmp(path, "/user/login") != 0) api_logout(c);
	return r;
}

static void read_user(const jdoc *d, int u, api_user *out) {
	if (u < 0) return;
	json_get_str(d, u, "id", out->id, sizeof out->id);
	json_get_str(d, u, "username", out->username, sizeof out->username);
	json_get_str(d, u, "avatarId", out->avatar_id, sizeof out->avatar_id);
	out->coins = (int)json_get_int(d, u, "coins", 0);
	out->coupons = (int)json_get_int(d, u, "coupons", 0);
	out->rating = (int)json_get_int(d, u, "rating", 0);
	out->wins = (int)json_get_int(d, u, "wins", 0);
	out->losses = (int)json_get_int(d, u, "losses", 0);
}

api_result api_health(api_client *c) {
	net_response resp; jdoc d;
	api_result r = call(c, "GET", "/health", NULL, &resp, &d);
	net_free(&resp);
	return r;
}

api_result api_login(api_client *c, const char *username, const char *password, bool create_account) {
	char user_json[64], pass_json[300], body[512];
	if (!json_escape(username, user_json, sizeof user_json) || !json_escape(password, pass_json, sizeof pass_json)) {
		api_result r = { false, 0, "bad_field", "Username or password too long." };
		return r;
	}
	snprintf(body, sizeof body, "{\"username\":%s,\"password\":%s,\"platform\":\"3ds\"}", user_json, pass_json);
	net_response resp; jdoc d;
	api_result r = call(c, "POST", create_account ? "/user/register" : "/user/login", body, &resp, &d);
	if (r.ok) {
		json_get_str(&d, 0, "token", c->token, sizeof c->token);
		read_user(&d, json_get(&d, 0, "user"), &c->user);
		save_token(c);
	}
	net_free(&resp);
	memset(body, 0, sizeof body);
	memset(pass_json, 0, sizeof pass_json);
	return r;
}

api_result api_refresh_state(api_client *c) {
	net_response resp; jdoc d;
	api_result r = call(c, "GET", "/session/state", NULL, &resp, &d);
	if (r.ok) {
		read_user(&d, json_get(&d, 0, "user"), &c->user);
		int owned = json_get(&d, 0, "ownedMortys");
		c->owned_mortys = owned >= 0 ? d.tok[owned].size : 0;
		c->deck_size = 0;
		int decks = json_get(&d, 0, "decks");
		for (int i = 0; decks >= 0 && i < d.tok[decks].size; i++) {
			int deck = json_at(&d, decks, i);
			if (json_get_bool(&d, deck, "active", false)) {
				int ids = json_get(&d, deck, "mortyIds");
				c->deck_size = ids >= 0 ? d.tok[ids].size : 0;
			}
		}
	}
	net_free(&resp);
	return r;
}

api_result api_refresh_energy(api_client *c) {
	net_response resp; jdoc d;
	api_result r = call(c, "GET", "/arena/energy/fetch", NULL, &resp, &d);
	if (r.ok) {
		c->energy = (int)json_get_int(&d, 0, "energy", 0);
		c->energy_max = (int)json_get_int(&d, 0, "max", 0);
		c->energy_next_seconds = (int)json_get_int(&d, 0, "nextPointInSeconds", 0);
	}
	net_free(&resp);
	return r;
}

api_result api_refresh_scores(api_client *c) {
	net_response resp; jdoc d;
	api_result r = call(c, "GET", "/arena/scores/list?limit=50", NULL, &resp, &d);
	if (r.ok) {
		int list = json_get(&d, 0, "entries");
		c->score_count = 0;
		for (int i = 0; list >= 0 && i < d.tok[list].size && i < API_MAX_ENTRIES; i++) {
			int e = json_at(&d, list, i);
			api_score *s = &c->scores[c->score_count++];
			s->rank = (int)json_get_int(&d, e, "rank", i + 1);
			json_get_str(&d, e, "username", s->username, sizeof s->username);
			s->rating = (int)json_get_int(&d, e, "rating", 0);
			s->wins = (int)json_get_int(&d, e, "wins", 0);
			s->losses = (int)json_get_int(&d, e, "losses", 0);
		}
		int me = json_get(&d, 0, "me");
		c->my_rank = me >= 0 && d.tok[me].type == J_OBJECT ? (int)json_get_int(&d, me, "rank", 0) : 0;
	}
	net_free(&resp);
	return r;
}

const char *api_error_text(const api_result *r) {
	if (r->message[0]) return r->message;
	if (r->error[0]) return r->error;
	return "Something went wrong.";
}
