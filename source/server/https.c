#include "https.h"
#include "httpd.h"
#include "logger.h"

#include <arpa/inet.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>
#include <openssl/ssl.h>
#include <openssl/err.h>

#ifndef HTTPS_VERIFY_PEER
#define HTTPS_VERIFY_PEER 1
#endif

static SSL_CTX *https_client_ctx(void)
{
    static SSL_CTX *ctx = NULL;
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

    pthread_mutex_lock(&lock);
    if (!ctx)
    {
        ctx = SSL_CTX_new(TLS_client_method());
        if (ctx)
        {
            SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
            if (HTTPS_VERIFY_PEER)
            {
                SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
                SSL_CTX_set_default_verify_paths(ctx);
            }
            else
            {
                SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, NULL);
            }
        }
    }
    pthread_mutex_unlock(&lock);
    return ctx;
}

HTTPSConn *https_connect(int sock, const char *host)
{
    SSL_CTX *ctx = https_client_ctx();
    if (!ctx)
        return NULL;

    SSL *ssl = SSL_new(ctx);
    if (!ssl)
        return NULL;

    struct in_addr addr4;
    struct in6_addr addr6;
    bool is_ip = inet_pton(AF_INET, host, &addr4) == 1 || inet_pton(AF_INET6, host, &addr6) == 1;
    if (!is_ip)
        SSL_set_tlsext_host_name(ssl, host);
    if (HTTPS_VERIFY_PEER)
    {
        if (is_ip)
            X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl), host);
        else
            SSL_set1_host(ssl, host);
    }

    SSL_set_fd(ssl, sock);
    if (SSL_connect(ssl) != 1)
    {
        unsigned long err = ERR_get_error();
        long verify = SSL_get_verify_result(ssl);
        logger("HTTPS", LOG_LEVEL_ERROR, "TLS handshake failed for host %s: %s", host,
               verify != X509_V_OK ? X509_verify_cert_error_string(verify) : (err ? ERR_reason_error_string(err) : "connection error"));
        ERR_clear_error();
        SSL_free(ssl);
        return NULL;
    }
    return ssl;
}

ssize_t https_read(HTTPSConn *conn, char *dst, size_t len)
{
    if (!conn || len == 0)
        return 0;
    return SSL_read(conn, dst, (int)len);
}

ssize_t https_write(HTTPSConn *conn, const char *src, size_t len)
{
    if (!conn || len == 0)
        return 0;
    return SSL_write(conn, src, (int)len);
}

void https_close(HTTPSConn *conn)
{
    if (!conn)
        return;
    SSL_shutdown(conn);
    SSL_free(conn);
}

#ifdef ENABLE_HTTPS
static SSL_CTX *server_ctx = NULL;

bool https_server_init(void)
{
    server_ctx = SSL_CTX_new(TLS_server_method());
    if (!server_ctx)
    {
        logger("HTTPS", LOG_LEVEL_ERROR, "failed to create TLS context");
        return false;
    }
    SSL_CTX_set_min_proto_version(server_ctx, TLS1_2_VERSION);

    if (SSL_CTX_use_certificate_chain_file(server_ctx, HTTPS_CERT_FILE) != 1)
    {
        logger("HTTPS", LOG_LEVEL_ERROR, "failed to load certificate %s", HTTPS_CERT_FILE);
    }
    else if (SSL_CTX_use_PrivateKey_file(server_ctx, HTTPS_KEY_FILE, SSL_FILETYPE_PEM) != 1)
    {
        logger("HTTPS", LOG_LEVEL_ERROR, "failed to load private key %s", HTTPS_KEY_FILE);
    }
    else if (SSL_CTX_check_private_key(server_ctx) != 1)
    {
        logger("HTTPS", LOG_LEVEL_ERROR, "private key %s does not match certificate %s", HTTPS_KEY_FILE, HTTPS_CERT_FILE);
    }
    else
    {
        return true;
    }

    ERR_clear_error();
    SSL_CTX_free(server_ctx);
    server_ctx = NULL;
    return false;
}

HTTPSConn *https_accept(int sock)
{
    if (!server_ctx)
        return NULL;

    SSL *ssl = SSL_new(server_ctx);
    if (!ssl)
        return NULL;

    SSL_set_fd(ssl, sock);
    if (SSL_accept(ssl) != 1)
    {
        unsigned long err = ERR_get_error();
        logger("HTTPS", LOG_LEVEL_ERROR, "TLS handshake failed: %s", err ? ERR_reason_error_string(err) : "connection error");
        ERR_clear_error();
        SSL_free(ssl);
        return NULL;
    }
    return ssl;
}

void *https_serve(void *arg)
{
    const char *port = arg ? (const char *)arg : HTTPS_PORT;
    int listen_fd = http_open_listener(port);
    logger("HTTPS", LOG_LEVEL_INFO, "Server started %shttps://127.0.0.1:%s%s", "\033[92m", port, "\033[0m");
    http_accept_loop(listen_fd, true);
    return NULL;
}
#endif
