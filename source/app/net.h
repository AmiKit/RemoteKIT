/* RemoteKIT: sokety a cas pre Linux, Mac a Windows. Winsock ma ine hlavicky, typ soketu, kody chyb a casy;
   kod appky pouziva len tieto mena. Soket je int aj na Windows: jeho cislo je handle jadra a to sa zmesti do
   32 bitov. */
#ifndef NET_H
#define NET_H

#include <errno.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define SHUT_RDWR SD_BOTH
/* obmedzenie: Windows 10 pred verziou 2004 nehlasi cez WSAPoll odmietnute spojenie, appka po DIAL ms napise
   "the Amiga is not answering" namiesto "Connection refused" */
#define poll WSAPoll
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#define closesocket close
#endif

/* raz pred prvym soketom; koniec spojenia ohlasi vlakno siete, nie signal SIGPIPE */
static inline void net_init(void)
{
#ifdef _WIN32
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
#else
    signal(SIGPIPE, SIG_IGN);
#endif
}

/* Chyba posledneho volania soketu. Na Windows su kody, ktore appka porovnava, prevedene na mena errno
   (ticho pri prijme je EAGAIN ako na Linuxe), ostatne ostavaju kodmi Winsocku pre net_why(). */
static inline int neterr(void)
{
#ifdef _WIN32
    int e = WSAGetLastError();
    return e == WSAEWOULDBLOCK ? EWOULDBLOCK : e == WSAETIMEDOUT ? EAGAIN : e == WSAEINTR ? EINTR :
           e == WSAENOBUFS ? ENOBUFS : e == WSAEINPROGRESS ? EINPROGRESS : e;
#else
    return errno;
#endif
}

/* Dovod chyby spojenia do err, na kazdom systeme rovnakymi slovami.
   obmedzenie: na Windows su po anglicky len tri caste chyby, ostatne cislom; text z FormatMessage by bol v jazyku
   Windows, ked to bude vadit. */
static inline void net_why(int e, char *err, int len)
{
#ifdef _WIN32
    const char *t = e == WSAECONNREFUSED ? "Connection refused" : e == WSAEHOSTUNREACH ? "No route to host" :
                    e == WSAENETUNREACH ? "Network is unreachable" : NULL;
    if (t)
        snprintf(err, len, "%s", t);
    else
        snprintf(err, len, "Network error %d", e);
#else
    snprintf(err, len, "%s", strerror(e));
#endif
}

static inline void nonblock(int s, int on)
{
#ifdef _WIN32
    u_long v = (u_long)on;
    ioctlsocket(s, FIONBIO, &v);
#else
    fcntl(s, F_SETFL, on ? fcntl(s, F_GETFL) | O_NONBLOCK : fcntl(s, F_GETFL) & ~O_NONBLOCK);
#endif
}

/* ms, po ktorych recv() vzda cakanie s EAGAIN */
static inline void recvtimeout(int s, int ms)
{
#ifdef _WIN32
    DWORD t = (DWORD)ms;
#else
    struct timeval t = { ms / 1000, ms % 1000 * 1000 };
#endif
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (void *)&t, sizeof t);
}

/* Posle, co soket hned vezme, bez cakania: -1 s EWOULDBLOCK, ked nevezme nic. Soket inak caka (prijima vlakno
   siete). Winsock nema MSG_DONTWAIT a macOS na blokujucom sokete s plnym bufferom napriek nemu caka: najprv sa
   spyta, ci soket berie (macOS to hlasi az pri 2 KB miesta, okno naraz posiela najviac 1 KB). Chyba otazky =
   skusit neskor; koniec spojenia ohlasi vlakno siete. */
static inline int sendnow(int s, const void *b, int n)
{
#ifdef _WIN32
    fd_set w;
    struct timeval none = { 0, 0 };
    FD_ZERO(&w);
    FD_SET((SOCKET)s, &w);
    int r = select(0, NULL, &w, NULL, &none);
    if (r <= 0)
        WSASetLastError(WSAEWOULDBLOCK);
    return r > 0 ? send(s, b, n, 0) : -1;
#else
    struct pollfd p = { s, POLLOUT, 0 };
    if (poll(&p, 1, 0) <= 0) {
        errno = EWOULDBLOCK;
        return -1;
    }
    return (int)send(s, b, n, MSG_DONTWAIT);
#endif
}

/* ms od pevneho bodu, len na rozdiely */
static inline long long net_ms(void)
{
#ifdef _WIN32
    return (long long)GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
#endif
}

#endif
