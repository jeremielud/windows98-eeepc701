/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * win98 [-g gamma] [program] [options of neo98-console]: Windows 98 on the
 * console. -g sets the colours of the screen: 1 as the driver has them, more
 * is darker. "win98 -g 1.3 -" sets them and does nothing else.
 *
 * The CD images in win98/CD of the home folder (ISO, or BIN with CUE) are in
 * the drives D:, E: and so on, in the order of their names.
 *
 * Installed setuid root, because only root may open the keyboard and the
 * mouse of the console. It opens them, gives up root for good in the child
 * that runs Windows, and waits: whatever happens to Windows, the text console
 * comes back.
 */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <machine/segments.h>
#include <machine/sysarch.h>
#include <dev/wscons/wsconsio.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <unistd.h>

#include "gamma.h"

#ifndef ENGINE
#define ENGINE "/usr/local/libexec/neo98-console"
#endif

#define DISCS 6
#define REFUSED 71	/* win98 said why itself */

#ifndef HELPER
#define HELPER "/usr/local/libexec/host98"
#endif

static volatile sig_atomic_t child;

static void
forward(int sig)
{
	if (child > 0)
		kill(child, sig);
}

/* The helper of WIFI.EXE, EEEPC.EXE and CAMERA.EXE; it goes to the background by itself. */
static void
start_helper(const char *drive)
{
	char windows[16];
	pid_t pid;
	int status;

	if (access(HELPER, X_OK) == -1)
		return;
	snprintf(windows, sizeof windows, "%d", (int)getpid());	/* stays the same over exec */
	if ((pid = fork()) == 0) {
		closefrom(STDERR_FILENO + 1);
		execl(HELPER, "host98", drive, windows, (char *)NULL);
		_exit(1);
	}
	if (pid > 0)
		while (waitpid(pid, &status, 0) == -1 && errno == EINTR)
			;
}

/* The console of this login, and only if the user owns it: a login over the
 * network must not take the screen of someone else. */
static int
open_screen(void)
{
	const char *tty = ttyname(STDIN_FILENO);
	struct stat st;
	int fd;

	if (tty == NULL || strncmp(tty, "/dev/ttyE", 9) != 0) {
		if (getuid() != 0)
			errx(1, "log in on the console of the computer first");
		tty = "/dev/ttyE0";
	}
	if ((fd = open(tty, O_RDWR)) == -1)
		err(1, "%s", tty);
	if (fstat(fd, &st) == -1 || (getuid() != 0 && st.st_uid != getuid()))
		errx(1, "%s is not yours", tty);
	return fd;
}

static int
open_events(const char *path)
{
	int fd = open(path, O_RDWR | O_NONBLOCK);

	if (fd == -1)
		err(1, "%s%s", path, errno == EBUSY ? " (is X running?)" :
		    errno == EACCES ? " (win98 must be setuid root)" : "");
	return fd;
}

static int
disc(const struct dirent *d)
{
	const char *dot = strrchr(d->d_name, '.');

	return d->d_name[0] != '.' && dot != NULL &&
	    (strcasecmp(dot, ".iso") == 0 || strcasecmp(dot, ".cue") == 0);
}

