/* platine-windows98 — les programmes de Windows 98 dans Platine : une liste, un bouton Ouvrir.
 * Le travail est fait par neo98-platine, lancé dans sa propre fenêtre. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ptk_app.h"
#include "ptk_identite.h"

PTK_IDENTITE("Windows 98", "wn98", "app-windows98", "1.0", "");

#define MOTEUR "/opt/platine/libexec/neo98-platine"
#define SDL_PLATINE "/opt/platine/lib/neo98"
#define PROGRAMMES_MAX 200

typedef struct {
	char nom[128];
	char chemin[512];	/* depuis la racine du disque C:, avec des « / » */
	int ajoute;		/* par l'utilisateur : peut être retiré */
} Programme;

typedef struct {
	PtkApp app;
	PtkWindow *win;
	PtkControl *liste, *ouvrir, *ajouter, *retirer, *etat;
	Programme p[PROGRAMMES_MAX];
	int n, ouvert;
	char disque[400];	/* le dossier qui est le disque C: */
	char journal[PATH_MAX];
	pid_t pid;
} App;

/* les accessoires de Windows, par leur nom français du menu Démarrer */
static const struct { const char *fichier, *nom; } connus[] = {
	{ "WINDOWS/NOTEPAD.EXE", "Bloc-notes" },
	{ "WINDOWS/CALC.EXE", "Calculatrice" },
	{ "WINDOWS/WINFILE.EXE", "Gestionnaire de fichiers" },
	{ "WINDOWS/PROGMAN.EXE", "Gestionnaire de programmes" },
	{ "WINDOWS/CDPLAYER.EXE", "Lecteur CD" },
	{ "WINDOWS/SNDREC32.EXE", "Magnétophone" },
	{ "PROGRA~1/ACCESS~1/MSPAINT.EXE", "Paint" },
	{ "Program Files/Accessories/MSPAINT.EXE", "Paint" },
	{ "Program Files/Accessoires/MSPAINT.EXE", "Paint" },
	{ "Program Files/Accessories/WORDPAD.EXE", "WordPad" },
	{ "Program Files/Accessoires/WORDPAD.EXE", "WordPad" },
	{ "WINDOWS/SOL.EXE", "Solitaire" },
	{ "WINDOWS/WINMINE.EXE", "Démineur" },
	{ "WINDOWS/FREECELL.EXE", "FreeCell" },
	{ "WINDOWS/MSHEARTS.EXE", "Dame de pique" },
};

static void
statut(App *a, const char *t)
{
	ptk_control_set_text(a->etat, t);
	ptk_window_invalidate(a->win);
}

/* Windows ne distingue pas les majuscules, NetBSD si : retrouve chaque partie du chemin */
static int
retrouver(const char *racine, const char *rel, char *out, size_t n)
{
	char reste[512], vrai[PATH_MAX], *partie, *suite;

	snprintf(reste, sizeof reste, "%s", rel);
	out[0] = '\0';
	for (partie = strtok_r(reste, "/", &suite); partie != NULL; partie = strtok_r(NULL, "/", &suite)) {
		struct dirent *e;
		DIR *d;
		size_t l = strlen(out);
		int trouve = 0;

		snprintf(vrai, sizeof vrai, "%s/%s", racine, out);
		if ((d = opendir(vrai)) == NULL)
			return 0;
		while (!trouve && (e = readdir(d)) != NULL)
			if (strcasecmp(e->d_name, partie) == 0) {
				int k = snprintf(out + l, n - l, "%s%s", l > 0 ? "/" : "", e->d_name);

				trouve = k > 0 && (size_t)k < n - l;
			}
		closedir(d);
		if (!trouve)
			return 0;
	}
	return out[0] != '\0';
}

static int
disque_valable(const char *d)
{
	char r[512];

	return d[0] != '\0' && retrouver(d, "WINDOWS/SYSTEM/KERNEL32.DLL", r, sizeof r);
}

static void
liste_ajoutes(char *out, size_t n)
{
	const char *h = getenv("HOME");

	snprintf(out, n, "%s/.config/platine/windows98-programmes", h != NULL ? h : ".");
}

static void
inscrire(App *a, const char *nom, const char *chemin, int ajoute)
{
	int i;

	for (i = 0; i < a->n; i++)
		if (strcasecmp(a->p[i].chemin, chemin) == 0)
			return;
	if (a->n == PROGRAMMES_MAX)
		return;
	snprintf(a->p[a->n].nom, sizeof a->p[0].nom, "%s", nom);
	snprintf(a->p[a->n].chemin, sizeof a->p[0].chemin, "%s", chemin);
	a->p[a->n++].ajoute = ajoute;
}

