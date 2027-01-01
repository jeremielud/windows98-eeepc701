/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * host98 drive pid: the NetBSD side of WIFI.EXE, EEEPC.EXE and CAMERA.EXE.
 *
 * A utility writes a request to C:\WINDOWS\NAME98.REQ, this program does what
 * it asks and writes the answer to NAME98.REP. It puts the utilities on drive
 * C:, goes to the background, and ends with process pid, Windows. It runs as
 * the user, who must be in the group wheel: for wpa_supplicant(8)
 * (ctrl_interface_group), for eee98, which reaches the hardware, and for the
 * camera.
 *
 * Requests, one line "number command arguments", then "END":
 *   WIFI98    STATUS [id]   SCAN   RESULTS   CONNECT ssid-hex [password-hex]
 *             KEEP id (it worked: save it)   DROP id (it did not)
 *   EEEPC98   HW   FSB mhz   KEEP   FORGET   BRIGHTNESS percent
 *             MODE width height (for the next start)   OFF
 *   CAMERA98  VIEW (again at least every four seconds)   CLOSE
 */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/mman.h>
#include <sys/videoio.h>
#include <sys/wait.h>
#include <poll.h>
#include <time.h>
#include <net/if.h>
#include <net/if_media.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PROGRAMS "/usr/local/share/win98"
#define HARDWARE "/usr/local/libexec/eee98"

static const char *drive;

static char answer[60000];
static size_t answer_length;
static char interface[IFNAMSIZ];

static void
say(const char *format, ...)
{
	va_list ap;
	int n;

	va_start(ap, format);
	n = vsnprintf(answer + answer_length, sizeof answer - answer_length, format, ap);
	va_end(ap);
	if (n > 0 && (size_t)n < sizeof answer - answer_length)
		answer_length += (size_t)n;
}

static const char *
control_directory(void)
{
	const char *given = getenv("WIFI98_CONTROL");

	return given != NULL ? given : "/var/run/wpa_supplicant";
}

/* One command for wpa_supplicant. 0, or -1 without an answer. */
static int
ask(char *reply, size_t size, const char *format, ...)
{
	struct sockaddr_un to, from;
	struct timeval limit = { 3, 0 };
	char command[512];
	va_list ap;
	ssize_t n = -1;
	int fd, tries;

	reply[0] = '\0';
	va_start(ap, format);
	vsnprintf(command, sizeof command, format, ap);
	va_end(ap);
	memset(&to, 0, sizeof to);
	memset(&from, 0, sizeof from);
	to.sun_family = from.sun_family = AF_LOCAL;
	if (snprintf(to.sun_path, sizeof to.sun_path, "%s/%s", control_directory(), interface) >= (int)sizeof to.sun_path)
		return -1;
	snprintf(from.sun_path, sizeof from.sun_path, "/tmp/wifi98-%d", (int)getpid());
	if ((fd = socket(AF_LOCAL, SOCK_DGRAM, 0)) == -1)
		return -1;
	unlink(from.sun_path);
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
	if (bind(fd, (struct sockaddr *)&from, sizeof from) == 0 &&
	    connect(fd, (struct sockaddr *)&to, sizeof to) == 0 &&
	    send(fd, command, strlen(command), 0) != -1)
		for (tries = 0; tries < 20; tries++) {	/* "<3>..." is an event, not the answer */
			n = recv(fd, reply, size - 1, 0);
			if (n < 0 || reply[0] != '<')
				break;
		}
	close(fd);
	unlink(from.sun_path);
	memset(command, 0, sizeof command);
	reply[n > 0 ? n : 0] = '\0';
	return n > 0 ? 0 : -1;
}

