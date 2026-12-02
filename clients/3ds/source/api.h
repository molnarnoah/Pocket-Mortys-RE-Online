// Pocket Mortys RE Online API for the 3DS client. Blocking calls - run them from the network thread
// (see main.c) so the UI keeps drawing.
#pragma once
#include <stdbool.h>

#define API_DEFAULT_URL "https://pocket-mortys-re-online-api.molnarnoahh.workers.dev"
#define API_MAX_ENTRIES 50

typedef struct {
	char id[32];
	char username[24];
	char avatar_id[48];
	int coins, coupons, rating, wins, losses;
} api_user;

typedef struct {
	int rank;
	char username[24];
	int rating, wins, losses;
} api_score;

typedef struct {
	bool ok;
	long status;
	char error[48];
	char message[128];
} api_result;

typedef struct {
	char base_url[128];
	char token[72];
	char token_path[128]; // where the token is saved (sdmc on the console), "" = don't persist
	api_user user;
	int energy, energy_max, energy_next_seconds;
	api_score scores[API_MAX_ENTRIES];
	int score_count, my_rank;
	int owned_mortys, deck_size;
} api_client;

void api_init(api_client *c, const char *base_url, const char *token_path);
bool api_logged_in(const api_client *c);
void api_logout(api_client *c);

api_result api_health(api_client *c);
api_result api_login(api_client *c, const char *username, const char *password, bool create_account);
api_result api_refresh_state(api_client *c);   // user + owned Morty / deck counts
api_result api_refresh_energy(api_client *c);
api_result api_refresh_scores(api_client *c);

// Human readable text for a failed result.
const char *api_error_text(const api_result *r);
