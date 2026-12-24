#include "tls_client.h"
#include "libmight.h"
#include "socket.h"

#define BR_SSL_CLOSED  0x0001u
#define BR_SSL_SENDREC 0x0002u
#define BR_SSL_RECVREC 0x0004u
#define BR_SSL_SENDAPP 0x0008u
#define BR_SSL_RECVAPP 0x0010u

typedef struct {
    uint32_t key_type;
    union {
        struct {
            unsigned char *n;
            size_t nlen;
            unsigned char *e;
            size_t elen;
        } rsa;
        struct {
            int curve;
            unsigned char *q;
            size_t qlen;
        } ec;
    } key;
} br_x509_pkey;

typedef struct br_x509_class_ br_x509_class;
struct br_x509_class_ {
    size_t context_size;
    void (*start_chain)(const br_x509_class **ctx, const char *server_name);
    void (*start_cert)(const br_x509_class **ctx, uint32_t length);
    void (*append)(const br_x509_class **ctx, const unsigned char *buf, size_t len);
    void (*end_cert)(const br_x509_class **ctx);
    unsigned (*end_chain)(const br_x509_class **ctx);
    const br_x509_pkey *(*get_pkey)(const br_x509_class *const *ctx, unsigned *usages);
};

extern void br_ssl_client_init_full(void *cc, void *xc, const void *trust_anchors, size_t trust_anchors_num);
extern void br_ssl_engine_set_buffer(void *cc, void *iobuf, size_t iobuf_len, int bidi);
extern int br_ssl_client_reset(void *cc, const char *server_name, int resume_session);
extern unsigned br_ssl_engine_current_state(const void *cc);
extern unsigned char *br_ssl_engine_sendrec_buf(const void *cc, size_t *len);
extern void br_ssl_engine_sendrec_ack(void *cc, size_t len);
extern unsigned char *br_ssl_engine_recvrec_buf(const void *cc, size_t *len);
extern void br_ssl_engine_recvrec_ack(void *cc, size_t len);
extern unsigned char *br_ssl_engine_sendapp_buf(const void *cc, size_t *len);
extern void br_ssl_engine_sendapp_ack(void *cc, size_t len);
extern unsigned char *br_ssl_engine_recvapp_buf(const void *cc, size_t *len);
extern void br_ssl_engine_recvapp_ack(void *cc, size_t len);
extern void br_ssl_engine_flush(void *cc, int force);
extern void br_ssl_engine_close(void *cc);
extern void br_ssl_engine_inject_entropy(void *cc, const void *data, size_t len);
extern void br_x509_decoder_init(void *ctx, void (*append_dn)(void *ctx, const void *buf, size_t len), void *append_dn_ctx);
extern void br_x509_decoder_push(void *ctx, const void *data, size_t len);

void *memcpy(void *dst, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
    return dst;
}

void *memset(void *dst, int c, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    for (size_t i = 0; i < n; i++) d[i] = (unsigned char)c;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    if (d < s) {
        for (size_t i = 0; i < n; i++) d[i] = s[i];
    } else if (d > s) {
        for (size_t i = n; i > 0; i--) d[i - 1] = s[i - 1];
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const unsigned char *pa = (const unsigned char *)a;
    const unsigned char *pb = (const unsigned char *)b;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i]) return (int)pa[i] - (int)pb[i];
    }
    return 0;
}

size_t strlen(const char *s) {
    size_t len = 0;
    while (s[len]) len++;
    return len;
}

static int nv_cert_index = 0;
static uint64_t nv_dec_buf[256]; /* >= sizeof(br_x509_decoder_context) (0x490 bytes) */

static void nv_start_chain(const br_x509_class **ctx, const char *server_name) {
    (void)ctx;
    (void)server_name;
    nv_cert_index = 0;
}

static void nv_start_cert(const br_x509_class **ctx, uint32_t length) {
    (void)ctx;
    (void)length;
    if (nv_cert_index == 0) {
        br_x509_decoder_init(nv_dec_buf, 0, 0);
    }
}

static void nv_append(const br_x509_class **ctx, const unsigned char *buf, size_t len) {
    (void)ctx;
    if (nv_cert_index == 0) {
        br_x509_decoder_push(nv_dec_buf, buf, len);
    }
}

static void nv_end_cert(const br_x509_class **ctx) {
    (void)ctx;
    nv_cert_index++;
}

