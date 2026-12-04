#ifndef MINIWEB_HTTP_H
#define MINIWEB_HTTP_H

#include "portable.h"

#define HTTP_MAX_REQUEST    16384
#define HTTP_MAX_URI        4096
#define HTTP_MAX_LINE       3072
#define HTTP_MAX_HEADERS    32
#define HTTP_MAX_NAME       64
#define HTTP_MAX_VALUE      512

typedef struct {
    char name[HTTP_MAX_NAME];
    char value[HTTP_MAX_VALUE];
} HttpHeader;

typedef struct {
    char method[16];
    char uri[HTTP_MAX_URI];             /* decoded path, no query string */
    char version[16];
    char request_line[HTTP_MAX_LINE + 1]; /* untouched, for the access log */
    HttpHeader headers[HTTP_MAX_HEADERS];
    int header_count;
} HttpRequest;

typedef enum {
    HTTP_PARSE_OK = 0,
    HTTP_PARSE_INCOMPLETE,   /* header terminator not seen yet */
    HTTP_PARSE_BAD_REQUEST,
    HTTP_PARSE_TOO_LARGE
} HttpParseResult;

HttpParseResult http_parse(const char *buf, size_t len, HttpRequest *req);

/* Look up a header by name, case-insensitively. Returns NULL if absent. */
const char *http_get_header(const HttpRequest *req, const char *name);

/* Human-readable status text for the codes this server emits. */
const char *http_status_text(int status);

#endif /* MINIWEB_HTTP_H */