/* « Jeux/ZORK.EXE » s'affiche « ZORK » */
static void
nom_de(const char *chemin, char *out, size_t n)
{
	const char *b = strrchr(chemin, '/');
	char *point;

	snprintf(out, n, "%.*s", (int)n - 1, b != NULL ? b + 1 : chemin);
	if ((point = strrchr(out, '.')) != NULL && point != out)
		*point = '\0';
	for (; *out != '\0'; out++)	/* « | » sépare les lignes d'une liste */
		if (*out == '|')
			*out = '-';
}

static int
ordre(const void *x, const void *y)
{
	return strcasecmp(((const Programme *)x)->nom, ((const Programme *)y)->nom);
}

static void
boutons(App *a)
{
	int i = a->liste->value;
	int choisi = i >= 0 && i < a->n;

	a->ouvrir->enabled = choisi && !a->ouvert;
	a->retirer->enabled = choisi && a->p[i].ajoute;
	ptk_window_invalidate(a->win);
}

static void
actualiser(App *a, const char *choisir)
{
	static char lignes[PROGRAMMES_MAX * 130];
	char f[PATH_MAX], l[512], nom[128], vrai[512];
	size_t i, u = 0;
	int choix = 0;
	FILE *q;

	a->n = 0;
	if (disque_valable(a->disque)) {
		for (i = 0; i < sizeof connus / sizeof connus[0]; i++)
			if (retrouver(a->disque, connus[i].fichier, vrai, sizeof vrai))
				inscrire(a, connus[i].nom, vrai, 0);
		liste_ajoutes(f, sizeof f);
		if ((q = fopen(f, "r")) != NULL) {
			while (fgets(l, sizeof l, q) != NULL) {
				l[strcspn(l, "\n")] = '\0';
				if (l[0] != '\0' && retrouver(a->disque, l, vrai, sizeof vrai)) {
					nom_de(vrai, nom, sizeof nom);
					inscrire(a, nom, vrai, 1);
				}
			}
			fclose(q);
		}
	}
	qsort(a->p, (size_t)a->n, sizeof a->p[0], ordre);
	lignes[0] = '\0';
	for (i = 0; i < (size_t)a->n; i++) {
		u += (size_t)snprintf(lignes + u, sizeof lignes - u, "%s%s", i > 0 ? "|" : "", a->p[i].nom);
		if (choisir != NULL && strcasecmp(choisir, a->p[i].chemin) == 0)
			choix = (int)i;
	}
	ptk_control_set_items(a->liste, lignes);
	ptk_control_set_value(a->liste, a->n > 0 ? choix : -1);
	if (!disque_valable(a->disque))
		statut(a, "Choisissez le disque de Windows (menu Fichier).");
	else
		statut(a, a->ouvert ? "Windows est ouvert." : "");
	boutons(a);
}

static void
choisir_disque(App *a)
{
	char c[PATH_MAX];

	if (a->ouvert) {
		ptk_alert(a->win, "Windows est ouvert.", "Quittez-le avant de changer de disque.", "OK");
		return;
	}
	if (!ptk_choisir_dossier(&a->app, "Choisissez le dossier qui contient WINDOWS :",
	    a->disque[0] != '\0' ? a->disque : ptk_volume(), c, sizeof c))
		return;
	if (!disque_valable(c) || strlen(c) >= sizeof a->disque) {
		ptk_alert(a->win, "Ce dossier n'est pas un disque de Windows 98.",
		    "Il doit contenir le dossier WINDOWS, avec Windows installé.", "OK");
		return;
	}
	snprintf(a->disque, sizeof a->disque, "%s", c);
	ptk_reglage_poser("windows98_disque", c);
	actualiser(a, NULL);
}

static void
ajouter_chemin(App *a, const char *c)
{
	char racine[PATH_MAX], vrai[PATH_MAX], f[PATH_MAX];
	const char *point = strrchr(c, '.');
	size_t l;
	FILE *q;

	if (point == NULL || strcasecmp(point, ".exe") != 0) {
		ptk_alert(a->win, "Ce document n'est pas un programme de Windows.",
		    "Le nom d'un programme finit par « .EXE ».", "OK");
		return;
	}
	if (realpath(a->disque, racine) == NULL || realpath(c, vrai) == NULL)
		return;
	l = strlen(racine);
	if (strncmp(vrai, racine, l) != 0 || vrai[l] != '/') {
		ptk_alert(a->win, "Ce programme n'est pas sur le disque de Windows.",
		    "Copiez d'abord son dossier dans le disque C:.", "OK");
		return;
	}
	if (strlen(vrai + l + 1) >= sizeof a->p[0].chemin - 1 || strchr(vrai, '\n') != NULL)
		return;
	/* crée au besoin ~/.config/platine, et retient le disque trouvé d'office */
	ptk_reglage_poser("windows98_disque", a->disque);
	liste_ajoutes(f, sizeof f);
	if ((q = fopen(f, "a")) == NULL) {
		ptk_alert(a->win, "Le programme n'a pas pu être ajouté.", strerror(errno), "OK");
		return;
	}
	fprintf(q, "%s\n", vrai + l + 1);
	fclose(q);
	actualiser(a, vrai + l + 1);
}

