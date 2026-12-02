#include "json.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef struct {
	const char *s;
	size_t len, pos;
	jtok *tok;
	int count, max;
} parser;

static void skip_ws(parser *p) {
	while (p->pos < p->len && (p->s[p->pos] == ' ' || p->s[p->pos] == '\t' || p->s[p->pos] == '\n' || p->s[p->pos] == '\r')) p->pos++;
}

static int new_tok(parser *p, jtype type, int start) {
	if (p->count >= p->max) return -1;
	jtok *t = &p->tok[p->count];
	t->type = type; t->start = start; t->end = start; t->size = 0; t->next = 0;
	return p->count++;
}

static bool parse_value(parser *p);

static bool parse_string(parser *p) {
	p->pos++; // opening quote
	int t = new_tok(p, J_STRING, (int)p->pos);
	if (t < 0) return false;
	while (p->pos < p->len) {
		char c = p->s[p->pos];
		if (c == '\\') { p->pos += 2; continue; }
		if (c == '"') { p->tok[t].end = (int)p->pos; p->pos++; p->tok[t].next = p->count; return true; }
		p->pos++;
	}
	return false;
}

static bool parse_primitive(parser *p) {
	int t = new_tok(p, J_PRIMITIVE, (int)p->pos);
	if (t < 0) return false;
	while (p->pos < p->len) {
		char c = p->s[p->pos];
		if (c == ',' || c == '}' || c == ']' || c == ' ' || c == '\n' || c == '\r' || c == '\t') break;
		p->pos++;
	}
	p->tok[t].end = (int)p->pos;
	p->tok[t].next = p->count;
	return p->tok[t].end > p->tok[t].start;
}

static bool parse_container(parser *p, bool object) {
	int t = new_tok(p, object ? J_OBJECT : J_ARRAY, (int)p->pos);
	if (t < 0) return false;
	p->pos++;
	skip_ws(p);
	char close = object ? '}' : ']';
	if (p->pos < p->len && p->s[p->pos] == close) { p->pos++; p->tok[t].end = (int)p->pos; p->tok[t].next = p->count; return true; }
	while (p->pos < p->len) {
		skip_ws(p);
		if (object) {
			if (p->pos >= p->len || p->s[p->pos] != '"' || !parse_string(p)) return false;
			skip_ws(p);
			if (p->pos >= p->len || p->s[p->pos] != ':') return false;
			p->pos++;
		}
		if (!parse_value(p)) return false;
		p->tok[t].size++;
		skip_ws(p);
		if (p->pos >= p->len) return false;
		if (p->s[p->pos] == ',') { p->pos++; continue; }
		if (p->s[p->pos] == close) { p->pos++; p->tok[t].end = (int)p->pos; p->tok[t].next = p->count; return true; }
		return false;
	}
	return false;
}

static bool parse_value(parser *p) {
	skip_ws(p);
	if (p->pos >= p->len) return false;
	char c = p->s[p->pos];
	if (c == '{') return parse_container(p, true);
	if (c == '[') return parse_container(p, false);
	if (c == '"') return parse_string(p);
	return parse_primitive(p);
}

bool json_parse(jdoc *doc, const char *src, size_t len, jtok *tokens, int max_tokens) {
	parser p = { src, len, 0, tokens, 0, max_tokens };
	doc->src = src; doc->tok = tokens; doc->count = 0;
	if (!parse_value(&p)) return false;
	doc->count = p.count;
	return true;
}

static bool key_is(const jdoc *doc, int t, const char *key) {
	size_t n = strlen(key);
	const jtok *k = &doc->tok[t];
	return k->type == J_STRING && (size_t)(k->end - k->start) == n && memcmp(doc->src + k->start, key, n) == 0;
}

int json_get(const jdoc *doc, int obj, const char *key) {
	if (obj < 0 || obj >= doc->count || doc->tok[obj].type != J_OBJECT) return -1;
	int t = obj + 1;
	for (int i = 0; i < doc->tok[obj].size; i++) {
		int v = t + 1;
		if (key_is(doc, t, key)) return v;
		t = doc->tok[v].next;
	}
	return -1;
}

