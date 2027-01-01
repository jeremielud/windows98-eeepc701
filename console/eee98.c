/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * eee98: what only root can do to the hardware of an Eee PC 701, and nothing
 * else. Installed setuid root, for the group wheel.
 *
 *   eee98 status            what there is, one "NAME value" a line
 *   eee98 fsb 70..100       front side bus in MHz; the processor runs at 9 times that
 *   eee98 keep-fsb          this speed at every start; "forget-fsb" ends that
 *   eee98 boot              at startup: the kept speed, if the last start with it went well
 *   eee98 brightness 0..100
 *   eee98 fan auto|30..100
 *   eee98 poweroff | reboot
 *
 * The registers of the clock chip (ICS9LPR426A, SMBus address 69h) and of the
 * embedded controller (ENE KB3310, ports 381h-383h) are those of eee.c of the
 * project eeepc-linux, Copyright (C) 2007 Andrew Tipton, GPL-2.0-or-later.
 */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <machine/sysarch.h>
#include <dev/pci/pciio.h>
#include <dev/wscons/wsconsio.h>
#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define KEPT "/var/db/win98-fsb"	/* "MHz ok", or "MHz trying" during a start */
#define MULTIPLIER 9

static int
is_701(void)
{
	char product[64] = "";
	size_t size = sizeof product - 1;

	return sysctlbyname("machdep.dmi.system-product", product, &size, NULL, 0) == 0 && strstr(product, "701") != NULL;
}

static unsigned char
inb(unsigned port)
{
	unsigned char v;

	__asm volatile("inb %w1,%0" : "=a" (v) : "Nd" (port));
	return v;
}

static void
outb(unsigned port, unsigned value)
{
	__asm volatile("outb %b0,%w1" : : "a" (value), "Nd" (port));
}

/* --- the embedded controller --- */
static unsigned char
ec_read(unsigned address)
{
	outb(0x381, address >> 8 & 0xff);
	outb(0x382, address & 0xff);
	return inb(0x383);
}

static void
ec_write(unsigned address, unsigned value)
{
	outb(0x381, address >> 8 & 0xff);
	outb(0x382, address & 0xff);
	outb(0x383, value & 0xff);
}

#define EC_TEMPERATURE	0xf451
#define EC_FAN_DUTY	0xf463
#define EC_FAN_HIGH	0xf466
#define EC_FAN_LOW	0xf467
#define EC_FAN_FLAGS	0xf4d3	/* bit 1: the controller leaves the fan alone */
#define EC_VOLTAGE	0xfc2c	/* GPIO 66h: bit 6, the higher voltage of the processor */

static int voltage(void) { return ec_read(EC_VOLTAGE) >> 6 & 1; }
static void
set_voltage(int high)
{
	unsigned char was = ec_read(EC_VOLTAGE);

	ec_write(EC_VOLTAGE, high ? was | 0x40 : was & ~0x40);
	usleep(20000);
}

/* --- the clock chip, through the SMBus of the ICH6-M --- */
static unsigned smbus;
#define ST (smbus + 0)		/* status */
#define CT (smbus + 2)		/* control */
#define DONE 0x02
#define TROUBLE 0x1c

static int
find_smbus(void)
{
	struct pciio_bdf_cfgreg r;
	int fd = open("/dev/pci0", O_RDONLY | O_CLOEXEC), ok = -1;

	if (fd == -1)
		return -1;
	memset(&r, 0, sizeof r);
	r.bus = 0; r.device = 31; r.function = 3;
	r.cfgreg.reg = 0;
	if (ioctl(fd, PCI_IOC_BDF_CFGREAD, &r) == 0 && r.cfgreg.val == 0x266a8086) {
		r.cfgreg.reg = 0x20;
		if (ioctl(fd, PCI_IOC_BDF_CFGREAD, &r) == 0 && (r.cfgreg.val & 1) && (r.cfgreg.val & 0xffe0) != 0) {
			smbus = r.cfgreg.val & 0xffe0;
			ok = 0;
		}
	}
	close(fd);
	return ok;
}

/* A block read or write at command 0. The bytes go through the 32-byte buffer
 * of the controller, so that the whole block is one transaction of the chip:
 * a program that stops half-way cannot leave the bus half-way. */
static int
block(int reading, unsigned char *data, int length)
{
	int i, status = 0;

	for (i = 0; i < 100 && (inb(ST) & 0x01); i++)
		usleep(1000);
	if (i == 100) {
		outb(ST, 0x40);
		return -1;
	}
	outb(ST, 0xbf & ~0x40);			/* the old results */
	outb(smbus + 13, inb(smbus + 13) | 0x02);	/* the buffer */
	outb(smbus + 4, 0x69 << 1 | (reading ? 1 : 0));
	outb(smbus + 3, 0);
	(void)inb(CT);				/* first byte of the buffer */
	if (!reading) {
		outb(smbus + 5, length);
		for (i = 0; i < length; i++)
			outb(smbus + 7, data[i]);
	}
	outb(CT, 0x40 | 5 << 2);		/* block, go, no interrupt */
	for (i = 0; i < 300; i++) {
		usleep(1000);
		status = inb(ST);
		if (!(status & 0x01) && (status & (DONE | TROUBLE)))
			break;
	}
	if (i == 300 || (status & TROUBLE))
		length = -1;
	else if (reading) {
		length = inb(smbus + 5);
		if (length < 1 || length > 32)
			length = -1;
		else {
			(void)inb(CT);
			for (i = 0; i < length; i++)
				data[i] = inb(smbus + 7);
		}
	}
	outb(smbus + 13, inb(smbus + 13) & ~0x02);
	outb(ST, 0xff);				/* done, and the bus is free again */
	return length;
}

