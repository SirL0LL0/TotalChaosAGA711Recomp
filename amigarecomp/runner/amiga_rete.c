/* amiga_rete.c - il gioco in rete, come Remote Play: chi ospita esegue il
 * gioco (una sola simulazione: il runner non e' deterministico fra macchine
 * diverse) e manda a chi si collega il video e l'audio; chi ha il controllo
 * manda mouse e tastiera.
 *
 * TCP (LAN o IP diretto: via internet chi ospita apre la porta, o una VPN).
 * Messaggi: tipo (1 byte), lunghezza (4 byte, little endian), contenuto.
 *   CIAO      client -> ospite: versione, nome, mago chiesto (0 = uno libero)
 *   BENVENUTO ospite -> client: versione, posto, mago
 *   VIDEO     ospite -> client: larghezza, altezza, chiave, poi i pixel ARGB
 *             in XOR con l'ultimo quadro che quel client ha ricevuto (con
 *             chiave, col nero), compressi con lz_comprimi
 *   AUDIO     ospite -> client: IMA ADPCM stereo a 24 kHz
 *   STATO     ospite -> client: posto al comando, i nomi dei posti, i loro maghi
 *   MOUSE     client -> ospite: x, y nel video, tasti
 *   TASTO     client -> ospite: codice raw Amiga, rilasciato
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define SOCK_NO INVALID_SOCKET
#define chiudi_sock closesocket
static int sock_bloccherebbe(void) { int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_NO (-1)
#define chiudi_sock close
static int sock_bloccherebbe(void) { return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINPROGRESS; }
#endif
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "amiga_rete.h"
#include "amiga_video_gl.h"
#include "amiga_impostazioni.h"

#define VERSIONE 1
enum { M_CIAO = 1, M_BENVENUTO, M_VIDEO, M_AUDIO, M_STATO, M_MOUSE, M_TASTO };

void os_intuition_tasto(int codice_raw, int rilasciato);   /* amiga_intuition.c */
int  amiga_codice_tasto(int sdl_tasto);                     /* amiga_glue.c */

/* ------------------------------------------------------------ socket */

static int rete_init(void) {
#ifdef _WIN32
    static int fatto;
    if (!fatto) { WSADATA w; if (WSAStartup(MAKEWORD(2, 2), &w)) return 0; fatto = 1; }
#endif
    return 1;
}
static void non_bloccante(sock_t s) {
#ifdef _WIN32
    u_long si = 1;
    ioctlsocket(s, FIONBIO, &si);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
    int uno = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&uno, sizeof uno);
}

/* un buffer che cresce */
typedef struct { uint8_t *d; size_t n, cap; } buf_t;
static void buf_spazio(buf_t *b, size_t piu) {
    if (b->n + piu <= b->cap) return;
    size_t cap = b->cap ? b->cap : 4096;
    while (cap < b->n + piu) cap *= 2;
    b->d = realloc(b->d, cap);
    b->cap = cap;
}
static void buf_metti(buf_t *b, const void *p, size_t n) { buf_spazio(b, n); memcpy(b->d + b->n, p, n); b->n += n; }
static void buf_togli(buf_t *b, size_t n) { memmove(b->d, b->d + n, b->n - n); b->n -= n; }
static void buf_varint(buf_t *b, uint32_t v) {
    uint8_t t[5]; int k = 0;
    do { t[k] = (uint8_t)(v & 0x7F); v >>= 7; if (v) t[k] |= 0x80; k++; } while (v);
    buf_metti(b, t, (size_t)k);
}

/* LZ semplice (senza librerie): varint letterali, i letterali, varint
 * lunghezza della copia (0 = nessuna), varint distanza. Le zone uguali al
 * quadro prima sono zeri in fila (una copia a distanza 1), le piastrelle del
 * tabellone si ripetono: un quadro intero del tabellone pesa poche decine di KB */
