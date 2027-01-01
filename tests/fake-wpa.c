/* fake-wpa.c FOLDER: plays the control socket of wpa_supplicant (FOLDER/ath0), to try WIFI.EXE without a card
 * (WIFI98_CONTROL=FOLDER). The password it accepts is "motdepasse". It prints the commands, passwords too: they are its own. */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static struct { int used, bad; char ssid[80], psk[80]; } n[8];
int main(int c, char **v)
{
	struct sockaddr_un a = { .sun_family = AF_LOCAL }, f; socklen_t l; char q[600], r[4096]; int s = socket(AF_LOCAL, SOCK_DGRAM, 0), i, id, cur = -1; time_t since = 0; ssize_t k;
	(void)c; snprintf(a.sun_path, sizeof a.sun_path, "%s/ath0", v[1]); unlink(a.sun_path); if (bind(s, (void *)&a, sizeof a)) { perror("bind"); return 1; }
	n[0].used = 1; strcpy(n[0].ssid, "\"Livebox-Essai\""); setvbuf(stdout, NULL, _IOLBF, 0);
	while (l = sizeof f, (k = recvfrom(s, q, sizeof q - 1, 0, (void *)&f, &l)) >= 0) {
		q[k] = 0; printf("%s\n", q); strcpy(r, "OK\n");
		int ok = cur >= 0 && time(NULL) - since >= 3 && (!strcmp(n[cur].psk, "\"motdepasse\"") || !n[cur].psk[0]);
		if (cur >= 0 && time(NULL) - since >= 3 && !ok) n[cur].bad = 1;
		if (!strcmp(q, "STATUS")) { if (ok) { char h[80] = "", *p = n[cur].ssid; if (*p != '"') { for (i = 0; p[2*i]; i++) { unsigned x; sscanf(p + 2*i, "%2x", &x); sprintf(h + strlen(h), x < 128 ? "%c" : "\\x%02x", x); } } sprintf(r, "bssid=00:11:22:33:44:55\nssid=%s\nid=%d\nwpa_state=COMPLETED\n", h, cur); } else strcpy(r, "wpa_state=SCANNING\n"); }
		else if (!strcmp(q, "SCAN_RESULTS")) strcpy(r, "bssid / frequency / signal level / flags / ssid\n00:11:22:33:44:55\t2412\t-48\t[WPA2-PSK-CCMP][ESS]\tLivebox-Essai\n00:11:22:33:44:56\t2437\t-80\t[WPA2-PSK-CCMP][ESS]\tLivebox-Essai\n00:11:22:33:44:57\t2437\t-63\t[WPA2-PSK-CCMP][ESS]\tCaf\\xc3\\xa9 de l'\\xc3\\x89glise\n00:11:22:33:44:58\t2462\t-74\t[ESS]\tGare SNCF\n00:11:22:33:44:59\t2462\t-85\t[WEP][ESS]\tVieux routeur\n00:11:22:33:44:5a\t2462\t-85\t[WPA2-PSK-CCMP][ESS]\t\n");
		else if (!strcmp(q, "ADD_NETWORK")) { for (i = 0; n[i].used; i++); memset(&n[i], 0, sizeof n[i]); n[i].used = 1; sprintf(r, "%d\n", i); }
		else if (sscanf(q, "SET_NETWORK %d ssid %79[^\n]", &id, r + 100) == 2) strcpy(n[id].ssid, r + 100);
		else if (sscanf(q, "SET_NETWORK %d psk %79[^\n]", &id, r + 100) == 2) strcpy(n[id].psk, r + 100);
		else if (sscanf(q, "SELECT_NETWORK %d", &id) == 1) { cur = id; since = time(NULL); }
		else if (sscanf(q, "GET_NETWORK %d ssid", &id) == 1) { if (n[id].ssid[0] == '"') strcpy(r, n[id].ssid); else { strcpy(r, "\""); for (i = 0; n[id].ssid[2*i]; i++) { unsigned x; sscanf(n[id].ssid + 2*i, "%2x", &x); sprintf(r + strlen(r), "%c", x); } strcat(r, "\""); } }
		else if (sscanf(q, "REMOVE_NETWORK %d", &id) == 1) { n[id].used = 0; if (cur == id) cur = -1; }
		else if (!strcmp(q, "LIST_NETWORKS")) { strcpy(r, "network id / ssid / bssid / flags\n"); for (i = 0; i < 8; i++) if (n[i].used) sprintf(r + strlen(r), "%d\tx\tany\t%s\n", i, n[i].bad ? "[TEMP-DISABLED]" : i == cur ? "[CURRENT]" : ""); }
		sendto(s, r, strlen(r), 0, (void *)&f, l);
	}
	return 0;
}
