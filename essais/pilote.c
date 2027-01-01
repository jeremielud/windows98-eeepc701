/* pilote.c — joue des gestes dans platined et capture l'écran (protocole platine-test).
 * pilote SOCKET geste… : clic:X,Y  double:X,Y  droit:X,Y  glisser:X,Y,X2,Y2  touche:KEYSYM[,MODS]  texte:…(UTF-8)
 * attendre:MS  capture:FICHIER */
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
#include <unistd.h>
static int fd;
static void req(uint32_t objet, uint16_t op, const void *c, size_t n)
{
	unsigned char b[4096], r[4096]; uint32_t lg = 12 + n;
	memcpy(b, &lg, 4); memcpy(b + 4, &objet, 4); memcpy(b + 8, &op, 2); memset(b + 10, 0, 2); memcpy(b + 12, c, n);
	if (send(fd, b, lg, 0) < 0) { perror("send"); exit(1); }
	/* la réponse porte l'opcode demandé (ou op|0x8000) ; les autres messages sont ignorés */
	for (;;) { ssize_t k = recv(fd, r, sizeof r, 0); uint32_t o; if (k < 12) { perror("recv"); exit(1); } memcpy(&o, r + 4, 4); if (o == objet) return; }
}
static void souris(int x, int y, int b) { int32_t c[3] = { x, y, 0 }; req(0, 10, c, 8); c[2] = b; req(0, 7, c, 12); usleep(40000); }
static void brut(uint32_t haut, uint32_t sym, uint32_t mods) { uint32_t c[4] = { haut, 200, sym, mods }; req(0, 11, c, 16); usleep(20000); }
/* comme le clavier : les modificateurs sont eux aussi des touches */
static void cle1(uint32_t sym, uint32_t mods);
static void cle(uint32_t sym, uint32_t mods)
{
	if (mods & 1) brut(0, 0xffe1, 1); if (mods & 4) brut(0, 0xffe3, mods & 5); if (mods & 8) brut(0, 0xffe9, mods);
	cle1(sym, mods);
	if (mods & 8) brut(1, 0xffe9, mods & 5); if (mods & 4) brut(1, 0xffe3, mods & 1); if (mods & 1) brut(1, 0xffe1, 0);
}
static void cle1(uint32_t sym, uint32_t mods) { uint32_t c[4] = { 0, 38, sym, mods }; req(0, 11, c, 16); usleep(30000); c[0] = 1; req(0, 11, c, 16); usleep(30000); }
int main(int n, char **a)
{
	struct sockaddr_un u; int i;
	struct timeval t = { 5, 0 };
	memset(&u, 0, sizeof u); u.sun_family = AF_LOCAL; strncpy(u.sun_path, a[1], sizeof u.sun_path - 1);
	fd = socket(AF_LOCAL, SOCK_SEQPACKET, 0); setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
	if (connect(fd, (struct sockaddr *)&u, sizeof u)) { perror("connect"); return 1; }
	for (i = 2; i < n; i++) {
		char *v = strchr(a[i], ':') + 1; int x = 0, y = 0, x2 = 0, y2 = 0, k;
		if (!strncmp(a[i], "attendre", 8)) { usleep(atoi(v) * 1000); continue; }
		if (!strncmp(a[i], "capture", 7)) { unsigned char c[512]; uint32_t l = strlen(v); memcpy(c, &l, 4); memcpy(c + 4, v, l); req(1, 41, c, 4 + l); continue; }
		if (!strncmp(a[i], "touche", 6)) { char *m = strchr(v, ','); cle(strtoul(v, NULL, 0), m ? atoi(m + 1) : 0); continue; }
		if (!strncmp(a[i], "texte", 5)) {
			unsigned char *p = (unsigned char *)v;
			while (*p) { uint32_t c = *p++; if (c >= 0xe0) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; } else if (c >= 0xc0) c = (c & 31) << 6 | (*p++ & 63);
				cle(c < 256 ? c : 0x1000000 | c, c >= 'A' && c <= 'Z'); }
			continue; }
		sscanf(v, "%d,%d,%d,%d", &x, &y, &x2, &y2); souris(x, y, 0);
		if (!strncmp(a[i], "droit", 5)) { souris(x, y, 4); souris(x, y, 0); }
		else if (!strncmp(a[i], "glisser", 7)) { souris(x, y, 1); for (k = 1; k <= 8; k++) souris(x + (x2 - x) * k / 8, y + (y2 - y) * k / 8, 1); souris(x2, y2, 0); }
		else { souris(x, y, 1); souris(x, y, 0); if (a[i][0] == 'd') { souris(x, y, 1); souris(x, y, 0); } }
	}
	return 0;
}