#define LZ_MIN 4
#define LZ_HASH 16
static void lz_comprimi(buf_t *b, const uint8_t *d, size_t n) {
    static int32_t *tab;
    if (!tab) tab = malloc(sizeof(int32_t) << LZ_HASH);
    for (size_t i = 0; i < (size_t)1 << LZ_HASH; i++) tab[i] = -1;
    size_t i = 0, lit = 0;
    while (i + LZ_MIN <= n) {
        uint32_t v; memcpy(&v, d + i, 4);
        uint32_t h = (v * 2654435761u) >> (32 - LZ_HASH);
        int32_t j = tab[h];
        tab[h] = (int32_t)i;
        size_t l = 0;
        if (j >= 0 && i - (size_t)j <= (1u << 22) && !memcmp(d + j, d + i, LZ_MIN)) {
            l = LZ_MIN;
            while (i + l < n && d[(size_t)j + l] == d[i + l]) l++;
        }
        if (!l) { i++; continue; }
        buf_varint(b, (uint32_t)(i - lit)); buf_metti(b, d + lit, i - lit);
        buf_varint(b, (uint32_t)l); buf_varint(b, (uint32_t)(i - (size_t)j));
        for (size_t k = 1; k < l && i + k + LZ_MIN <= n && k < 64; k++) {   /* qualche posto in tabella */
            uint32_t w; memcpy(&w, d + i + k, 4);
            tab[(w * 2654435761u) >> (32 - LZ_HASH)] = (int32_t)(i + k);
        }
        i += l; lit = i;
    }
    buf_varint(b, (uint32_t)(n - lit)); buf_metti(b, d + lit, n - lit);
    buf_varint(b, 0);
}
static int lz_varint(const uint8_t **q, const uint8_t *fine, uint32_t *v) {
    uint32_t x = 0; int sh = 0;
    while (*q < fine) { uint8_t c = *(*q)++; x |= (uint32_t)(c & 0x7F) << sh; sh += 7; if (!(c & 0x80)) { *v = x; return 1; } }
    return 0;
}
/* restituisce i byte scritti in out (al massimo cap) */
static size_t lz_espandi(const uint8_t *q, const uint8_t *fine, uint8_t *out, size_t cap) {
    size_t o = 0;
    for (;;) {
        uint32_t lit, l, dist;
        if (!lz_varint(&q, fine, &lit) || (size_t)(fine - q) < lit || o + lit > cap) return o;
        memcpy(out + o, q, lit); q += lit; o += lit;
        if (!lz_varint(&q, fine, &l) || !l) return o;
        if (!lz_varint(&q, fine, &dist) || dist > o || o + l > cap) return o;
        for (uint32_t k = 0; k < l; k++, o++) out[o] = out[o - dist];
    }
}

/* un collegamento: quello che resta da mandare e quello ricevuto a meta' */
typedef struct {
    sock_t s;
    buf_t fuori, dentro;
    char nome[32];
    int salutato;
    uint32_t *visto;                         /* l'ultimo quadro che ha ricevuto (NULL: nessuno) */
    int vw, vh;
    int mx, my, sx, dx;                      /* l'ultimo mouse ricevuto */
    int mago;                                /* il mago che comanda (1-8) */
} conn_t;

static void manda(conn_t *c, int tipo, const void *p, uint32_t n) {
    uint8_t h[5] = { (uint8_t)tipo, (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24) };
    buf_metti(&c->fuori, h, 5);
    if (n) buf_metti(&c->fuori, p, n);
}
/* 0 se il collegamento e' caduto */
static int svuota(conn_t *c) {
    while (c->fuori.n) {
        int k = (int)send(c->s, (const char *)c->fuori.d, (int)(c->fuori.n > 65536 ? 65536 : c->fuori.n), 0);
        if (k > 0) { buf_togli(&c->fuori, (size_t)k); continue; }
        return k < 0 && sock_bloccherebbe();
    }
    return 1;
}
static int ricevi(conn_t *c) {
    for (;;) {
        buf_spazio(&c->dentro, 65536);
        int k = (int)recv(c->s, (char *)c->dentro.d + c->dentro.n, 65536, 0);
        if (k > 0) { c->dentro.n += (size_t)k; continue; }
        if (k == 0) return 0;
        return sock_bloccherebbe();
    }
}
/* il prossimo messaggio intero in c->dentro: tipo, e contenuto in *p, *n */
static int messaggio(conn_t *c, const uint8_t **p, uint32_t *n) {
    if (c->dentro.n < 5) return 0;
    uint32_t l = c->dentro.d[1] | c->dentro.d[2] << 8 | c->dentro.d[3] << 16 | (uint32_t)c->dentro.d[4] << 24;
    if (l > (64u << 20)) return -1;
    if (c->dentro.n < 5 + l) return 0;
    *p = c->dentro.d + 5; *n = l;
    return c->dentro.d[0];
}

