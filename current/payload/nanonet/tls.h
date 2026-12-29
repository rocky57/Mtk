/* SPDX-License-Identifier: GPL-2.0-only */
/* Small target TLS backend: Debian Bookworm mbedTLS 2.28. Host OpenSSL
 * backend is used only when validating without mbedTLS development files. */
#ifndef NANO_TLS_H
#define NANO_TLS_H
static int tls_last_err;
static unsigned tls_last_verify;
#ifdef NANO_MBEDTLS
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/net_sockets.h>
typedef struct {mbedtls_ssl_context s;mbedtls_ssl_config c;mbedtls_entropy_context e;mbedtls_ctr_drbg_context r;mbedtls_x509_crt ca;mbedtls_net_context net;} TLS;
static void tls_end(TLS*t){mbedtls_ssl_free(&t->s);mbedtls_ssl_config_free(&t->c);mbedtls_ctr_drbg_free(&t->r);mbedtls_entropy_free(&t->e);mbedtls_x509_crt_free(&t->ca);}
static int tls_start(TLS*t,int fd,const char*host,int verified){
 int rc=0;tls_last_err=0;tls_last_verify=0;
 memset(t,0,sizeof(*t));mbedtls_ssl_init(&t->s);mbedtls_ssl_config_init(&t->c);mbedtls_entropy_init(&t->e);mbedtls_ctr_drbg_init(&t->r);mbedtls_x509_crt_init(&t->ca);mbedtls_net_init(&t->net);t->net.fd=fd;
 if((rc=mbedtls_ctr_drbg_seed(&t->r,mbedtls_entropy_func,&t->e,(const unsigned char*)"pd10-nanonet",12))||(rc=mbedtls_ssl_config_defaults(&t->c,MBEDTLS_SSL_IS_CLIENT,MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT))){tls_last_err=rc;goto fail;}
 mbedtls_ssl_conf_rng(&t->c,mbedtls_ctr_drbg_random,&t->r);
 mbedtls_ssl_conf_min_version(&t->c,MBEDTLS_SSL_MAJOR_VERSION_3,MBEDTLS_SSL_MINOR_VERSION_3);
 if(verified){if((rc=mbedtls_x509_crt_parse_file(&t->ca,"/etc/ssl/certs/ca-certificates.crt"))<0){tls_last_err=rc;goto fail;}mbedtls_ssl_conf_ca_chain(&t->c,&t->ca,NULL);}
 mbedtls_ssl_conf_authmode(&t->c,verified?MBEDTLS_SSL_VERIFY_REQUIRED:MBEDTLS_SSL_VERIFY_NONE);
 if((rc=mbedtls_ssl_setup(&t->s,&t->c))||(rc=mbedtls_ssl_set_hostname(&t->s,host))){tls_last_err=rc;goto fail;}
 mbedtls_ssl_set_bio(&t->s,&t->net,mbedtls_net_send,mbedtls_net_recv,NULL);
 if((rc=mbedtls_ssl_handshake(&t->s))!=0){tls_last_err=rc;tls_last_verify=(unsigned)mbedtls_ssl_get_verify_result(&t->s);goto fail;}
 if(verified&&(tls_last_verify=(unsigned)mbedtls_ssl_get_verify_result(&t->s))!=0){tls_last_err=-1;goto fail;}
 return 0;
fail: tls_end(t);return -1;
}
static int tls_read(TLS*t,void*b,size_t n){int r=mbedtls_ssl_read(&t->s,b,n);return r==MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY?0:r;}
static int tls_write(TLS*t,const void*b,size_t n){return mbedtls_ssl_write(&t->s,b,n);}
#else
#include <openssl/ssl.h>
#include <openssl/err.h>
typedef struct {SSL_CTX*c;SSL*s;} TLS;
static void tls_end(TLS*t){SSL_free(t->s);SSL_CTX_free(t->c);}
static int tls_start(TLS*t,int fd,const char*host,int verified){tls_last_err=0;tls_last_verify=0;memset(t,0,sizeof(*t));t->c=SSL_CTX_new(TLS_client_method());if(!t->c)goto fail;SSL_CTX_set_min_proto_version(t->c,TLS1_2_VERSION);if(verified){SSL_CTX_set_verify(t->c,SSL_VERIFY_PEER,NULL);if(!SSL_CTX_set_default_verify_paths(t->c))goto fail;}t->s=SSL_new(t->c);if(!t->s||!SSL_set_fd(t->s,fd)||!SSL_set_tlsext_host_name(t->s,host)||(verified&&!SSL_set1_host(t->s,host))||SSL_connect(t->s)!=1){tls_last_err=(int)ERR_get_error();if(t->s)tls_last_verify=(unsigned)SSL_get_verify_result(t->s);goto fail;}return 0;fail:tls_end(t);return -1;}
static int tls_read(TLS*t,void*b,size_t n){int r=SSL_read(t->s,b,(int)n);return r<=0&&SSL_get_error(t->s,r)==SSL_ERROR_ZERO_RETURN?0:r;}
static int tls_write(TLS*t,const void*b,size_t n){return SSL_write(t->s,b,(int)n);}
#endif
#endif
