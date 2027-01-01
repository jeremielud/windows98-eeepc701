/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The colours of the screen. The Intel driver of NetBSD shows the console of
 * the Eee PC 701 much too light; the curve i^1.5, found by eye, sets it right.
 * The structures are those of drm_mode.h, which is not part of the base system.
 */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/sysctl.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct mode_card {
	uint64_t fbs, crtcs, connectors, encoders;
	uint32_t n_fbs, n_crtcs, n_connectors, n_encoders, min_w, max_w, min_h, max_h;
};
struct mode_crtc {
	uint64_t connectors;
	uint32_t n_connectors, id, fb, x, y, gamma_size, valid;
	uint32_t clock;
	uint16_t timing[10];
	uint32_t refresh, flags, type;
	char name[32];
};
struct mode_lut {
	uint32_t id, size;
	uint64_t red, green, blue;
};
#define MODE_GETRESOURCES	_IOWR('d', 0xa0, struct mode_card)
#define MODE_GETCRTC		_IOWR('d', 0xa1, struct mode_crtc)
#define MODE_SETGAMMA		_IOWR('d', 0xa5, struct mode_lut)

/* 1.5 on the Eee PC 701, 0 (leave it alone) elsewhere */
static double
gamma_default(void)
{
	char product[64] = "";
	size_t n = sizeof product - 1;

	if (sysctlbyname("machdep.dmi.system-product", product, &n, NULL, 0) == 0 &&
	    strstr(product, "701") != NULL)
		return 1.5;
	return 0;
}

/* 0, or -1 with errno */
static int
gamma_set(double gamma)
{
	struct mode_card card;
	uint16_t curve[256];
	uint32_t ids[8], i;
	int fd, done = 0, error;

	if ((fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC)) == -1)
		return -1;
	for (i = 0; i < 256; i++)
		curve[i] = (uint16_t)(pow(i / 255.0, gamma) * 65535);
	memset(&card, 0, sizeof card);
	memset(ids, 0, sizeof ids);
	card.crtcs = (uintptr_t)ids;
	card.n_crtcs = 8;
	errno = 0;
	if (ioctl(fd, MODE_GETRESOURCES, &card) == 0)
		for (i = 0; i < card.n_crtcs && i < 8; i++) {
			struct mode_crtc crtc;
			struct mode_lut lut;

			memset(&crtc, 0, sizeof crtc);
			crtc.id = ids[i];
			if (ioctl(fd, MODE_GETCRTC, &crtc) == -1 || crtc.fb == 0 ||
			    !crtc.valid || crtc.gamma_size != 256)
				continue;
			lut.id = ids[i];
			lut.size = 256;
			lut.red = lut.green = lut.blue = (uintptr_t)curve;
			if (ioctl(fd, MODE_SETGAMMA, &lut) == 0)
				done = 1;
		}
	error = errno;
	close(fd);
	errno = error != 0 ? error : ENODEV;
	return done ? 0 : -1;
}