static unsigned nv_end_chain(const br_x509_class **ctx) {
    (void)ctx;
    const br_x509_pkey *pk = (const br_x509_pkey *)nv_dec_buf;
    return pk->key_type != 0 ? 0 : 35; /* 35 = BR_ERR_X509_EMPTY_CHAIN */
}

static const br_x509_pkey *nv_get_pkey(const br_x509_class *const *ctx, unsigned *usages) {
    (void)ctx;
    const br_x509_pkey *pk = (const br_x509_pkey *)nv_dec_buf;
    if (usages) *usages = 0x30; /* BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN */
    return pk->key_type != 0 ? pk : 0;
}

static const br_x509_class no_verify_vtable = {
    0,
    nv_start_chain,
    nv_start_cert,
    nv_append,
    nv_end_cert,
    nv_end_chain,
    nv_get_pkey
};

static uint64_t sc_buf[1024];
static uint64_t xc_buf[1024];
static unsigned char iobuf[33280];
static int tls_fd = -1;
static int verification_warning_printed;

static void print_hex32(uint32_t value) {
    static const char digits[] = "0123456789ABCDEF";
    might_print("0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        might_print_char(digits[(value >> shift) & 0x0F]);
    }
}

static void log_handshake_error(const char *reason, int transport_error) {
    int engine_error = ((const int *)sc_buf)[0];
    might_print("[TLS] ");
    might_print(reason);
    might_print(": BearSSL error=");
    might_print_int(engine_error);
    might_print(" (");
    print_hex32((uint32_t)engine_error);
    might_print("), state=");
    print_hex32(br_ssl_engine_current_state(sc_buf));
    might_print(", socket=");
    might_print_int(transport_error);
    might_print("\n");
}

