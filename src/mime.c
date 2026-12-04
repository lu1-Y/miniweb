#include "mime.h"
#include <string.h>

typedef struct {
    const char *ext;
    const char *type;
} MimeEntry;

static const MimeEntry table[] = {
    /* text */
    { "html", "text/html; charset=utf-8" },
    { "htm",  "text/html; charset=utf-8" },
    { "css",  "text/css; charset=utf-8" },
    { "js",   "application/javascript; charset=utf-8" },
    { "mjs",  "application/javascript; charset=utf-8" },
    { "txt",  "text/plain; charset=utf-8" },
    { "md",   "text/markdown; charset=utf-8" },
    { "csv",  "text/csv; charset=utf-8" },
    { "xml",  "application/xml; charset=utf-8" },
    { "json", "application/json; charset=utf-8" },
    /* images */
    { "png",  "image/png" },
    { "jpg",  "image/jpeg" },
    { "jpeg", "image/jpeg" },
    { "gif",  "image/gif" },
    { "webp", "image/webp" },
    { "svg",  "image/svg+xml" },
    { "ico",  "image/x-icon" },
    { "bmp",  "image/bmp" },
    /* media */
    { "mp3",  "audio/mpeg" },
    { "wav",  "audio/wav" },
    { "ogg",  "audio/ogg" },
    { "mp4",  "video/mp4" },
    { "webm", "video/webm" },
    { "mov",  "video/quicktime" },
    /* documents / archives */
    { "pdf",  "application/pdf" },
    { "zip",  "application/zip" },
    { "gz",   "application/gzip" },
    { "tar",  "application/x-tar" },
    { "woff", "font/woff" },
    { "woff2","font/woff2" },
    { "ttf",  "font/ttf" },
    { "otf",  "font/otf" },
};

const char *mime_from_path(const char *path)
{
    const char *dot;
    size_t i;

    if (!path) return "application/octet-stream";
    dot = strrchr(path, '.');
    if (!dot || !dot[1]) return "application/octet-stream";
    ++dot;

    for (i = 0; i < sizeof(table) / sizeof(table[0]); ++i) {
        if (strcasecmp(dot, table[i].ext) == 0) return table[i].type;
    }
    return "application/octet-stream";
}
