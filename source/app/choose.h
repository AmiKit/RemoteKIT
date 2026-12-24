/* RemoteKIT pre Linux, Mac a Windows: uvodne okno s vyberom Amigy (choose.c). */
#ifndef CHOOSE_H
#define CHOOSE_H

/* Riadok zoznamu "adresa" alebo "adresa:port" na adresu a port; bez portu plati zakladny. */
void choose_parse(const char *entry, char *host, int len, int *port);

/* Ukaze uvodne okno (Amigy hlada na porte port) a vrati 1 s vybranou adresou a portom, 0 po zavreti bez vyberu,
   -1, ked sa okno neda vytvorit. Okno ostane vidiet, kym ho nezavrie choose_close(); bez okna ju volat nevadi. */
int choose_ask(int port, char *host, int len, int *to);
void choose_close(void);

#endif