/* ------------------------------------------------------------ audio: IMA ADPCM */

static const int16_t s_passi[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767 };
static const int8_t s_indici[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };
typedef struct { int pred, indice; } adpcm_t;
static int adpcm_decodifica(adpcm_t *a, int n) {
    int passo = s_passi[a->indice], d = passo >> 3;
    if (n & 4) d += passo;
    if (n & 2) d += passo >> 1;
    if (n & 1) d += passo >> 2;
    a->pred += n & 8 ? -d : d;
    if (a->pred > 32767) a->pred = 32767;
    if (a->pred < -32768) a->pred = -32768;
    a->indice += s_indici[n];
    if (a->indice < 0) a->indice = 0;
    if (a->indice > 88) a->indice = 88;
    return a->pred;
}
static int adpcm_codifica(adpcm_t *a, int x) {
    int passo = s_passi[a->indice], d = x - a->pred, n = 0;
    if (d < 0) { n = 8; d = -d; }
    if (d >= passo) { n |= 4; d -= passo; }
    if (d >= passo >> 1) { n |= 2; d -= passo >> 1; }
    if (d >= passo >> 2) n |= 1;
    adpcm_decodifica(a, n);                  /* lo stato segue il decodificatore */
    return n;
}

/* ------------------------------------------------------------ chi ospita */

static sock_t s_ascolto = SOCK_NO;
static conn_t s_c[RETE_MAX_POSTI];           /* posto 0: chi ospita (nessun socket) */
static char s_nome_ospite[32] = "Ospite";
static int s_comando;                        /* il posto al comando */
static uint32_t *s_prima;                    /* l'ultimo quadro mandato */
static int s_pw, s_ph;
static adpcm_t s_adpcm[2];
static buf_t s_audio_fuori;
static int s_stato_cambiato = 1;
static uint64_t s_byte_video, s_quadri_rete;
int (*rete_mago_di_turno)(void);
static int s_turno_prima = -1;

/* il mago di un nuovo arrivato: quello chiesto se e' libero, altrimenti il
 * primo libero dal 2 (il mago 1 e' di chi ospita) */
static int mago_preso(int m, int posto) {
    for (int p = 1; p < RETE_MAX_POSTI; p++)
        if (p != posto && s_c[p].s != SOCK_NO && s_c[p].salutato && s_c[p].mago == m) return 1;
    return 0;
}
static int mago_libero(int chiesto, int posto) {
    if (chiesto >= 2 && chiesto <= 8 && !mago_preso(chiesto, posto)) return chiesto;
    for (int m = 2; m <= 8; m++) if (!mago_preso(m, posto)) return m;
    return 0;
}