int json_at(const jdoc *doc, int arr, int i) {
	if (arr < 0 || arr >= doc->count || doc->tok[arr].type != J_ARRAY || i < 0 || i >= doc->tok[arr].size) return -1;
	int t = arr + 1;
	while (i-- > 0) t = doc->tok[t].next;
	return t;
}

static int put_utf8(char *out, size_t room, unsigned cp) {
	if (cp < 0x80) { if (room < 1) return 0; out[0] = (char)cp; return 1; }
	if (cp < 0x800) { if (room < 2) return 0; out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
	if (room < 3) return 0;
	out[0] = (char)(0xE0 | (cp >> 12)); out[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[2] = (char)(0x80 | (cp & 0x3F));
	return 3;
}

void json_str(const jdoc *doc, int t, char *out, size_t out_size) {
	if (out_size == 0) return;
	out[0] = 0;
	if (t < 0 || t >= doc->count) return;
	const jtok *k = &doc->tok[t];
	if (k->type != J_STRING && k->type != J_PRIMITIVE) return;
	size_t o = 0;
	for (int i = k->start; i < k->end && o + 1 < out_size; i++) {
		char c = doc->src[i];
		if (c == '\\' && i + 1 < k->end) {
			char e = doc->src[++i];
			if (e == 'n') c = '\n'; else if (e == 't') c = '\t'; else if (e == 'r') c = '\r';
			else if (e == 'u' && i + 4 < k->end) {
				char hex[5] = { doc->src[i + 1], doc->src[i + 2], doc->src[i + 3], doc->src[i + 4], 0 };
				i += 4;
				o += put_utf8(out + o, out_size - 1 - o, (unsigned)strtoul(hex, NULL, 16));
				continue;
			} else c = e;
		}
		out[o++] = c;
	}
	out[o] = 0;
}

long long json_int(const jdoc *doc, int t, long long fallback) {
	if (t < 0 || t >= doc->count || doc->tok[t].type != J_PRIMITIVE) return fallback;
	char buf[32];
	json_str(doc, t, buf, sizeof buf);
	char *end;
	long long v = strtoll(buf, &end, 10);
	return end == buf ? fallback : v;
}

bool json_bool(const jdoc *doc, int t, bool fallback) {
	if (t < 0 || t >= doc->count || doc->tok[t].type != J_PRIMITIVE) return fallback;
	char c = doc->src[doc->tok[t].start];
	if (c == 't') return true;
	if (c == 'f' || c == 'n') return false;
	return json_int(doc, t, fallback) != 0;
}

void json_get_str(const jdoc *doc, int obj, const char *key, char *out, size_t out_size) { json_str(doc, json_get(doc, obj, key), out, out_size); }
long long json_get_int(const jdoc *doc, int obj, const char *key, long long fallback) { return json_int(doc, json_get(doc, obj, key), fallback); }
bool json_get_bool(const jdoc *doc, int obj, const char *key, bool fallback) { return json_bool(doc, json_get(doc, obj, key), fallback); }

bool json_escape(const char *s, char *out, size_t out_size) {
	size_t o = 0;
	if (out_size < 3) return false;
	out[o++] = '"';
	for (; *s; s++) {
		unsigned char c = (unsigned char)*s;
		const char *rep = NULL; char hex[7];
		if (c == '"') rep = "\\\""; else if (c == '\\') rep = "\\\\"; else if (c == '\n') rep = "\\n"; else if (c == '\t') rep = "\\t";
		else if (c < 0x20) { snprintf(hex, sizeof hex, "\\u%04x", c); rep = hex; }
		if (rep) { size_t n = strlen(rep); if (o + n + 2 > out_size) return false; memcpy(out + o, rep, n); o += n; }
		else { if (o + 3 > out_size) return false; out[o++] = (char)c; }
	}
	out[o++] = '"';
	out[o] = 0;
	return true;
}