/* The chip as it is; -1 when it is not the one this program knows. */
static int
read_clock(unsigned char *data, int *mhz)
{
	unsigned char again[32];
	int n = block(1, data, 0), m;

	if (n < 13)
		return -1;
	m = data[11] & 0x3f;
	if (m != 24 || data[12] < 60 || data[12] > 110)
		return -1;
	if (block(1, again, 0) != n || memcmp(again, data, (size_t)n) != 0)
		return -1;
	*mhz = data[12];
	return n;
}

static int
number(const char *name, int *value)
{
	size_t size = sizeof *value;

	return sysctlbyname(name, value, &size, NULL, 0);
}

/* The time of day must not come from a clock that follows the bus. */
static int
steady_time(void)
{
	static const char *const good[] = { "hpet0", "ACPI-Fast", "ACPI-Safe", "ichlpcib0", "i8254" };
	char now[32] = "";
	size_t size = sizeof now - 1, i;

	if (sysctlbyname("kern.timecounter.hardware", now, &size, NULL, 0) == -1)
		return -1;
	for (i = 0; i < sizeof good / sizeof good[0]; i++)
		if (strcmp(now, good[i]) == 0)
			return 0;
	for (i = 0; i < sizeof good / sizeof good[0]; i++)
		if (sysctlbyname("kern.timecounter.hardware", NULL, NULL, good[i], strlen(good[i]) + 1) == 0)
			return 0;
	return -1;
}

static void
set_fsb(int wanted)
{
	unsigned char data[32];
	int now, n, hz, base, start;

	if (wanted < 70 || wanted > 100)
		errx(1, "from 70 to 100");
	if ((n = read_clock(data, &now)) == -1)
		errx(1, "the clock chip did not answer as expected; nothing was changed");
	if (now == wanted)
		return;
	if (number("machdep.lapic_hz", &hz) == -1)
		errx(1, "this kernel cannot follow another bus speed (kernel/lapic-hz.patch)");
	if (steady_time() == -1)
		errx(1, "no clock of this machine is independent of the bus");
	base = hz;
	start = now;
	sync();
	if (wanted > 70)	/* more voltage before more speed */
		set_voltage(1);
	while (now != wanted) {
		int step = wanted - now, next, value;

		if (step > 3) step = 3;
		if (step < -3) step = -3;
		next = now + step;
		data[12] = (unsigned char)next;
		if (block(0, data, n) == -1)
			errx(1, "the clock chip refused %d MHz; it is at %d", next, now);
		now = next;
		value = (int)((long long)base * now / start);
		sysctlbyname("machdep.lapic_hz", NULL, NULL, &value, sizeof value);
		usleep(30000);
	}
	if (wanted <= 70)
		set_voltage(0);
	if (read_clock(data, &now) == -1 || now != wanted)
		errx(1, "the clock chip is not at %d MHz", wanted);
}

static int
screen(void)
{
	return open("/dev/ttyE0", O_RDWR | O_CLOEXEC | O_NONBLOCK);
}

static void
keep(const char *text, int mhz)
{
	FILE *f = fopen(KEPT, "w");

	if (f == NULL)
		err(1, KEPT);
	fprintf(f, "%d %s\n", mhz, text);
	fflush(f);
	fsync(fileno(f));
	fclose(f);
}

static void
status(int machine)
{
	struct wsdisplay_param p;
	unsigned char data[32];
	char how[16] = "";
	int fd, mhz, event, kept = 0;
	FILE *f;

	printf("MODEL %s\n", machine ? "701" : "other");
	if (machine) {
		if (read_clock(data, &mhz) != -1)
			printf("FSB %d\nCPU %d\n", mhz, mhz * MULTIPLIER);
		printf("VOLTAGE %s\n", voltage() ? "high" : "low");
		printf("TEMPERATURE %d\n", ec_read(EC_TEMPERATURE));
		printf("FAN %d\n", ec_read(EC_FAN_HIGH) << 8 | ec_read(EC_FAN_LOW));
		if (ec_read(EC_FAN_FLAGS) & 2)
			printf("FAN-FIXED %d\n", ec_read(EC_FAN_DUTY));
	}
	if ((f = fopen(KEPT, "r")) != NULL) {
		if (fscanf(f, "%d %15s", &kept, how) == 2)
			printf("KEPT %d %s\n", kept, how);
		fclose(f);
	}
	memset(&p, 0, sizeof p);
	p.param = WSDISPLAYIO_PARAM_BRIGHTNESS;
	if ((fd = screen()) != -1) {
		if (ioctl(fd, WSDISPLAYIO_GETPARAM, &p) == 0 && p.max > p.min)
			printf("BRIGHTNESS %d\n", (p.curval - p.min) * 100 / (p.max - p.min));
		close(fd);
	}
	if (number("hw.asus0.event", &event) == 0)
		printf("HOTKEY %d\n", event);
	printf("CAMERA %s\n", access("/dev/video0", F_OK) == 0 && (fd = open("/dev/video0", O_RDWR | O_CLOEXEC)) != -1 ? "yes" : "no");
}