int rete_ospita(int porta, const char *nome) {
    if (!rete_init()) return 0;
    if (porta <= 0) porta = RETE_PORTA;
    for (int p = 0; p < RETE_MAX_POSTI; p++) s_c[p].s = SOCK_NO;
    if (nome && *nome) snprintf(s_nome_ospite, sizeof s_nome_ospite, "%s", nome);
    s_ascolto = socket(AF_INET6, SOCK_STREAM, 0);
    int ipv6 = s_ascolto != SOCK_NO;
    if (ipv6) {                              /* IPv6 e IPv4 sullo stesso socket */
        int no = 0;
        setsockopt(s_ascolto, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&no, sizeof no);
    } else s_ascolto = socket(AF_INET, SOCK_STREAM, 0);
    if (s_ascolto == SOCK_NO) return 0;
    int uno = 1;
    setsockopt(s_ascolto, SOL_SOCKET, SO_REUSEADDR, (const char *)&uno, sizeof uno);
    int ok;
    if (ipv6) {
        struct sockaddr_in6 a; memset(&a, 0, sizeof a);
        a.sin6_family = AF_INET6; a.sin6_port = htons((uint16_t)porta); a.sin6_addr = in6addr_any;
        ok = bind(s_ascolto, (struct sockaddr *)&a, sizeof a) == 0;
    } else {
        struct sockaddr_in a; memset(&a, 0, sizeof a);
        a.sin_family = AF_INET; a.sin_port = htons((uint16_t)porta); a.sin_addr.s_addr = INADDR_ANY;
        ok = bind(s_ascolto, (struct sockaddr *)&a, sizeof a) == 0;
    }
    if (!ok || listen(s_ascolto, 8)) {
        fprintf(stderr, "[rete] la porta %d non si apre (gia' in uso?)\n", porta);
        chiudi_sock(s_ascolto); s_ascolto = SOCK_NO;
        return 0;
    }
    non_bloccante(s_ascolto);
    fprintf(stderr, "[rete] ospito sulla porta %d\n", porta);
    return 1;
}
int rete_ospite_attivo(void) { return s_ascolto != SOCK_NO; }
int rete_posto_al_comando(void) { return s_comando; }
const char *rete_nome_posto(int p) {
    if (p == 0) return s_nome_ospite;
    return p > 0 && p < RETE_MAX_POSTI && s_c[p].s != SOCK_NO && s_c[p].salutato ? s_c[p].nome : "";
}
void rete_dai_comando(int p) {
    if (p < 0 || p >= RETE_MAX_POSTI || !*rete_nome_posto(p) || p == s_comando) return;
    s_comando = p;
    s_stato_cambiato = 1;
    fprintf(stderr, "[rete] comanda %s (posto %d)\n", rete_nome_posto(p), p);
}

static void chiudi_posto(int p) {
    fprintf(stderr, "[rete] %s se ne va (posto %d)\n", s_c[p].nome[0] ? s_c[p].nome : "?", p);
    chiudi_sock(s_c[p].s);
    free(s_c[p].fuori.d); free(s_c[p].dentro.d); free(s_c[p].visto);
    memset(&s_c[p], 0, sizeof s_c[p]);
    s_c[p].s = SOCK_NO;
    if (s_comando == p) s_comando = 0;
    s_stato_cambiato = 1;
}

static void manda_stato(conn_t *c) {
    buf_t b = { 0 };
    uint8_t com = (uint8_t)s_comando;
    buf_metti(&b, &com, 1);
    for (int p = 0; p < RETE_MAX_POSTI; p++) {
        char n[32] = "";
        snprintf(n, sizeof n, "%s", rete_nome_posto(p));
        buf_metti(&b, n, 32);
    }
    for (int p = 0; p < RETE_MAX_POSTI; p++) {
        uint8_t m = (uint8_t)(p == 0 ? 1 : *rete_nome_posto(p) ? s_c[p].mago : 0);
        buf_metti(&b, &m, 1);
    }
    manda(c, M_STATO, b.d, (uint32_t)b.n);
    free(b.d);
}

/* i pixel in XOR con prima (NULL = col nero), compressi */
static void codifica_video(buf_t *b, const uint32_t *px, const uint32_t *prima, int w, int h) {
    uint8_t t[5] = { (uint8_t)w, (uint8_t)(w >> 8), (uint8_t)h, (uint8_t)(h >> 8), (uint8_t)!prima };
    buf_metti(b, t, 5);
    size_t n = (size_t)w * (size_t)h;
    static uint32_t *x;
    static size_t nx;
    if (n > nx) { free(x); x = malloc(n * 4); nx = n; }
    for (size_t i = 0; i < n; i++) x[i] = px[i] ^ (prima ? prima[i] : 0);
    lz_comprimi(b, (const uint8_t *)x, n * 4);
}