static void
run(int argc, char **argv, int screen, int keyboard, int mouse)
{
	const char *home = getenv("HOME"), *given = getenv("WIN98_C");
	char drive[PATH_MAX], path[PATH_MAX], program[PATH_MAX], fds[64];
	char **args;
	union descriptor nothing;
	struct dirent **list;
	int log, n = 0, i = 1, discs, found;

	/* from here on, no root */
	if (setgid(getgid()) == -1 || setuid(getuid()) == -1)
		err(REFUSED, "giving up root");
	if (getuid() != 0 && setuid(0) != -1)
		errx(REFUSED, "root could not be given up");

	/* an empty segment, as a question to the kernel; exec takes it away */
	memset(&nothing, 0, sizeof nothing);
	if (i386_set_ldt(NLDT, &nothing, 1) == -1) {
		if (errno == EPERM)
			errx(REFUSED, "the kernel keeps segments for root; as root, once:\n"
			    "  sysctl -w machdep.user_ldt=1\n"
			    "  echo machdep.user_ldt=1 >> /etc/sysctl.conf");
		errx(REFUSED, "this kernel was built without \"options USER_LDT\", "
		    "which Windows needs");
	}

	if (home == NULL)
		home = ".";
	if (given != NULL)
		snprintf(drive, sizeof drive, "%s", given);
	else
		snprintf(drive, sizeof drive, "%s/win98/C", home);
	if (access(drive, R_OK | W_OK | X_OK) == -1)
		err(REFUSED, "drive C: of Windows 98, %s (WIN98_C names another folder)", drive);

	/* notepad -> C:\WINDOWS\NOTEPAD.EXE; a whole path stays as it is */
	/* a finished installation has IO.SYS, and its desktop; before that, Explorer fails */
	snprintf(path, sizeof path, "%s/IO.SYS", drive);
	snprintf(program, sizeof program, "C:\\WINDOWS\\%s",
	    access(path, F_OK) == 0 ? "EXPLORER.EXE" : "PROGMAN.EXE");
	if (argc > 1 && argv[1][0] != '-') {
		char *p;

		i = 2;
		if (strchr(argv[1], ':') != NULL || strchr(argv[1], '\\') != NULL)
			snprintf(program, sizeof program, "%s", argv[1]);
		else {
			snprintf(program, sizeof program, "C:\\WINDOWS\\%s%s", argv[1],
			    strchr(argv[1], '.') != NULL ? "" : ".EXE");
			for (p = program; *p != '\0'; p++)
				*p = (char)toupper((unsigned char)*p);
		}
	}
	snprintf(fds, sizeof fds, "%d,%d,%d", screen, keyboard, mouse);
	if (setenv("NEO98_CONSOLE", fds, 1) == -1 ||
	    (args = calloc((size_t)argc + 6 + 2 * DISCS, sizeof *args)) == NULL)
		err(REFUSED, NULL);
	args[n++] = (char *)"neo98-console";
	args[n++] = (char *)"--exe";
	args[n++] = program;
	args[n++] = (char *)"--drive-c";
	args[n++] = drive;
	discs = 1;
	while (i < argc) {
		if (strcmp(argv[i], "--cdrom") == 0)
			discs = 0;
		args[n++] = argv[i++];
	}
	snprintf(path, sizeof path, "%s/win98/CD", home);
	if (discs && (found = scandir(path, &list, disc, alphasort)) > 0)
		for (i = 0; i < found && i < DISCS; i++) {
			char *option;

			if (asprintf(&option, "%c=%s/%s", 'D' + i, path, list[i]->d_name) == -1)
				err(REFUSED, NULL);
			args[n++] = (char *)"--cdrom";
			args[n++] = option;
		}

	/* messages on the screen would land in the picture */
	snprintf(path, sizeof path, "%s/win98.log", home);
	if ((log = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600)) == -1)
		err(1, "%s", path);
	dup2(log, STDOUT_FILENO);
	dup2(log, STDERR_FILENO);
	if (log > STDERR_FILENO)
		close(log);
	start_helper(drive);
	execv(ENGINE, args);
	err(1, "%s", ENGINE);
}

int
main(int argc, char **argv)
{
	int screen, keyboard, mouse, status = 0, asked = 0, mode = WSDISPLAYIO_MODE_EMUL;
	double gamma = gamma_default();
	char *end;
	pid_t pid;

	/* 0, 1 and 2 must be taken, or a device would get one of them */
	while ((screen = open("/dev/null", O_RDWR)) != -1 && screen <= STDERR_FILENO)
		;
	if (screen != -1)
		close(screen);
	if (argc > 1 && strcmp(argv[1], "-g") == 0) {
		if (argc < 3 || (gamma = strtod(argv[2], &end)) < 0.3 || gamma > 4 || *end != '\0')
			errx(1, "-g takes a number from 0.3 to 4");
		asked = 1;
		argc -= 2;
		argv += 2;
	}
	screen = open_screen();
	if (gamma > 0 && gamma_set(gamma) == -1)
		warn("the colours of the screen could not be set");
	if (asked && argc > 1 && strcmp(argv[1], "-") == 0)
		return 0;
	keyboard = open_events("/dev/wskbd");
	mouse = open_events("/dev/wsmouse");

	signal(SIGINT, SIG_IGN);
	signal(SIGQUIT, SIG_IGN);
	signal(SIGTSTP, SIG_IGN);
	fflush(NULL);
	if ((pid = fork()) == -1)
		err(1, "fork");
	if (pid == 0) {
		signal(SIGINT, SIG_DFL);
		signal(SIGQUIT, SIG_DFL);
		signal(SIGTSTP, SIG_DFL);
		run(argc, argv, screen, keyboard, mouse);
	}
	child = pid;
	signal(SIGTERM, forward);
	signal(SIGHUP, forward);
	while (waitpid(pid, &status, 0) == -1 && errno == EINTR)
		;
	ioctl(screen, WSDISPLAYIO_SMODE, &mode);
	if (WIFSIGNALED(status))
		warnx("Windows stopped with signal %d, see ~/win98.log", WTERMSIG(status));
	else if (WEXITSTATUS(status) != 0 && WEXITSTATUS(status) != REFUSED)
		warnx("Windows ended with code %d, see ~/win98.log", WEXITSTATUS(status));
	return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}