static int
argument(const char *s, int low, int high)
{
	char *end;
	long v = strtol(s, &end, 10);

	if (*s == '\0' || *end != '\0' || v < low || v > high)
		errx(1, "a number from %d to %d", low, high);
	return (int)v;
}

int
main(int argc, char **argv)
{
	const char *what = argc > 1 ? argv[1] : "";
	int machine = is_701(), mhz, hardware;
	unsigned char data[32];

	if (geteuid() != 0)
		errx(1, "must be installed setuid root");
	/* a closed terminal or Ctrl+C must not stop it between two registers */
	signal(SIGHUP, SIG_IGN); signal(SIGINT, SIG_IGN); signal(SIGQUIT, SIG_IGN); signal(SIGTSTP, SIG_IGN); signal(SIGPIPE, SIG_IGN);
	umask(022);
	if (strcmp(what, "poweroff") == 0 && argc == 2) {
		setuid(0);
		execl("/sbin/shutdown", "shutdown", "-p", "now", (char *)NULL);
		err(1, "shutdown");
	}
	if (strcmp(what, "reboot") == 0 && argc == 2) {
		setuid(0);
		execl("/sbin/shutdown", "shutdown", "-r", "now", (char *)NULL);
		err(1, "shutdown");
	}
	if (strcmp(what, "brightness") == 0 && argc == 3) {
		struct wsdisplay_param p;
		int fd = screen(), percent = argument(argv[2], 0, 100);

		memset(&p, 0, sizeof p);
		p.param = WSDISPLAYIO_PARAM_BRIGHTNESS;
		if (fd == -1 || ioctl(fd, WSDISPLAYIO_GETPARAM, &p) == -1 || p.max <= p.min)
			errx(1, "this kernel cannot set the brightness");
		p.curval = p.min + (p.max - p.min) * (percent < 5 ? 5 : percent) / 100;	/* never black */
		if (ioctl(fd, WSDISPLAYIO_SETPARAM, &p) == -1)
			err(1, "brightness");
		return 0;
	}
	if (strcmp(what, "forget-fsb") == 0 && argc == 2)
		return unlink(KEPT) == 0 || errno == ENOENT ? 0 : 1;
	hardware = machine && find_smbus() == 0 && i386_iopl(3) == 0;
	if (strcmp(what, "status") == 0 && argc == 2) {
		status(hardware);
		return 0;
	}
	if (!hardware) {
		if (strcmp(what, "boot") == 0)
			return 0;
		errx(1, machine ? "the hardware cannot be reached" : "only on an Eee PC 701");
	}
	if (strcmp(what, "fsb") == 0 && argc == 3)
		set_fsb(argument(argv[2], 70, 100));
	else if (strcmp(what, "keep-fsb") == 0 && argc == 2) {
		if (read_clock(data, &mhz) == -1)
			errx(1, "the clock chip did not answer as expected");
		keep("ok", mhz);
	} else if (strcmp(what, "boot") == 0 && argc == 2) {
		char how[16] = "";
		FILE *f = fopen(KEPT, "r");
		int n;

		if (f == NULL)
			return 0;
		n = fscanf(f, "%d %15s", &mhz, how);
		fclose(f);
		if (n != 2 || mhz < 70 || mhz > 100 || strcmp(how, "ok") != 0) {
			warnx("the computer stopped at %d MHz last time: it stays at the speed of the BIOS", n > 0 ? mhz : 0);
			return 0;
		}
		keep("trying", mhz);	/* a start that hangs is not repeated */
		set_fsb(mhz);
		sleep(5);
		keep("ok", mhz);
	} else if (strcmp(what, "fan") == 0 && argc == 3) {
		if (strcmp(argv[2], "auto") == 0)
			ec_write(EC_FAN_FLAGS, ec_read(EC_FAN_FLAGS) & ~2);
		else {
			int duty = argument(argv[2], 30, 100);

			ec_write(EC_FAN_FLAGS, ec_read(EC_FAN_FLAGS) | 2);
			ec_write(EC_FAN_DUTY, (unsigned)duty);
		}
	} else
		errx(1, "usage: eee98 status | fsb 70-100 | keep-fsb | forget-fsb | brightness 0-100 | fan auto|30-100 | poweroff | reboot");
	return 0;
}
