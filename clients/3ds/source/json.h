// Tiny JSON reader for the online API responses: tokenizes once, then walks tokens.
// No allocation - the caller supplies the token array. Strings stay in the source buffer.
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef enum { J_NONE, J_OBJECT, J_ARRAY, J_STRING, J_PRIMITIVE } jtype;

typedef struct {
	jtype type;
	int start, end;  // byte range in the source (strings: without quotes)
	int size;        // objects: key count, arrays: element count
	int next;        // index of the token after this one and all its children
} jtok;

typedef struct {
	const char *src;
	jtok *tok;
	int count;
} jdoc;

// Returns false on malformed input or when max_tokens is too small.
bool json_parse(jdoc *doc, const char *src, size_t len, jtok *tokens, int max_tokens);

// Value token of `key` inside object token `obj`, or -1.
int json_get(const jdoc *doc, int obj, const char *key);

// i-th element token of array token `arr`, or -1.
int json_at(const jdoc *doc, int arr, int i);

// Copies a string (unescaping \" \\ \/ \n \t and \uXXXX as UTF-8) into out; "" if not a string.
void json_str(const jdoc *doc, int t, char *out, size_t out_size);

long long json_int(const jdoc *doc, int t, long long fallback);

bool json_bool(const jdoc *doc, int t, bool fallback);

// Shortcuts: look up key in obj, then read it.
void json_get_str(const jdoc *doc, int obj, const char *key, char *out, size_t out_size);
long long json_get_int(const jdoc *doc, int obj, const char *key, long long fallback);
bool json_get_bool(const jdoc *doc, int obj, const char *key, bool fallback);

// Writes s as a JSON string literal (with quotes) into out. Returns false if it doesn't fit.
bool json_escape(const char *s, char *out, size_t out_size);
