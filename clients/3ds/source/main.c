// Pocket Mortys RE - Nintendo 3DS client, foundation build.
// Online features first (account, profile, arena energy, leaderboard) on a small screen/state framework;
// the campaign port plugs into the same loop once its assets are converted (see README).
// Rendering: citro2d with the console's system font, so this build needs no game assets.
#include <3ds.h>
#include <citro2d.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include <string.h>
#include "api.h"
#include "net.h"

#define TOP_W 400
#define BOT_W 320
#define SCREEN_H 240
#define DATA_DIR "sdmc:/3ds/pocket-mortys-re"
#define TOKEN_FILE DATA_DIR "/online_token.txt"

typedef enum { SCR_TITLE, SCR_LOGIN, SCR_HUB, SCR_LEADERBOARD } screen;
typedef enum { JOB_NONE, JOB_HEALTH, JOB_LOGIN, JOB_REGISTER, JOB_HUB, JOB_SCORES, JOB_QUIT } job;

static api_client g_api;
static screen g_screen = SCR_TITLE;
static char g_status[160] = "Connecting...";
static bool g_server_up;

// network worker: the UI posts one job at a time and keeps drawing while it runs
static Thread g_worker;
static LightEvent g_job_event;
static volatile job g_job = JOB_NONE;
static volatile bool g_busy;
static char g_user_in[24], g_pass_in[130];

static void post_job(job j) {
	if (g_busy) return;
	g_busy = true;
	g_job = j;
	LightEvent_Signal(&g_job_event);
}

static void set_status_from(const api_result *r, const char *ok_text) {
	snprintf(g_status, sizeof g_status, "%s", r->ok ? ok_text : api_error_text(r));
}

static void worker_main(void *arg) {
	(void)arg;
	while (true) {
		LightEvent_Wait(&g_job_event);
		job j = g_job;
		if (j == JOB_QUIT) break;
		api_result r;
		switch (j) {
		case JOB_HEALTH:
			r = api_health(&g_api);
			g_server_up = r.ok;
			snprintf(g_status, sizeof g_status, "%s", r.ok ? "Server online." : api_error_text(&r));
			if (r.ok && api_logged_in(&g_api)) {
				r = api_refresh_state(&g_api);
				if (r.ok) { api_refresh_energy(&g_api); g_screen = SCR_HUB; }
			}
			break;
		case JOB_LOGIN:
		case JOB_REGISTER:
			r = api_login(&g_api, g_user_in, g_pass_in, j == JOB_REGISTER);
			memset(g_pass_in, 0, sizeof g_pass_in);
			set_status_from(&r, j == JOB_REGISTER ? "Account created." : "Logged in.");
			if (r.ok) { api_refresh_state(&g_api); api_refresh_energy(&g_api); g_screen = SCR_HUB; }
			break;
		case JOB_HUB:
			r = api_refresh_state(&g_api);
			if (r.ok) r = api_refresh_energy(&g_api);
			set_status_from(&r, "Updated.");
			if (!api_logged_in(&g_api)) g_screen = SCR_LOGIN;
			break;
		case JOB_SCORES:
			r = api_refresh_scores(&g_api);
			set_status_from(&r, "");
			break;
		default:
			break;
		}
		g_job = JOB_NONE;
		g_busy = false;
	}
}

static bool keyboard(const char *hint, char *out, size_t out_size, bool password) {
	SwkbdState kb;
	swkbdInit(&kb, SWKBD_TYPE_WESTERN, 2, (int)out_size - 1);
	swkbdSetHintText(&kb, hint);
	if (password) swkbdSetPasswordMode(&kb, SWKBD_PASSWORD_HIDE_DELAY);
	swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
	char buf[130] = { 0 };
	SwkbdButton b = swkbdInputText(&kb, buf, sizeof buf);
	if (b != SWKBD_BUTTON_RIGHT) return false;
	snprintf(out, out_size, "%s", buf);
	memset(buf, 0, sizeof buf);
	return true;
}

// ---------------------------------------------------------------- drawing