/* The interface wpa_supplicant looks after. */
static int
find_interface(void)
{
	struct dirent *e;
	DIR *d = opendir(control_directory());

	interface[0] = '\0';
	if (d == NULL)
		return errno == EACCES ? EACCES : ENOENT;
	while ((e = readdir(d)) != NULL)
		if (e->d_name[0] != '.' && strncmp(e->d_name, "p2p", 3) != 0) {
			snprintf(interface, sizeof interface, "%s", e->d_name);
			break;
		}
	closedir(d);
	return interface[0] != '\0' ? 0 : ENOENT;
}

/* Is there a wireless card at all? Also the address of a cable. */
static int
look_at_interfaces(char *wireless, char *wired, size_t size)
{
	struct ifaddrs *all, *i;
	int card = 0, fd = socket(AF_INET, SOCK_DGRAM, 0);

	wireless[0] = wired[0] = '\0';
	if (getifaddrs(&all) == -1) {
		close(fd);
		return 0;
	}
	for (i = all; i != NULL; i = i->ifa_next) {
		struct ifmediareq media;
		int air;

		if (i->ifa_addr == NULL || (i->ifa_flags & IFF_LOOPBACK))
			continue;
		memset(&media, 0, sizeof media);
		snprintf(media.ifm_name, sizeof media.ifm_name, "%s", i->ifa_name);
		air = strcmp(i->ifa_name, interface) == 0 ||
		    (ioctl(fd, SIOCGIFMEDIA, &media) == 0 && IFM_TYPE(media.ifm_active) == IFM_IEEE80211);
		card |= air;
		if (i->ifa_addr->sa_family == AF_INET) {
			const struct in_addr *a = &((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr;

			if ((ntohl(a->s_addr) >> 16) != 0xa9fe)	/* 169.254: nobody gave one */
				inet_ntop(AF_INET, a, air ? wireless : wired, (socklen_t)size);
		}
	}
	freeifaddrs(all);
	close(fd);
	return card;
}

static int
digit(int c)
{
	return isdigit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int
from_hex(const char *hex, unsigned char *out, size_t size)
{
	size_t n = 0;

	for (; hex[0] != '\0'; hex += 2) {
		if (n + 1 >= size || digit(hex[0]) < 0 || digit(hex[1]) < 0)
			return -1;
		out[n++] = (unsigned char)(digit(hex[0]) << 4 | digit(hex[1]));
	}
	out[n] = '\0';
	return (int)n;
}

/* A name as wpa_supplicant prints it (\", \\, \n, \xhh), in hexadecimal. */
static void
name_to_hex(const char *s, char *out, size_t size)
{
	size_t n = 0;

	for (; *s != '\0' && *s != '\n' && n + 3 < size; s++) {
		int c = (unsigned char)*s;

		if (c == '\\' && s[1] != '\0') {
			s++;
			c = *s == 'n' ? '\n' : *s == 'r' ? '\r' : *s == 't' ? '\t' : *s == 'e' ? 27 : (unsigned char)*s;
			if (*s == 'x' && digit(s[1]) >= 0 && digit(s[2]) >= 0) {
				c = digit(s[1]) << 4 | digit(s[2]);
				s += 2;
			}
		}
		n += (size_t)snprintf(out + n, size - n, "%02x", c);
	}
	out[n] = '\0';
}

static int
field(const char *text, const char *name, char *out, size_t size)
{
	size_t l = strlen(name);

	out[0] = '\0';
	for (; text != NULL && *text != '\0'; text = strchr(text, '\n'), text = text != NULL ? text + 1 : NULL)
		if (strncmp(text, name, l) == 0 && text[l] == '=') {
			snprintf(out, size, "%.*s", (int)strcspn(text + l + 1, "\n"), text + l + 1);
			return 1;
		}
	return 0;
}

static void
status(const char *argument)
{
	char reply[4096], value[256], hex[300], air[64], cable[64];
	int missing = find_interface();
	int card = look_at_interfaces(air, cable, sizeof air);

	say("WIRED %s\n", cable[0] != '\0' ? cable : "-");
	if (missing != 0) {
		say("PROBLEM %s\n", missing == EACCES ? "rights" : card ? "supplicant" : "card");
		return;
	}
	if (ask(reply, sizeof reply, "STATUS") == -1) {
		say("PROBLEM %s\n", errno == EACCES ? "rights" : "supplicant");
		return;
	}
	field(reply, "wpa_state", value, sizeof value);
	say("STATE %s\n", value[0] != '\0' ? value : "UNKNOWN");
	if (field(reply, "ssid", value, sizeof value)) {
		name_to_hex(value, hex, sizeof hex);
		say("NAME %s\n", hex);
	}
	say("ADDRESS %s\n", air[0] != '\0' ? air : "-");
	if (argument != NULL && ask(reply, sizeof reply, "LIST_NETWORKS") == 0) {
		const char *line;
		size_t l = strlen(argument);

		for (line = reply; line != NULL; line = strchr(line, '\n'), line = line != NULL ? line + 1 : NULL)
			if (strncmp(line, argument, l) == 0 && line[l] == '\t') {
				const char *refused = strstr(line, "[TEMP-DISABLED]"), *end = strchr(line, '\n');

				if (refused != NULL && (end == NULL || refused < end))
					say("REFUSED\n");
			}
	}
}

static void
results(void)
{
	static char reply[32768];
	char *line, *rest;

	if (find_interface() != 0 || ask(reply, sizeof reply, "SCAN_RESULTS") == -1) {
		say("PROBLEM supplicant\n");
		return;
	}
	for (line = strtok_r(reply, "\n", &rest); line != NULL; line = strtok_r(NULL, "\n", &rest)) {
		char *part[5], hex[300], *p = line;
		int i;

		for (i = 0; i < 5 && p != NULL; i++) {
			part[i] = p;
			if (i < 4 && (p = strchr(p, '\t')) != NULL)
				*p++ = '\0';
		}
		if (i < 5 || strchr(part[0], ':') == NULL)
			continue;
		name_to_hex(part[4], hex, sizeof hex);
		if (hex[0] == '\0' || strncmp(hex, "00", 2) == 0)
			continue;	/* hidden */
		say("NET %s %s %s\n", part[2], strstr(part[3], "WPA") != NULL || strstr(part[3], "RSN") != NULL ?
		    (strstr(part[3], "PSK") != NULL ? "psk" : "other") :
		    strstr(part[3], "WEP") != NULL ? "other" : "open", hex);
	}
}

static int
good(const char *reply)
{
	return strncmp(reply, "OK", 2) == 0;
}

static void
connect_to(const char *name, const char *password)
{
	unsigned char clear[130], plain[130];
	char reply[256];
	int id, n, ok, i;

	if (name == NULL || from_hex(name, plain, 34) < 1 || find_interface() != 0 ||
	    ask(reply, sizeof reply, "ADD_NETWORK") == -1 || !isdigit((unsigned char)reply[0])) {
		say("FAILED\n");
		return;
	}
	id = atoi(reply);
	ok = ask(reply, sizeof reply, "SET_NETWORK %d ssid %s", id, name) == 0 && good(reply);
	ask(reply, sizeof reply, "SET_NETWORK %d scan_ssid 1", id);
	if (password != NULL) {
		n = from_hex(password, clear, sizeof clear);
		for (i = 0; i < n; i++)
			if (clear[i] < 32 || clear[i] > 126)
				n = -1;
		if (n == 64)
			ok = ok && ask(reply, sizeof reply, "SET_NETWORK %d psk %s", id, clear) == 0 && good(reply);
		else
			ok = ok && n >= 8 && n <= 63 &&
			    ask(reply, sizeof reply, "SET_NETWORK %d psk \"%s\"", id, clear) == 0 && good(reply);
		memset(clear, 0, sizeof clear);
	} else
		ok = ok && ask(reply, sizeof reply, "SET_NETWORK %d key_mgmt NONE", id) == 0 && good(reply);
	ok = ok && ask(reply, sizeof reply, "SELECT_NETWORK %d", id) == 0 && good(reply);
	if (ok)
		say("ID %d\n", id);
	else {
		ask(reply, sizeof reply, "REMOVE_NETWORK %d", id);
		ask(reply, sizeof reply, "ENABLE_NETWORK all");
		say("FAILED\n");
	}
}

/* It works: older entries of the same name go, and it is there at the next start. */
static void
keep(int id)
{
	char list[4096], mine[256], other[256], reply[256], *line, *rest;

	find_interface();
	if (ask(mine, sizeof mine, "GET_NETWORK %d ssid", id) == 0 && ask(list, sizeof list, "LIST_NETWORKS") == 0)
		for (line = strtok_r(list, "\n", &rest); line != NULL; line = strtok_r(NULL, "\n", &rest))
			if (isdigit((unsigned char)line[0]) && atoi(line) != id &&
			    ask(other, sizeof other, "GET_NETWORK %d ssid", atoi(line)) == 0 && strcmp(mine, other) == 0)
				ask(reply, sizeof reply, "REMOVE_NETWORK %d", atoi(line));
	ask(reply, sizeof reply, "ENABLE_NETWORK all");
	ask(reply, sizeof reply, "SAVE_CONFIG");
	say(good(reply) ? "SAVED\n" : "NOT-SAVED\n");
}

static void
drop(int id)
{
	char reply[256];

	find_interface();
	ask(reply, sizeof reply, "REMOVE_NETWORK %d", id);
	ask(reply, sizeof reply, "ENABLE_NETWORK all");
	ask(reply, sizeof reply, "REASSOCIATE");
	say("DROPPED\n");
}

/* eee98 with these arguments; what it prints goes into the answer. */
static void
hardware(const char *first, const char *second)
{
	char output[3000], *line;
	size_t n = 0;
	ssize_t part;
	int ends[2], status = 1;
	pid_t pid;

	if (pipe(ends) == -1)
		return;
	if ((pid = fork()) == 0) {
		dup2(ends[1], STDOUT_FILENO);
		dup2(ends[1], STDERR_FILENO);
		closefrom(STDERR_FILENO + 1);
		execl(HARDWARE, "eee98", first, second, (char *)NULL);
		_exit(127);
	}
	close(ends[1]);
	while (n < sizeof output - 1 && (part = read(ends[0], output + n, sizeof output - 1 - n)) > 0)
		n += (size_t)part;
	output[n] = '\0';
	close(ends[0]);
	if (pid > 0)
		while (waitpid(pid, &status, 0) == -1 && errno == EINTR)
			;
	if (status != 0) {
		line = strstr(output, "eee98: ");
		say("ERROR %s\n", line != NULL ? line + 7 : n ? output : "eee98");
	} else
		say("%s", output);
}

/* --- the camera --- */
#define WIDTH 320
#define HEIGHT 240
#define PICTURE (WIDTH * HEIGHT * 3)
static pid_t camera;
static time_t camera_asked;

static unsigned char
clip(int v)
{
	return (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* YUYV, of any size that is not smaller, to what Windows draws: blue, green, red, the bottom line first */
static void
convert(const unsigned char *from, int width, int height, int stride, unsigned char *to)
{
	int x, y;

	for (y = HEIGHT - 1; y >= 0; y--) {
		const unsigned char *line = from + (size_t)(y * height / HEIGHT) * (size_t)stride;

		for (x = 0; x < WIDTH; x++, to += 3) {
			int at = x * width / WIDTH, luma = 298 * (line[at * 2] - 16) + 128;
			const unsigned char *pair = line + (at & ~1) * 2;
			int u = pair[1] - 128, v = pair[3] - 128;

			to[0] = clip((luma + 516 * u) >> 8);
			to[1] = clip((luma - 100 * u - 208 * v) >> 8);
			to[2] = clip((luma + 409 * v) >> 8);
		}
	}
}

static void
publish(int fd, const unsigned char *picture, uint32_t number)
{
	uint32_t head[4] = { 0x43454545, number, WIDTH, HEIGHT };

	/* the picture first, its number after it */
	pwrite(fd, picture, PICTURE, 16 + (off_t)(number & 1) * PICTURE);
	pwrite(fd, head, sizeof head, 0);
}

static void
film(int out, int fd)
{
	static unsigned char picture[PICTURE];
	struct v4l2_format format;
	struct v4l2_requestbuffers want;
	struct { void *at; size_t size; } maps[4];
	struct timespec t;
	long long last = 0;
	uint32_t number = 0, i;
	int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

	if (fd == -1) {		/* WIN98_CAMERA=test: moving bars, without a camera */
		for (;;) {
			int x, y;

			for (y = 0; y < HEIGHT; y++)
				for (x = 0; x < WIDTH; x++) {
					unsigned bar = (unsigned)(x + (int)number * 4) / 40;
					unsigned char *p = picture + (y * WIDTH + x) * 3;

					p[0] = bar & 1 ? 255 : 0; p[1] = bar & 2 ? 255 : 0; p[2] = y < 20 ? 255 : bar & 4 ? 255 : 0;
				}
			publish(out, picture, ++number);
			usleep(100000);
		}
	}
	memset(&format, 0, sizeof format);
	format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	ioctl(fd, VIDIOC_G_FMT, &format);
	memset(&want, 0, sizeof want);
	want.count = 4; want.type = V4L2_BUF_TYPE_VIDEO_CAPTURE; want.memory = V4L2_MEMORY_MMAP;
	if (ioctl(fd, VIDIOC_REQBUFS, &want) == -1 || want.count < 2)
		_exit(1);
	if (want.count > 4)
		want.count = 4;
	for (i = 0; i < want.count; i++) {
		struct v4l2_buffer b;

		memset(&b, 0, sizeof b);
		b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE; b.memory = V4L2_MEMORY_MMAP; b.index = i;
		if (ioctl(fd, VIDIOC_QUERYBUF, &b) == -1 ||
		    (maps[i].at = mmap(NULL, b.length, PROT_READ, MAP_SHARED, fd, (off_t)b.m.offset)) == MAP_FAILED ||
		    ioctl(fd, VIDIOC_QBUF, &b) == -1)
			_exit(1);
		maps[i].size = b.length;
	}
	if (ioctl(fd, VIDIOC_STREAMON, &type) == -1)
		_exit(1);
	for (;;) {
		struct v4l2_buffer b;
		int width = (int)format.fmt.pix.width, height = (int)format.fmt.pix.height;
		int stride = format.fmt.pix.bytesperline ? (int)format.fmt.pix.bytesperline : width * 2;
		long long now;

		memset(&b, 0, sizeof b);
		b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE; b.memory = V4L2_MEMORY_MMAP;
		if (ioctl(fd, VIDIOC_DQBUF, &b) == -1) {
			if (errno == EINTR || errno == EAGAIN)
				continue;
			_exit(1);
		}
		clock_gettime(CLOCK_MONOTONIC, &t);
		now = t.tv_sec * 1000LL + t.tv_nsec / 1000000;
		/* twelve a second are enough, and the processor is slow */
		if (now - last >= 80 && b.index < want.count && (size_t)stride * (size_t)height <= maps[b.index].size &&
		    b.bytesused >= (uint32_t)(stride * height)) {
			last = now;
			convert(maps[b.index].at, width, height, stride, picture);
			publish(out, picture, ++number);
		}
		ioctl(fd, VIDIOC_QBUF, &b);
	}
}

static void
close_camera(void)
{
	char path[PATH_MAX];

	if (camera > 0) {
		kill(camera, SIGKILL);
		while (waitpid(camera, NULL, 0) == -1 && errno == EINTR)
			;
		snprintf(path, sizeof path, "%s/WINDOWS/CAMERA98.FRM", drive);
		unlink(path);
	}
	camera = 0;
}

static void
view(void)
{
	static const int sizes[][2] = { { 320, 240 }, { 640, 480 }, { 352, 288 } };
	const char *given = getenv("WIN98_CAMERA");
	char path[PATH_MAX];
	int fd = -1, out, i, found = 0;

	camera_asked = time(NULL);
	if (camera > 0 && waitpid(camera, NULL, WNOHANG) == 0) {
		say("OK\n");
		return;
	}
	camera = 0;
	if (given == NULL || strcmp(given, "test") != 0) {
		if ((fd = open(given != NULL ? given : "/dev/video0", O_RDWR | O_CLOEXEC)) == -1) {
			say("NONE %s\n", strerror(errno));
			return;
		}
		for (i = 0; i < 3 && !found; i++) {
			struct v4l2_format f;

			memset(&f, 0, sizeof f);
			f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
			f.fmt.pix.width = (uint32_t)sizes[i][0]; f.fmt.pix.height = (uint32_t)sizes[i][1];
			f.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
			found = ioctl(fd, VIDIOC_S_FMT, &f) == 0 && f.fmt.pix.pixelformat == V4L2_PIX_FMT_YUYV &&
			    f.fmt.pix.width >= 160 && f.fmt.pix.height >= 120;
		}
		if (!found) {
			close(fd);
			say("FORMAT\n");
			return;
		}
	}
	snprintf(path, sizeof path, "%s/WINDOWS/CAMERA98.FRM", drive);
	if ((out = open(path, O_RDWR | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600)) == -1) {
		if (fd != -1)
			close(fd);
		say("NONE %s\n", strerror(errno));
		return;
	}
	if ((camera = fork()) == 0)
		film(out, fd);
	close(out);
	if (fd != -1)
		close(fd);
	say("OK\n");
}

/* The size of the desktop at the next start; neo98-console reads it. */
static void
remember_mode(const char *width, const char *height)
{
	const char *home = getenv("HOME");
	char path[PATH_MAX];
	FILE *f;
	int w = atoi(width), h = atoi(height);

	if (w < 640 || w > 2048 || h < 400 || h > 1536 || home == NULL)
		return;
	snprintf(path, sizeof path, "%s/.win98-desktop", home);
	if ((f = fopen(path, "w")) != NULL) {
		fprintf(f, "%dx%d\n", w, h);
		fclose(f);
		say("OK\n");
	}
}

static void
serve(const char *name)
{
	char request_path[PATH_MAX], answer_path[PATH_MAX], request[1024], *number, *command, *first, *second, *rest;
	struct stat st;
	ssize_t n;
	int fd;

	snprintf(request_path, sizeof request_path, "%s/WINDOWS/%s98.REQ", drive, name);
	snprintf(answer_path, sizeof answer_path, "%s/WINDOWS/%s98.REP", drive, name);
	if (stat(request_path, &st) == -1 || st.st_size == 0 || (fd = open(request_path, O_RDWR | O_NOFOLLOW)) == -1)
		return;
	n = read(fd, request, sizeof request - 1);
	request[n > 0 ? n : 0] = '\0';
	if (strstr(request, "END") == NULL) {	/* still being written */
		close(fd);
		return;
	}
	ftruncate(fd, 0);	/* there may be a password in it */
	close(fd);
	number = strtok_r(request, " \r\n", &rest);
	command = strtok_r(NULL, " \r\n", &rest);
	first = strtok_r(NULL, " \r\n", &rest);
	second = strtok_r(NULL, " \r\n", &rest);
	if (number == NULL || command == NULL || first == NULL)
		return;
	if (strcmp(first, "END") == 0)
		first = second = NULL;
	else if (second != NULL && strcmp(second, "END") == 0)
		second = NULL;
	answer_length = 0;
	say("%s\n", number);
	if (strcmp(name, "EEEPC") == 0) {
		if (strcmp(command, "HW") == 0)
			hardware("status", NULL);
		else if (strcmp(command, "FSB") == 0 && first != NULL)
			hardware("fsb", first);
		else if (strcmp(command, "KEEP") == 0)
			hardware("keep-fsb", NULL);
		else if (strcmp(command, "FORGET") == 0)
			hardware("forget-fsb", NULL);
		else if (strcmp(command, "BRIGHTNESS") == 0 && first != NULL)
			hardware("brightness", first);
		else if (strcmp(command, "MODE") == 0 && first != NULL && second != NULL)
			remember_mode(first, second);
		else if (strcmp(command, "OFF") == 0)
			hardware("poweroff", NULL);
	} else if (strcmp(name, "CAMERA") == 0) {
		if (strcmp(command, "VIEW") == 0)
			view();
		else if (strcmp(command, "CLOSE") == 0)
			close_camera();
	} else if (strcmp(command, "STATUS") == 0)
		status(first);
	else if (strcmp(command, "SCAN") == 0) {
		char reply[64];

		if (find_interface() == 0)
			ask(reply, sizeof reply, "SCAN");
	} else if (strcmp(command, "RESULTS") == 0)
		results();
	else if (strcmp(command, "CONNECT") == 0)
		connect_to(first, second);
	else if (strcmp(command, "KEEP") == 0 && first != NULL)
		keep(atoi(first));
	else if (strcmp(command, "DROP") == 0 && first != NULL)
		drop(atoi(first));
	memset(request, 0, sizeof request);
	say("END\n");
	if ((fd = open(answer_path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600)) != -1) {
		write(fd, answer, answer_length);
		close(fd);
	}
}

/* A utility on drive C:, when it is not there or another one. */
static void
put_program(const char *name)
{
	static char here[262144], there[262144];
	char path[PATH_MAX];
	ssize_t a, b = -1;
	int fd;

	snprintf(path, sizeof path, PROGRAMS "/%s.EXE", name);
	if ((fd = open(path, O_RDONLY)) == -1)
		return;
	a = read(fd, here, sizeof here);
	close(fd);
	snprintf(path, sizeof path, "%s/WINDOWS/%s.EXE", drive, name);
	if ((fd = open(path, O_RDONLY)) != -1) {
		b = read(fd, there, sizeof there);
		close(fd);
	}
	if (a <= 0 || (a == b && memcmp(here, there, (size_t)a) == 0))
		return;
	if ((fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644)) != -1) {
		write(fd, here, (size_t)a);
		close(fd);
	}
}

int
main(int argc, char **argv)
{
	static const char *const names[] = { "WIFI", "EEEPC", "CAMERA" };
	static const char *const endings[] = { "REQ", "REP" };
	char path[PATH_MAX];
	pid_t windows;
	int i, k, f;

	if (argc != 3 || (windows = (pid_t)atoi(argv[2])) <= 1)
		return 2;
	drive = argv[1];
	put_program("EEEMENU");
	for (i = 0; i < 3; i++) {
		put_program(names[i]);
		for (k = 0; k < 2; k++) {	/* both are there, and empty, before Windows looks */
			snprintf(path, sizeof path, "%s/WINDOWS/%s98.%s", drive, names[i], endings[k]);
			if ((f = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600)) == -1)
				return 1;
			close(f);
		}
	}
	switch (fork()) {
	case -1:
		return 1;
	case 0:
		break;
	default:
		return 0;
	}
	signal(SIGINT, SIG_IGN);
	signal(SIGPIPE, SIG_IGN);
	while (kill(windows, 0) == 0) {
		for (i = 0; i < 3; i++)
			serve(names[i]);
		if (camera > 0 && time(NULL) - camera_asked > 5)
			close_camera();
		usleep(200000);
	}
	close_camera();
	for (i = 0; i < 3; i++)
		for (k = 0; k < 2; k++) {
			snprintf(path, sizeof path, "%s/WINDOWS/%s98.%s", drive, names[i], endings[k]);
			unlink(path);
		}
	return 0;
}