void rete_ospite_audio(const int16_t *c, int n) {
    if (s_ascolto == SOCK_NO) return;
    /* 48 -> 24 kHz (la media di due), 4 bit per canale: un byte a campione stereo */
    for (int i = 0; i + 1 < n; i += 2) {
        int l = (c[2 * i] + c[2 * i + 2]) / 2, r = (c[2 * i + 1] + c[2 * i + 3]) / 2;
        uint8_t v = (uint8_t)(adpcm_codifica(&s_adpcm[0], l) | adpcm_codifica(&s_adpcm[1], r) << 4);
        buf_metti(&s_audio_fuori, &v, 1);
    }
}

void rete_ospite_quadro(const uint32_t *px, int w, int h) {
    if (s_ascolto == SOCK_NO) return;
    /* nuovi collegati */
    for (;;) {
        sock_t s = accept(s_ascolto, NULL, NULL);
        if (s == SOCK_NO) break;
        int p = 1;
        while (p < RETE_MAX_POSTI && s_c[p].s != SOCK_NO) p++;
        if (p == RETE_MAX_POSTI) { chiudi_sock(s); continue; }
        memset(&s_c[p], 0, sizeof s_c[p]);
        s_c[p].s = s;
        non_bloccante(s);
    }
    /* quello che arriva */
    for (int p = 1; p < RETE_MAX_POSTI; p++) {
        conn_t *c = &s_c[p];
        if (c->s == SOCK_NO) continue;
        if (!ricevi(c)) { chiudi_posto(p); continue; }
        const uint8_t *m; uint32_t n; int t;
        while ((t = messaggio(c, &m, &n)) > 0) {
            if (t == M_CIAO && n >= 36) {
                uint32_t v = m[0] | m[1] << 8 | m[2] << 16 | (uint32_t)m[3] << 24;
                memcpy(c->nome, m + 4, 31); c->nome[31] = 0;
                if (v != VERSIONE) { fprintf(stderr, "[rete] %s ha un'altra versione (%u)\n", c->nome, v); }
                c->mago = mago_libero(n >= 37 ? m[36] : 0, p);
                c->salutato = 1;
                uint8_t r[6] = { VERSIONE, 0, 0, 0, (uint8_t)p, (uint8_t)c->mago };
                manda(c, M_BENVENUTO, r, 6);
                fprintf(stderr, "[rete] arriva %s (posto %d, mago %d)\n", c->nome, p, c->mago);
                if (getenv("AMIGA_RETE_COMANDO") && !s_comando) rete_dai_comando(p);   /* prove: comanda chi arriva */
                s_stato_cambiato = 1;
            } else if (t == M_MOUSE && n >= 5) {
                c->mx = (int16_t)(m[0] | m[1] << 8); c->my = (int16_t)(m[2] | m[3] << 8);
                c->sx = m[4] & 1; c->dx = m[4] >> 1 & 1;
            } else if (t == M_TASTO && n >= 2) {
                if (p == s_comando) os_intuition_tasto(m[0], m[1]);
            }
            buf_togli(&c->dentro, 5 + n);
        }
        if (t < 0) chiudi_posto(p);
    }
    /* il video: a ognuno la differenza da quello che ha visto per ultimo; chi
     * e' indietro (troppi byte ancora da mandare) salta i quadri, e al
     * prossimo riceve la differenza giusta, senza un quadro intero */
    int cambiato = !s_prima || w != s_pw || h != s_ph || memcmp(px, s_prima, (size_t)w * h * 4);
    for (int p = 1; p < RETE_MAX_POSTI; p++) {
        conn_t *c = &s_c[p];
        if (c->s == SOCK_NO || !c->salutato) continue;
        if (s_stato_cambiato) manda_stato(c);
        if (s_audio_fuori.n) manda(c, M_AUDIO, s_audio_fuori.d, (uint32_t)s_audio_fuori.n);
        if (c->fuori.n < (256u << 10) && (cambiato || !c->visto)) {
            if (c->visto && (c->vw != w || c->vh != h)) { free(c->visto); c->visto = NULL; }
            if (!c->visto || memcmp(px, c->visto, (size_t)w * h * 4)) {
                buf_t v = { 0 };
                codifica_video(&v, px, c->visto, w, h);
                manda(c, M_VIDEO, v.d, (uint32_t)v.n);
                s_byte_video += v.n;
                free(v.d);
                if (!c->visto) { c->visto = malloc((size_t)w * h * 4); c->vw = w; c->vh = h; }
                memcpy(c->visto, px, (size_t)w * h * 4);
            }
        }
        if (!svuota(c)) chiudi_posto(p);
    }
    s_stato_cambiato = 0;
    s_audio_fuori.n = 0;
    if (w != s_pw || h != s_ph) { free(s_prima); s_prima = malloc((size_t)w * h * 4); s_pw = w; s_ph = h; }
    memcpy(s_prima, px, (size_t)w * h * 4);
    if (s_comando && !*rete_nome_posto(s_comando)) s_comando = 0;
    /* il controllo segue il mago di turno: a ogni cambio di turno lo prende
     * chi ha quel mago (chi ospita se non e' di nessuno); F9 lo sposta a mano
     * fino al cambio dopo */
    int turno = rete_mago_di_turno ? rete_mago_di_turno() : 0;
    if (turno != s_turno_prima) {
        int chi = 0;
        for (int p = 1; p < RETE_MAX_POSTI; p++)
            if (*rete_nome_posto(p) && s_c[p].mago == turno) chi = p;
        if (chi != s_comando) { s_comando = chi; s_stato_cambiato = 1; fprintf(stderr, "[rete] tocca al mago %d: comanda %s\n", turno, rete_nome_posto(chi)); }
        s_turno_prima = turno;
    }
    /* ogni 10 s nel registro: quanto video si manda */
    if (++s_quadri_rete % 500 == 0) {
        fprintf(stderr, "[rete] video: %.1f kB a quadro negli ultimi 500\n", s_byte_video / 500.0 / 1024.0);
        s_byte_video = 0;
    }
}

