#ifndef MINIWEB_MIME_H
#define MINIWEB_MIME_H

#include "portable.h"

/* Map a file path (or just an extension) to its Content-Type.
 * Unknown extensions fall back to application/octet-stream. */
const char *mime_from_path(const char *path);

#endif /* MINIWEB_MIME_H */
