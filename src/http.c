#include "http.h"

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Percent-decode `src` into `dst`.  Returns 0 on success, -1 on malformed
 * escapes or embedded NUL bytes (both are treated as Bad Request). */
static int url_decode(const char *src, char *dst, size_t dstsz)
{
    size_t i = 0, j = 0;

    while (src[i]) {
        unsigned char c = (unsigned char)src[i];
        if (c == '%') {
            int hi = hex_value(src[i + 1]);
            int lo = hex_value(src[i + 2]);
            if (hi < 0 || lo < 0) return -1;
            c = (unsigned char)((hi << 4) | lo);
            if (c == '\0') return -1;      /* %00 must never reach the FS */
            i += 3;
        } else {
            if (c == '\0') return -1;
            ++i;
        }
        if (j + 1 >= dstsz) return -1;
        dst[j++] = (char)c;
    }
    dst[j] = '\0';
    return 0;
}

/* Split a request line into at most 3 whitespace-delimited tokens.
 * Returns the number of tokens found. */
static int tokenize(char *line, char *tok[], int max)
{
    int n = 0;
    char *p = line;

    while (*p && n < max) {
        while (*p && isspace((unsigned char)*p)) ++p;
        if (!*p) break;
        tok[n++] = p;
        while (*p && !isspace((unsigned char)*p)) ++p;
        if (*p) *p++ = '\0';
    }
    return n;
}

static void trim_header_value(char *s)
{
    while (*s && isspace((unsigned char)*s)) ++s;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) --end;
    *end = '\0';
}

/* Find the end of the header block.  HTTP/1.1 uses CRLFCRLF; we also accept
 * LFLF because many hand-written clients (and `nc`) send that. */
static const char *find_header_end(const char *buf, size_t len, size_t *total)
{
    size_t i;

    for (i = 0; i + 3 < len; ++i) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' &&
            buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            *total = i + 4;
            return buf + i;
        }
    }
    for (i = 0; i + 1 < len; ++i) {
        if (buf[i] == '\n' && buf[i + 1] == '\n') {
            *total = i + 2;
            return buf + i;
        }
    }
    return NULL;
}

HttpParseResult http_parse(const char *buf, size_t len, HttpRequest *req)
{
    char line[HTTP_MAX_LINE + 1];
    char raw_uri[HTTP_MAX_URI];
    char *tok[3];
    const char *headers_end;
    const char *p, *line_end;
    size_t header_total = 0;
    size_t line_len;
    int ntok;

    if (!buf || !req) return HTTP_PARSE_BAD_REQUEST;
    memset(req, 0, sizeof(*req));

    headers_end = find_header_end(buf, len, &header_total);
    if (!headers_end) return HTTP_PARSE_INCOMPLETE;

    /* ---- request line ---- */
    line_end = memchr(buf, '\n', (size_t)(headers_end - buf));
    if (!line_end) line_end = headers_end;
    line_len = (size_t)(line_end - buf);
    if (line_len > HTTP_MAX_LINE) return HTTP_PARSE_TOO_LARGE;
    memcpy(line, buf, line_len);
    line[line_len] = '\0';
    while (line_len > 0 && (line[line_len - 1] == '\r' ||
                            line[line_len - 1] == '\n')) {
        line[--line_len] = '\0';
    }
    snprintf(req->request_line, sizeof(req->request_line), "%s", line);

    ntok = tokenize(line, tok, 3);
    if (ntok != 3) return HTTP_PARSE_BAD_REQUEST;
    if (strlen(tok[0]) >= sizeof(req->method)) return HTTP_PARSE_BAD_REQUEST;
    if (strlen(tok[2]) >= sizeof(req->version)) return HTTP_PARSE_BAD_REQUEST;
    snprintf(req->method, sizeof(req->method), "%s", tok[0]);
    snprintf(req->version, sizeof(req->version), "%s", tok[2]);

    /* We accept HTTP/1.0 and HTTP/1.1, nothing else. */
    if (strncmp(req->version, "HTTP/1.", 7) != 0) return HTTP_PARSE_BAD_REQUEST;

    /* ---- request target ---- */
    if (tok[1][0] != '/') return HTTP_PARSE_BAD_REQUEST;  /* no absolute-form */
    {
        const char *q = strchr(tok[1], '?');
        size_t path_len = q ? (size_t)(q - tok[1]) : strlen(tok[1]);
        if (path_len == 0 || path_len >= sizeof(raw_uri)) return HTTP_PARSE_TOO_LARGE;
        memcpy(raw_uri, tok[1], path_len);
        raw_uri[path_len] = '\0';
    }
    if (url_decode(raw_uri, req->uri, sizeof(req->uri)) != 0) {
        return HTTP_PARSE_BAD_REQUEST;
    }
    /* Windows treats backslash as a separator; reject it uniformly so the
     * traversal check cannot be bypassed on either platform. */
    if (strchr(req->uri, '\\')) return HTTP_PARSE_BAD_REQUEST;
    if (req->uri[0] != '/') return HTTP_PARSE_BAD_REQUEST;

    /* ---- headers ---- */
    p = line_end;
    while (p < headers_end) {
        char hbuf[HTTP_MAX_NAME + HTTP_MAX_VALUE + 4];
        const char *eol;
        char *colon;
        size_t n;

        while (p < headers_end && (*p == '\r' || *p == '\n')) ++p;
        if (p >= headers_end) break;
        eol = memchr(p, '\n', (size_t)(headers_end - p));
        if (!eol) eol = headers_end;
        n = (size_t)(eol - p);
        if (n > 0 && p[n - 1] == '\r') --n;
        if (n == 0) break;
        if (n >= sizeof(hbuf)) return HTTP_PARSE_TOO_LARGE;
        memcpy(hbuf, p, n);
        hbuf[n] = '\0';

        colon = strchr(hbuf, ':');
        if (!colon) return HTTP_PARSE_BAD_REQUEST;
        *colon = '\0';

        if (req->header_count >= HTTP_MAX_HEADERS)
            return HTTP_PARSE_TOO_LARGE;
        {
            HttpHeader *h = &req->headers[req->header_count++];
            size_t name_len = strlen(hbuf);
            size_t value_len;
            if (name_len == 0 || name_len >= sizeof(h->name))
                return HTTP_PARSE_BAD_REQUEST;
            memcpy(h->name, hbuf, name_len);
            h->name[name_len] = '\0';

            trim_header_value(colon + 1);
            value_len = strlen(colon + 1);
            if (value_len >= sizeof(h->value)) value_len = sizeof(h->value) - 1;
            memcpy(h->value, colon + 1, value_len);
            h->value[value_len] = '\0';
        }
        p = eol + 1;
    }

    return HTTP_PARSE_OK;
}

const char *http_get_header(const HttpRequest *req, const char *name)
{
    int i;
    if (!req || !name) return NULL;
    for (i = 0; i < req->header_count; ++i) {
        if (strcasecmp(req->headers[i].name, name) == 0)
            return req->headers[i].value;
    }
    return NULL;
}

const char *http_status_text(int status)
{
    switch (status) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 500: return "Internal Server Error";
        case 501: return "Not Implemented";
        default:  return "Unknown";
    }
}
