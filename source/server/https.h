#ifndef __HTTPS_H__
#define __HTTPS_H__

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
#include "config.h"

typedef struct ssl_st HTTPSConn;

HTTPSConn *https_connect(int sock, const char *host);
ssize_t https_read(HTTPSConn *conn, char *dst, size_t len);
ssize_t https_write(HTTPSConn *conn, const char *src, size_t len);
void https_close(HTTPSConn *conn);

#ifdef ENABLE_HTTPS
bool https_server_init(void);
HTTPSConn *https_accept(int sock);
void *https_serve(void *arg);
#endif

#endif
