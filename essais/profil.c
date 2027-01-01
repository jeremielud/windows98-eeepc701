/* profil.c — profil de neo98-platine. Bibliothèque (LD_PRELOAD) : note EIP, CS à chaque SIGPROF, écrit /tmp/profil.PID à la fin.
 * Programme (-DSONDE) : sonde PID MICROSECONDES DUREE_MS, envoie SIGPROF depuis un autre cœur (les minuteries de NetBSD
 * sont calées sur le tick, comme les réveils du programme : elles ne voient rien). */
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#ifdef SONDE
static long long us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
int main(int n, char **a) { int p = atoi(a[1]); long long d = us(), fin = d + atoll(a[3]) * 1000, s = d; while (s < fin) { s += atoi(a[2]); while (us() < s) ; if (kill(p, SIGPROF)) break; } return 0; }
#else
#define MAX 300000
static unsigned pts[MAX][2]; static volatile int n;
static void coup(int s, siginfo_t *i, void *c)
{ unsigned *r = (unsigned *)((ucontext_t *)c)->uc_mcontext.__gregs; int k = n; if (k < MAX) { pts[k][0] = r[_REG_EIP]; pts[k][1] = r[_REG_CS]; n = k + 1; } }
/* sans quoi l'attente, sans cesse interrompue, ne finit jamais */
int _sys___nanosleep50(const struct timespec *, struct timespec *);
int __nanosleep50(const struct timespec *a, struct timespec *b)
{ sigset_t x, y; int r; sigemptyset(&x); sigaddset(&x, SIGPROF); sigprocmask(SIG_BLOCK, &x, &y); r = _sys___nanosleep50(a, b); sigprocmask(SIG_SETMASK, &y, 0); return r; }
__attribute__((constructor)) static void debut(void)
{ struct sigaction a; memset(&a, 0, sizeof a); a.sa_sigaction = coup; a.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART; sigfillset(&a.sa_mask); sigaction(SIGPROF, &a, 0); }
__attribute__((destructor)) static void fin(void)
{ char nom[40]; int f; snprintf(nom, 40, "/tmp/profil.%d", getpid()); f = open(nom, O_WRONLY | O_CREAT | O_TRUNC, 0644); write(f, pts, n * 8); close(f); }
#endif