static void
retirer(App *a)
{
	char f[PATH_MAX], tmp[PATH_MAX + 8], l[512];
	int i = a->liste->value;
	FILE *q, *o;

	if (i < 0 || i >= a->n || !a->p[i].ajoute)
		return;
	liste_ajoutes(f, sizeof f);
	snprintf(tmp, sizeof tmp, "%s.neuf", f);
	if ((q = fopen(f, "r")) == NULL)
		return;
	if ((o = fopen(tmp, "w")) == NULL) {
		fclose(q);
		return;
	}
	while (fgets(l, sizeof l, q) != NULL) {
		l[strcspn(l, "\n")] = '\0';
		if (strcasecmp(l, a->p[i].chemin) != 0)
			fprintf(o, "%s\n", l);
	}
	fclose(q);
	if (fclose(o) == 0)
		rename(tmp, f);
	actualiser(a, NULL);
}

static void
ouvrir(App *a)
{
	extern char **environ;
	const char *moteur = getenv("PLATINE_WINDOWS98_MOTEUR"), *ancien = getenv("LD_LIBRARY_PATH");
	char exe[600], *s, *garde = ancien != NULL ? strdup(ancien) : NULL;
	char *av[] = { NULL, (char *)"--quiet", (char *)"--exe", exe, (char *)"--drive-c", a->disque, NULL };
	posix_spawn_file_actions_t fa;
	int i = a->liste->value, e;

	if (i < 0 || i >= a->n || a->ouvert) {
		free(garde);
		return;
	}
	if (moteur == NULL || *moteur == '\0')
		moteur = MOTEUR;
	av[0] = (char *)moteur;
	snprintf(exe, sizeof exe, "C:\\%s", a->p[i].chemin);
	for (s = exe; *s != '\0'; s++)
		if (*s == '/')
			*s = '\\';
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
	posix_spawn_file_actions_addopen(&fa, 1, a->journal, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	posix_spawn_file_actions_adddup2(&fa, 1, 2);
	setenv("LD_LIBRARY_PATH", SDL_PLATINE, 1);
	setenv("PLATINE_SDL_NOM", "Windows 98", 1);
	setenv("PLATINE_SDL_ICONE", "app-windows98", 1);
	setenv("NEO98_PLATINE_TITLE", a->p[i].nom, 1);
	signal(SIGCHLD, SIG_DFL);	/* la fin du programme est attendue par tic */
	e = posix_spawn(&a->pid, moteur, &fa, NULL, av, environ);
	posix_spawn_file_actions_destroy(&fa);
	if (garde != NULL)
		setenv("LD_LIBRARY_PATH", garde, 1);
	else
		unsetenv("LD_LIBRARY_PATH");
	free(garde);
	if (e != 0) {
		ptk_alert(a->win, "Windows n'a pas pu démarrer.", strerror(e), "OK");
		return;
	}
	a->ouvert = 1;
	a->app.tic_periode = 0.5;
	statut(a, "Windows est ouvert.");
	boutons(a);
}

/* 1 si le journal montre une fin normale ; sinon sa dernière ligne utile dans out */
static int
fin_normale(const char *journal, char *out, size_t n)
{
	char l[400];
	int fini = 0, echec = 0;
	FILE *f = fopen(journal, "r");

	out[0] = '\0';
	if (f == NULL)
		return 0;
	while (fgets(l, sizeof l, f) != NULL) {
		l[strcspn(l, "\n")] = '\0';
		if (strncmp(l, "NEO98 PLATINE frames=", 21) == 0)
			fini = 1;
		else if (fini && l[0] != '\0')
			echec = 1;	/* le compte rendu d'un programme arrêté par une erreur */
		if (l[0] != '\0' && strncmp(l, "NEO98 ", 6) != 0)
			snprintf(out, n, "%s", l);
	}
	fclose(f);
	return fini && !echec;
}

static void
tic(PtkApp *app, void *u)
{
	App *a = u;
	char raison[400];
	int st;

	(void)app;
	if (!a->ouvert || waitpid(a->pid, &st, WNOHANG) != a->pid)
		return;
	a->ouvert = 0;
	a->app.tic_periode = 0;
	ptk_ramasser_enfants();
	statut(a, "");
	boutons(a);
	if (WIFSIGNALED(st) || !fin_normale(a->journal, raison, sizeof raison)) {
		if (WIFSIGNALED(st))
			snprintf(raison, sizeof raison, "Neo98 s'est arrêté (signal %d).", WTERMSIG(st));
		else if (strstr(raison, "already in use") != NULL)
			snprintf(raison, sizeof raison, "Le disque de Windows est déjà utilisé par un autre programme.");
		ptk_alert(a->win, "Le programme de Windows s'est arrêté à cause d'une erreur.", raison, "OK");
	}
}

static void
ajouter(App *a)
{
	char c[PATH_MAX];

	if (!disque_valable(a->disque))
		choisir_disque(a);
	else if (ptk_ouvrir(&a->app, "exe EXE Exe", a->disque, c, sizeof c))
		ajouter_chemin(a, c);
}

static void
action(PtkWindow *w, PtkControl *c, void *u)
{
	App *a = u;

	(void)w;
	if (c == a->liste) {
		boutons(a);
		if (c->double_clic)
			ouvrir(a);
	} else if (c == a->ouvrir)
		ouvrir(a);
	else if (c == a->ajouter)
		ajouter(a);
	else if (c == a->retirer)
		retirer(a);
}

static void
depot(PtkWindow *w, const char *chemin, void *u)
{
	(void)w;
	if (chemin != NULL)
		ajouter_chemin(u, chemin);
}

static void
commande(PtkWindow *w, const char *cmd, void *u)
{
	App *a = u;

	(void)w;
	if (strcmp(cmd, "Ouvrir") == 0)
		ouvrir(a);
	else if (strcmp(cmd, "Ajouter un programme…") == 0)
		ajouter(a);
	else if (strcmp(cmd, "Disque de Windows…") == 0)
		choisir_disque(a);
	else if (strcmp(cmd, "À propos de Windows 98") == 0)
		ptk_alert(a->win, "Windows 98 dans Platine",
		    "Les programmes de Windows 98 dans une fenêtre, par Neo98, sans machine virtuelle.", "OK");
}

int
main(int argc, char **argv)
{
	static App a;
	const char *t = getenv("TMPDIR");

	(void)argc; (void)argv;
	ptk_ramasser_enfants();
	if (ptk_app_init(&a.app, "Windows 98", "app-windows98") != 0)
		return 1;
	if ((a.win = ptk_window_new(&a.app, "Windows 98", 60, 60, 420, 300)) == NULL)
		return 1;
	snprintf(a.journal, sizeof a.journal, "%s/windows98-%ld.log", t != NULL ? t : "/tmp", (long)getuid());
	ptk_window_set_taille_fixe(a.win);
	ptk_window_set_document(a.win, NULL);
	ptk_window_set_menu(a.win,
	    "Fichier|Ouvrir\t⌘O|Ajouter un programme…|-|Disque de Windows…|-|Quitter\t⌘Q\n"
	    "Aide|À propos de Windows 98");
	ptk_window_set_command(a.win, commande, &a);
	ptk_window_set_depot(a.win, depot, &a);
	ptk_control_add(a.win, PTK_STATIC, 16, 14, 388, 16, "Programmes de Windows");
	a.liste = ptk_control_add(a.win, PTK_LISTE, 16, 38, 388, 194, "");
	a.liste->ascenseur = PTK_ASCENSEUR_CASE;
	ptk_control_set_action(a.liste, action, &a);
	a.etat = ptk_control_add(a.win, PTK_STATIC, 16, 240, 388, 16, "");
	a.retirer = ptk_control_add(a.win, PTK_BUTTON, 16, 266, 90, 20, "Retirer");
	ptk_control_set_action(a.retirer, action, &a);
	a.ajouter = ptk_control_add(a.win, PTK_BUTTON, 200, 266, 100, 20, "Ajouter…");
	ptk_control_set_action(a.ajouter, action, &a);
	a.ouvrir = ptk_control_add(a.win, PTK_DEFAULT_BUTTON, 314, 266, 90, 20, "Ouvrir");
	ptk_control_set_action(a.ouvrir, action, &a);
	a.app.tic = tic;
	a.app.tic_user = &a;
	ptk_reglage_texte("windows98_disque", a.disque, sizeof a.disque, "");
	if (!disque_valable(a.disque) && !ptk_perso("Windows 98", a.disque, sizeof a.disque))
		a.disque[0] = '\0';
	actualiser(&a, NULL);
	if (ptk_instance_unique(&a.app, a.win, "wn98", NULL))
		return 0;
	ptk_window_show(a.win);
	ptk_app_run(&a.app);
	return 0;
}