static C2D_TextBuf g_text;

static void text(float x, float y, float size, u32 color, const char *s) {
	C2D_Text t;
	C2D_TextParse(&t, g_text, s);
	C2D_TextOptimize(&t);
	C2D_DrawText(&t, C2D_WithColor, x, y, 0.5f, size, size, color);
}

static void textf(float x, float y, float size, u32 color, const char *fmt, ...) {
	char buf[256];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	text(x, y, size, color, buf);
}

static u32 C_WHITE, C_DIM, C_GREEN, C_BG_TOP, C_BG_BOT, C_PANEL;

static void draw_top(void) {
	C2D_DrawRectSolid(0, 0, 0, TOP_W, SCREEN_H, C_BG_TOP);
	text(16, 14, 0.9f, C_GREEN, "Pocket Mortys RE");
	text(18, 44, 0.5f, C_DIM, "3DS foundation build - online services");
	switch (g_screen) {
	case SCR_TITLE:
		text(16, 90, 0.6f, C_WHITE, g_busy ? "Contacting the server..." : g_status);
		break;
	case SCR_LOGIN:
		text(16, 80, 0.6f, C_WHITE, "Log in to battle, trade and raid with");
		text(16, 100, 0.6f, C_WHITE, "players on Windows and 3DS.");
		break;
	case SCR_HUB:
		C2D_DrawRectSolid(12, 76, 0, TOP_W - 24, 120, C_PANEL);
		textf(24, 84, 0.75f, C_WHITE, "%s", g_api.user.username);
		textf(24, 114, 0.55f, C_WHITE, "Rating %d    %dW / %dL", g_api.user.rating, g_api.user.wins, g_api.user.losses);
		textf(24, 136, 0.55f, C_WHITE, "Online coins %d    Coupons %d", g_api.user.coins, g_api.user.coupons);
		textf(24, 158, 0.55f, C_WHITE, "Arena energy %d/%d    Online Mortys %d    Deck %d/5",
			g_api.energy, g_api.energy_max, g_api.owned_mortys, g_api.deck_size);
		break;
	case SCR_LEADERBOARD:
		text(16, 70, 0.6f, C_WHITE, g_api.my_rank > 0 ? "" : "Battle in the arena to get ranked.");
		if (g_api.my_rank > 0) textf(16, 70, 0.6f, C_WHITE, "You are #%d", g_api.my_rank);
		break;
	}
	text(16, 214, 0.45f, C_DIM, g_busy ? "Working..." : g_status);
}

static int g_scroll;

static void draw_bottom(void) {
	C2D_DrawRectSolid(0, 0, 0, BOT_W, SCREEN_H, C_BG_BOT);
	switch (g_screen) {
	case SCR_TITLE:
		text(12, 12, 0.55f, C_WHITE, g_server_up ? "A: continue" : "A: retry");
		text(12, 210, 0.45f, C_DIM, "START: exit");
		break;
	case SCR_LOGIN:
		text(12, 12, 0.55f, C_WHITE, "A: log in");
		text(12, 36, 0.55f, C_WHITE, "X: create an account");
		text(12, 70, 0.45f, C_DIM, "Usernames: 3-20 letters, digits, _ or -");
		text(12, 88, 0.45f, C_DIM, "Passwords: at least 8 characters");
		text(12, 210, 0.45f, C_DIM, "START: exit");
		break;
	case SCR_HUB:
		text(12, 12, 0.55f, C_WHITE, "Y: leaderboard");
		text(12, 36, 0.55f, C_WHITE, "X: refresh");
		text(12, 70, 0.45f, C_DIM, "Arena battles, decks and trading are");
		text(12, 86, 0.45f, C_DIM, "on Windows for now; 3DS support follows");
		text(12, 102, 0.45f, C_DIM, "with the campaign port.");
		text(12, 194, 0.45f, C_DIM, "SELECT: log out");
		text(12, 210, 0.45f, C_DIM, "START: exit");
		break;
	case SCR_LEADERBOARD:
		for (int i = 0; i < 10 && g_scroll + i < g_api.score_count; i++) {
			const api_score *s = &g_api.scores[g_scroll + i];
			textf(10, 8 + i * 19, 0.5f, C_WHITE, "#%-3d %-16s %5d  %dW %dL", s->rank, s->username, s->rating, s->wins, s->losses);
		}
		text(10, 210, 0.45f, C_DIM, "Up/Down: scroll    B: back");
		break;
	}
}

