/*
 * programmer.c — the USB programmers microsnander drives and the choice of one
 * (-P ch341a|ch347|ezp|auto), or a Flipper Zero as an I2C master (-P flipper,
 * -P flipper:<port> by its serial port), which is never chosen by auto. spi_controller.c talks to the chosen one.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "programmer.h"
#include "ch341a_spi.h"
#include "ch347_spi.h"
#include "ezp.h"
#include "flipper.h"
#include "usb.h"


static const struct programmer programmers[] = {
	{ "ch341a", "CH341A", 0x1a86, { 0x5512 }, ch341a_spi_init, ch341a_spi_shutdown, ch341a_spi_send_command, ch341a_cs, true,
	  NULL, ch341a_i2c_speed, ch341a_i2c_write, ch341a_i2c_read, CH341A_I2C_MAX, false, ch341a_set_speed, ch341a_speed_list },
	{ "ch347",  "CH347",  0x1a86, { 0x55db, 0x55de }, ch347_spi_init, ch347_spi_shutdown, ch347_spi_send_command, ch347_cs, true,
	  NULL, ch347_i2c_speed, ch347_i2c_write, ch347_i2c_read, CH347_I2C_MAX, false, ch347_set_speed, ch347_speed_list },
	{ "ezp",    "EZP",    0x1fc8, { 0x310b, 0x310c, 0x310d }, ezp_init, ezp_shutdown, NULL, NULL, false, ezp_flash_init },
	/* an I2C master only, with the microsnander app on it */
	{ "flipper", "Flipper Zero", FLIPPER_VID, { FLIPPER_PID }, flipper_init, flipper_shutdown, NULL, NULL, false,
	  NULL, flipper_i2c_speed, flipper_i2c_write, flipper_i2c_read, FLIPPER_I2C_MAX, false, NULL, NULL, flipper_isp_hint },
};
#define NPROG (sizeof(programmers) / sizeof(programmers[0]))

const struct programmer *programmer;
static const struct programmer *chosen;	/* -P; NULL: auto */

int programmer_select(const char *name)
{
	if (!strcasecmp(name, "auto")) {
		chosen = NULL;
		return 0;
	}
	if (!strncasecmp(name, "flipper:", 8)) {	/* flipper:<port>: its serial port */
		if (flipper_select(name + 8))
			return -1;
		name = "flipper";
	} else
		flipper_select(NULL);
	for (unsigned i = 0; i < NPROG; i++)
		if (!strcasecmp(name, programmers[i].key)) {
			chosen = &programmers[i];
			return 0;
		}
	return -1;
}

const struct programmer *programmer_chosen(void) { return chosen; }

const char *programmer_names(void) { return "ch341a, ch347, ezp, flipper[:<port>], auto"; }

/* How many of each supported programmer are plugged in (count[i] for programmers[i]);
   -1 if the USB devices could not be listed */
static int programmers_present(unsigned int count[NPROG])
{
	libusb_device **list;
	ssize_t n;

	memset(count, 0, NPROG * sizeof(count[0]));

	if (ms_usb_fd >= 0) {			/* Android: the one device the app opened */
		for (unsigned i = 0; i < NPROG; i++)
			for (unsigned p = 0; p < sizeof(programmers[i].pid) / sizeof(programmers[i].pid[0]); p++)
				if (programmers[i].pid[p] && ms_usb_vid == programmers[i].vid && ms_usb_pid == programmers[i].pid[p])
					count[i]++;
		return 0;
	}

	if (libusb_init(NULL) < 0)
		return -1;
	n = libusb_get_device_list(NULL, &list);
	for (ssize_t d = 0; d < n; d++) {
		struct libusb_device_descriptor desc;

		if (libusb_get_device_descriptor(list[d], &desc))
			continue;
		for (unsigned i = 0; i < NPROG; i++)
			for (unsigned p = 0; p < sizeof(programmers[i].pid) / sizeof(programmers[i].pid[0]); p++)
				if (programmers[i].pid[p] && desc.idVendor == programmers[i].vid && desc.idProduct == programmers[i].pid[p])
					count[i]++;
	}
	if (n >= 0)
		libusb_free_device_list(list, 1);
	libusb_exit(NULL);
	return n < 0 ? -1 : 0;
}

int programmer_init(const char *speed)
{
	unsigned int count[NPROG], kinds = 0;

	/* the Flipper Zero by its serial port: opened as it is, not looked for on USB */
	if (chosen && chosen->init == flipper_init && flipper_serial()) {
		programmer = chosen;
		goto found;
	}
	if (programmers_present(count) < 0) {
		printf("Programmer: the USB devices cannot be listed (no access to /dev/bus/usb?).\n");
		programmer = NULL;
		return -3;
	}
	/* auto takes a programmer with an SPI: an I2C master only (the Flipper
	   Zero, whose USB ID other devices have too) goes only by -P */
	for (unsigned i = 0; i < NPROG; i++)
		if (!chosen && !programmers[i].send && !programmers[i].flash_init)
			count[i] = 0;
	for (unsigned i = 0; i < NPROG; i++)
		kinds += count[i] != 0;
	programmer = chosen;
	if (programmer && !count[programmer - programmers]) {
		printf("Programmer: no %s found on USB.\n", programmer->name);
		programmer = NULL;
		return -1;
	}
	if (!programmer) {
		if (!kinds) {
			printf("Programmer: none found on USB (a CH341A, CH347 or EZP).\n");
			return -1;
		}
		if (kinds > 1) {
			printf("Several programmers are connected:");
			for (unsigned i = 0; i < NPROG; i++)
				if (count[i])
					printf(" %s", programmers[i].name);
			printf("; choose one with -P.\n\n");
			return -2;
		}
		for (unsigned i = 0; i < NPROG; i++)
			if (count[i])
				programmer = &programmers[i];
	}
	/* the drivers open the first device with a known USB ID: with two of the
	   same kind it is not known which one, so do not guess */
	if (count[programmer - programmers] > 1) {
		printf("%u %s programmers are connected; connect only one.\n\n", count[programmer - programmers], programmer->name);
		programmer = NULL;
		return -2;
	}
found:
	/* before the device is opened: it may be in use by another run */
	if (speed && (!programmer->clock || !programmer->set_speed)) {
		printf("-S sets the SPI clock of the CH341A and the CH347; the %s has a fixed one.\n\n", programmer->name);
		programmer = NULL;
		return -2;
	}
	if (speed && programmer->set_speed(speed) < 0) {
		printf("Unknown SPI speed %s for the %s; use one of: %s.\n\n", speed, programmer->name, programmer->speed_list());
		programmer = NULL;
		return -2;
	}
	if (programmer->init() < 0) {		/* the driver said why */
		programmer = NULL;
		return -3;
	}
	return 0;
}

int programmer_shutdown(void)
{
	int ret = programmer ? programmer->shutdown() : -1;

	programmer = NULL;
	return ret;
}