int rete_ingressi_remoti(int *x, int *y, int *sx, int *dx) {
    if (s_ascolto == SOCK_NO || s_comando <= 0) return 0;
    conn_t *c = &s_c[s_comando];
    *x = c->mx; *y = c->my; *sx = c->sx; *dx = c->dx;
    return 1;
}

/* ------------------------------------------------------------ chi si collega */

static sock_t collega(const char *indirizzo) {
    char host[256];
    snprintf(host, sizeof host, "%s", indirizzo);
    const char *porta = "7790";
    char *dp = strrchr(host, ':');
    if (host[0] == '[') {                    /* [::1]:7790 */
        char *f = strchr(host, ']');
        if (f) { *f = 0; if (f[1] == ':') porta = f + 2; memmove(host, host + 1, strlen(host)); }
    } else if (dp && strchr(host, ':') == dp) { *dp = 0; porta = dp + 1; }
    struct addrinfo suggerimento, *r = NULL;
    memset(&suggerimento, 0, sizeof suggerimento);
    suggerimento.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, porta, &suggerimento, &r) || !r) {
        fprintf(stderr, "[rete] non trovo %s\n", indirizzo);
        return SOCK_NO;
    }
    sock_t s = SOCK_NO;
    for (struct addrinfo *a = r; a; a = a->ai_next) {
        s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == SOCK_NO) continue;
        if (connect(s, a->ai_addr, (int)a->ai_addrlen) == 0) break;
        chiudi_sock(s); s = SOCK_NO;
    }
    freeaddrinfo(r);
    if (s == SOCK_NO) fprintf(stderr, "[rete] non riesco a collegarmi a %s\n", indirizzo);
    return s;
}