static int fill_entropy(uint64_t seed[4], int fd) {
    uint32_t eax = 1;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
    __asm__ volatile("cpuid"
                     : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    (void)ebx;
    (void)edx;
    if (!(ecx & (1U << 30))) return 0;

    for (size_t i = 0; i < 4; i++) {
        int obtained = 0;
        for (int retry = 0; retry < 10; retry++) {
            unsigned char success;
            __asm__ volatile("rdrand %0; setc %1"
                             : "=&r"(seed[i]), "=qm"(success));
            if (success) {
                obtained = 1;
                break;
            }
        }
        if (!obtained) return 0;
    }

    seed[0] ^= might_get_ticks();
    seed[1] ^= (uint64_t)(uintptr_t)seed;
    seed[2] ^= (uint64_t)fd * 0x9E3779B97F4A7C15ULL;
    seed[3] ^= seed[0] ^ 0xA5A5A5A55A5A5A5AULL;
    return 1;
}

static int pump_io(void) {
    if (tls_fd < 0) return -1;
    unsigned state = br_ssl_engine_current_state(sc_buf);

    if (state & BR_SSL_SENDREC) {
        size_t len = 0;
        unsigned char *buf = br_ssl_engine_sendrec_buf(sc_buf, &len);
        if (buf && len > 0) {
            size_t chunk = len > 4096 ? 4096 : len;
            int sent = might_socket_call(SYS_SEND, (uint64_t)tls_fd, (uint64_t)buf, chunk, 0, 0);
            if (sent == MIGHT_SOCKET_WOULD_BLOCK) return MIGHT_SOCKET_WOULD_BLOCK;
            if (sent < 0) return sent;
            if (sent == 0) return -1;
            br_ssl_engine_sendrec_ack(sc_buf, (size_t)sent);
            return 1;
        }
    }

    if (state & BR_SSL_RECVREC) {
        size_t len = 0;
        unsigned char *buf = br_ssl_engine_recvrec_buf(sc_buf, &len);
        if (buf && len > 0) {
            size_t chunk = len > 4096 ? 4096 : len;
            int recvd = might_socket_call(SYS_RECV, (uint64_t)tls_fd, (uint64_t)buf, chunk, 0, 0);
            if (recvd == MIGHT_SOCKET_WOULD_BLOCK) return MIGHT_SOCKET_WOULD_BLOCK;
            if (recvd < 0) return recvd;
            if (recvd == 0) return -1;
            br_ssl_engine_recvrec_ack(sc_buf, (size_t)recvd);
            return 1;
        }
    }

    return 0;
}

int tls_client_start(int fd, const char* host) {
    if (fd < 0 || !host) return -1;
    tls_fd = fd;

    if (!verification_warning_printed) {
        might_print("[TLS] WARNING: no CA anchors; certificate verification is disabled\n");
        verification_warning_printed = 1;
    }
    br_ssl_client_init_full(sc_buf, xc_buf, 0, 0);
    xc_buf[0] = (uint64_t)(uintptr_t)&no_verify_vtable;
    br_ssl_engine_set_buffer(sc_buf, iobuf, sizeof(iobuf), 1);

    uint64_t seed[4];
    if (!fill_entropy(seed, fd)) {
        might_print("[TLS] RDRAND unavailable; refusing predictable TLS entropy\n");
        tls_fd = -1;
        return -1;
    }
    br_ssl_engine_inject_entropy(sc_buf, seed, sizeof(seed));

    if (!br_ssl_client_reset(sc_buf, host, 0)) {
        log_handshake_error("client reset failed", 0);
        tls_fd = -1;
        return -1;
    }
    return 0;
}

int tls_client_handshake(void) {
    for (int i = 0; i < 64; i++) {
        unsigned state = br_ssl_engine_current_state(sc_buf);
        if (state & (BR_SSL_SENDAPP | BR_SSL_RECVAPP)) {
            return 0;
        }
        if (state & BR_SSL_CLOSED) {
            log_handshake_error("handshake closed", 0);
            return -1;
        }
        int io = pump_io();
        if (io == MIGHT_SOCKET_WOULD_BLOCK) return MIGHT_SOCKET_WOULD_BLOCK;
        if (io < 0) {
            log_handshake_error("socket I/O failed", io);
            return -1;
        }
        if (io == 0) break;
    }
    unsigned state = br_ssl_engine_current_state(sc_buf);
    if (state & (BR_SSL_SENDAPP | BR_SSL_RECVAPP)) return 0;
    if (state & BR_SSL_CLOSED) {
        log_handshake_error("handshake closed", 0);
        return -1;
    }
    return MIGHT_SOCKET_WOULD_BLOCK;
}

int tls_client_send(const void* data, size_t length) {
    if (!data || length == 0) return 0;

    for (int i = 0; i < 16; i++) {
        unsigned state = br_ssl_engine_current_state(sc_buf);
        if (state & BR_SSL_CLOSED) return -1;
        if (state & BR_SSL_SENDAPP) {
            size_t avail = 0;
            unsigned char *buf = br_ssl_engine_sendapp_buf(sc_buf, &avail);
            if (buf && avail > 0) {
                size_t to_copy = length < avail ? length : avail;
                const unsigned char *src = (const unsigned char *)data;
                for (size_t j = 0; j < to_copy; j++) {
                    buf[j] = src[j];
                }
                br_ssl_engine_sendapp_ack(sc_buf, to_copy);
                br_ssl_engine_flush(sc_buf, 0);
                pump_io();
                return (int)to_copy;
            }
        }
        int io = pump_io();
        if (io == MIGHT_SOCKET_WOULD_BLOCK) return MIGHT_SOCKET_WOULD_BLOCK;
        if (io < 0) return -1;
        if (io == 0) break;
    }
    return MIGHT_SOCKET_WOULD_BLOCK;
}

int tls_client_recv(void* data, size_t capacity) {
    if (!data || capacity == 0) return 0;

    for (int i = 0; i < 16; i++) {
        unsigned state = br_ssl_engine_current_state(sc_buf);
        if (state & BR_SSL_RECVAPP) {
            size_t avail = 0;
            unsigned char *buf = br_ssl_engine_recvapp_buf(sc_buf, &avail);
            if (buf && avail > 0) {
                size_t to_copy = capacity < avail ? capacity : avail;
                unsigned char *dst = (unsigned char *)data;
                for (size_t j = 0; j < to_copy; j++) {
                    dst[j] = buf[j];
                }
                br_ssl_engine_recvapp_ack(sc_buf, to_copy);
                return (int)to_copy;
            }
        }
        if (state & BR_SSL_CLOSED) {
            return 0;
        }
        int io = pump_io();
        if (io == MIGHT_SOCKET_WOULD_BLOCK) return MIGHT_SOCKET_WOULD_BLOCK;
        if (io < 0) {
            return 0;
        }
        if (io == 0) break;
    }
    return MIGHT_SOCKET_WOULD_BLOCK;
}

void tls_client_close(void) {
    if (tls_fd >= 0) {
        br_ssl_engine_close(sc_buf);
        tls_fd = -1;
    }
}