// ---------------------------------------------------------------- input

static bool handle_input(u32 down) {
	if (down & KEY_START) return false;
	if (g_busy) return true;
	switch (g_screen) {
	case SCR_TITLE:
		if (down & KEY_A) {
			if (g_server_up) g_screen = api_logged_in(&g_api) ? SCR_HUB : SCR_LOGIN;
			else post_job(JOB_HEALTH);
		}
		break;
	case SCR_LOGIN:
		if (down & (KEY_A | KEY_X)) {
			if (keyboard("Username", g_user_in, sizeof g_user_in, false) && keyboard("Password", g_pass_in, sizeof g_pass_in, true))
				post_job((down & KEY_X) ? JOB_REGISTER : JOB_LOGIN);
		}
		break;
	case SCR_HUB:
		if (down & KEY_Y) { g_scroll = 0; g_screen = SCR_LEADERBOARD; post_job(JOB_SCORES); }
		else if (down & KEY_X) post_job(JOB_HUB);
		else if (down & KEY_SELECT) { api_logout(&g_api); g_screen = SCR_LOGIN; snprintf(g_status, sizeof g_status, "Logged out."); }
		break;
	case SCR_LEADERBOARD:
		if (down & KEY_B) g_screen = SCR_HUB;
		if ((down & KEY_DOWN) && g_scroll + 10 < g_api.score_count) g_scroll++;
		if ((down & KEY_UP) && g_scroll > 0) g_scroll--;
		break;
	}
	return true;
}

int main(void) {
	gfxInitDefault();
	romfsInit();
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
	C2D_Prepare();
	C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	C3D_RenderTarget *bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
	g_text = C2D_TextBufNew(4096);
	C_WHITE = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
	C_DIM = C2D_Color32(0xB0, 0xBC, 0xCC, 0xFF);
	C_GREEN = C2D_Color32(0xC0, 0xFF, 0x58, 0xFF);
	C_BG_TOP = C2D_Color32(0x14, 0x1E, 0x33, 0xFF);
	C_BG_BOT = C2D_Color32(0x0E, 0x16, 0x26, 0xFF);
	C_PANEL = C2D_Color32(0x22, 0x30, 0x4C, 0xFF);

	mkdir("sdmc:/3ds", 0777);
	mkdir(DATA_DIR, 0777);
	api_init(&g_api, API_DEFAULT_URL, TOKEN_FILE);
	if (net_init() != 0) snprintf(g_status, sizeof g_status, "Network init failed - is Wi-Fi on?");

	LightEvent_Init(&g_job_event, RESET_ONESHOT);
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	g_worker = threadCreate(worker_main, NULL, 32 * 1024, prio - 1, -2, false);
	post_job(JOB_HEALTH);

	while (aptMainLoop()) {
		hidScanInput();
		if (!handle_input(hidKeysDown())) break;
		C2D_TextBufClear(g_text);
		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		C2D_TargetClear(top, C_BG_TOP);
		C2D_SceneBegin(top);
		draw_top();
		C2D_TargetClear(bottom, C_BG_BOT);
		C2D_SceneBegin(bottom);
		draw_bottom();
		C3D_FrameEnd(0);
	}

	while (g_busy) svcSleepThread(10 * 1000 * 1000);
	g_job = JOB_QUIT;
	LightEvent_Signal(&g_job_event);
	threadJoin(g_worker, U64_MAX);
	threadFree(g_worker);
	net_exit();
	C2D_TextBufDelete(g_text);
	C2D_Fini();
	C3D_Fini();
	romfsExit();
	gfxExit();
	return 0;
}