int rete_unisciti(const char *indirizzo, const char *nome, int mago_chiesto) {
    if (!rete_init()) return 1;
    sock_t s = collega(indirizzo);
    if (s == SOCK_NO) {
        char m[300];
        snprintf(m, sizeof m, "Non riesco a collegarmi a %s.", indirizzo);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Total Chaos AGA", m, NULL);
        return 1;
    }
    non_bloccante(s);
    conn_t c; memset(&c, 0, sizeof c); c.s = s;
    uint8_t ciao[37] = { VERSIONE, 0, 0, 0 };
    snprintf((char *)ciao + 4, 32, "%s", nome && *nome ? nome : "Giocatore");
    ciao[36] = (uint8_t)(mago_chiesto > 0 && mago_chiesto <= 8 ? mago_chiesto : 0);
    manda(&c, M_CIAO, ciao, 37);

    amiga_impostazioni_t imp;
    amiga_impostazioni_leggi(&imp);
    /* prove: AMIGA_RETE_FOTO=<file.bmp> senza finestra, per AMIGA_RETE_SECONDI
     * secondi, poi l'ultimo quadro ricevuto nel file */
    const char *foto = getenv("AMIGA_RETE_FOTO");
    uint32_t fine_prova = foto ? SDL_GetTicks() + 1000u * (uint32_t)atoi(getenv("AMIGA_RETE_SECONDI") ? getenv("AMIGA_RETE_SECONDI") : "10") : 0;
    SDL_Init(foto ? SDL_INIT_TIMER : SDL_INIT_VIDEO | SDL_INIT_AUDIO);
    SDL_AudioDeviceID audio = 0;
    SDL_Window *win = NULL;
    if (imp.audio && !foto) {
        SDL_AudioSpec voglio = { 0 }, ho;
        voglio.freq = 48000; voglio.format = AUDIO_S16SYS; voglio.channels = 2; voglio.samples = 1024;
        audio = SDL_OpenAudioDevice(NULL, 0, &voglio, &ho, 0);
        if (audio) SDL_PauseAudioDevice(audio, 0);
    }
    if (!foto) {
        win = SDL_CreateWindow("Total Chaos AGA - in rete", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               960, 768, SDL_WINDOW_RESIZABLE | SDL_WINDOW_OPENGL |
                               (imp.schermo_intero ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
        if (!win || !amiga_video_gl_init(win, imp.crt)) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Total Chaos AGA", "OpenGL non disponibile.", win);
            return 1;
        }
        amiga_video_gl_filtro(imp.filtro);
        amiga_video_gl_scala_intera(imp.intera);
        amiga_video_gl_aspetto(imp.aspetto);
    }
    int w = 640, h = 512, posto = -1, comando = 0, mago = 0;
    char nomi[RETE_MAX_POSTI][32];
    memset(nomi, 0, sizeof nomi);
    uint32_t *video = calloc((size_t)w * h, 4);
    adpcm_t dec[2] = { { 0, 0 }, { 0, 0 } };
    int mx = 0, my = 0, tasti = 0, vivo = 1, da_disegnare = 1;
    while (vivo) {
        if (foto && SDL_TICKS_PASSED(SDL_GetTicks(), fine_prova)) break;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) vivo = 0;
            if (ev.type == SDL_MOUSEMOTION || ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_MOUSEBUTTONUP) {
                int wx, wy, W, H, DW, DH, vw, vh;
                SDL_GetMouseState(&wx, &wy);
                SDL_GetWindowSize(win, &W, &H);
                SDL_GL_GetDrawableSize(win, &DW, &DH);
                amiga_video_gl_rettangolo_attuale(h, DW, DH, &vw, &vh);
                if (W > 0 && H > 0 && vw > 0 && vh > 0) {
                    wx = wx * DW / W; wy = wy * DH / H;
                    mx = (wx - (DW - vw) / 2) * w / vw; my = (wy - (DH - vh) / 2) * h / vh;
                    if (mx < 0) mx = 0;
                    if (mx >= w) mx = w - 1;
                    if (my < 0) my = 0;
                    if (my >= h) my = h - 1;
                }
                if (ev.type != SDL_MOUSEMOTION) {
                    int b = ev.button.button == SDL_BUTTON_LEFT ? 1 : ev.button.button == SDL_BUTTON_RIGHT ? 2 : 0;
                    if (ev.type == SDL_MOUSEBUTTONDOWN) tasti |= b; else tasti &= ~b;
                }
                uint8_t m[5] = { (uint8_t)mx, (uint8_t)(mx >> 8), (uint8_t)my, (uint8_t)(my >> 8), (uint8_t)tasti };
                manda(&c, M_MOUSE, m, 5);
            }
            if ((ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP) && !ev.key.repeat) {
                int k = amiga_codice_tasto(ev.key.keysym.sym);
                if (k >= 0) { uint8_t m[2] = { (uint8_t)k, ev.type == SDL_KEYUP }; manda(&c, M_TASTO, m, 2); }
            }
            if (ev.type == SDL_WINDOWEVENT) da_disegnare = 1;
        }
        if (!ricevi(&c)) { vivo = 0; break; }
        const uint8_t *m; uint32_t n; int t;
        while ((t = messaggio(&c, &m, &n)) > 0) {
            if (t == M_BENVENUTO && n >= 5) { posto = m[4]; if (n >= 6) mago = m[5]; }
            else if (t == M_STATO && n >= 1 + 32 * RETE_MAX_POSTI) {
                comando = m[0];
                for (int p = 0; p < RETE_MAX_POSTI; p++) { memcpy(nomi[p], m + 1 + 32 * p, 31); nomi[p][31] = 0; }
                char titolo[160];
                snprintf(titolo, sizeof titolo, "Total Chaos AGA - in rete con %s - sei il mago %d - %s", nomi[0], mago,
                         comando == posto ? "tocca a te" : *nomi[comando] ? nomi[comando] : "ospite");
                if (win) SDL_SetWindowTitle(win, titolo);
                else fprintf(stderr, "[rete] %s\n", titolo);
            } else if (t == M_VIDEO && n >= 5) {
                int nw = m[0] | m[1] << 8, nh = m[2] | m[3] << 8, chiave = m[4];
                if (nw != w || nh != h) {
                    if (!chiave) { buf_togli(&c.dentro, 5 + n); continue; }
                    w = nw; h = nh; free(video); video = calloc((size_t)w * h, 4);
                    if (win) amiga_video_gl_dimensioni(w, h);
                }
                if (chiave) memset(video, 0, (size_t)w * h * 4);
                size_t tot = (size_t)w * h;
                static uint32_t *x;
                static size_t nx;
                if (tot > nx) { free(x); x = malloc(tot * 4); nx = tot; }
                memset(x, 0, tot * 4);
                lz_espandi(m + 5, m + n, (uint8_t *)x, tot * 4);
                for (size_t i = 0; i < tot; i++) video[i] ^= x[i];
                da_disegnare = 1;
            } else if (t == M_AUDIO && audio) {
                int16_t *pcm = malloc((size_t)n * 8);
                for (uint32_t k = 0; k < n; k++) {
                    int l = adpcm_decodifica(&dec[0], m[k] & 15), r = adpcm_decodifica(&dec[1], m[k] >> 4);
                    pcm[4 * k] = pcm[4 * k + 2] = (int16_t)l;          /* 24 -> 48 kHz */
                    pcm[4 * k + 1] = pcm[4 * k + 3] = (int16_t)r;
                }
                if (SDL_GetQueuedAudioSize(audio) < 48000u * 4u / 2u) SDL_QueueAudio(audio, pcm, n * 8);
                free(pcm);
            }
            buf_togli(&c.dentro, 5 + n);
        }
        if (t < 0 || !svuota(&c)) vivo = 0;
        if (da_disegnare && win) { amiga_video_gl_presenta(video); da_disegnare = 0; }
        else SDL_Delay(5);
    }
    chiudi_sock(s);
    if (foto) {                                  /* BMP a 32 bit dal basso */
        FILE *f = fopen(foto, "wb");
        if (f) {
            uint32_t dim = (uint32_t)w * (uint32_t)h * 4;
            uint8_t t[54] = { 'B', 'M' };
            uint32_t v[] = { 54 + dim, 0, 54, 40, (uint32_t)w, (uint32_t)h };
            memcpy(t + 2, &v[0], 4); memcpy(t + 10, &v[2], 4); memcpy(t + 14, &v[3], 4);
            memcpy(t + 18, &v[4], 4); memcpy(t + 22, &v[5], 4);
            t[26] = 1; t[28] = 32; memcpy(t + 34, &dim, 4);
            fwrite(t, 1, 54, f);
            for (int y = h - 1; y >= 0; y--) fwrite(video + (size_t)y * w, 4, (size_t)w, f);
            fclose(f);
        }
        return 0;
    }
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Total Chaos AGA", "Collegamento chiuso.", win);
    return 0;
}
