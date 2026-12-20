/*
 * programmer.h — the USB programmers and the choice of one.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */
#ifndef __PROGRAMMER_H__
#define __PROGRAMMER_H__

#include <stdbool.h>

struct flash_cmd;

struct programmer {
	const char *key;		/* -P name */
	const char *name;
	unsigned short vid, pid[3];	/* USB IDs; 0: unused */
	int (*init)(void);
	int (*shutdown)(void);
	int (*send)(unsigned int writecnt, unsigned int readcnt, const unsigned char *writearr, unsigned char *readarr);
	int (*cs)(bool low);
	bool clock;			/* the SPI clock can be set (-S) */
	/* a programmer that runs the SPI in its own firmware: sets up the
	   flash operations itself (no send/cs); returns the chip size or -1 */
	long (*flash_init)(struct flash_cmd *cmd);
	/* its I2C master, for the SigmaStar ISP (-m sigmastar) and -q; NULL: none.
	   speed: 0 20 kHz, 1 100 kHz, 2 400 kHz, 3 750 kHz. A write or a read is
	   one I2C transaction (START, address, data, STOP) of up to i2c_max
	   bytes; a read of 0 bytes only tells whether the address answers.
	   0, or -1 (also on NACK; a CH341A write does not see one). */
	int (*i2c_speed)(unsigned int speed);
	int (*i2c_write)(unsigned char addr, const unsigned char *buf, unsigned int len);
	int (*i2c_read)(unsigned char addr, unsigned char *buf, unsigned int len);
	unsigned int i2c_max;
	bool on_board;		/* the chip sits on its board: the board powers it, no lines of ours go to it */
	/* -S: the SPI clocks it takes (clock true); -1: not one of speed_list() */
	int (*set_speed)(const char *speed);
	const char *(*speed_list)(void);
	/* -m sigmastar: the bridge does not answer, or takes no command; NULL: no more to say */
	void (*isp_hint)(void);
};

extern const struct programmer *programmer;	/* the one in use */

int programmer_select(const char *name);	/* -P; -1: unknown name */
const struct programmer *programmer_chosen(void);	/* the one of -P, not open yet; NULL: auto */
const char *programmer_names(void);
/* speed: -S, or NULL. -1: none found; -2: refused (several found and no -P,
   no settable clock, or a clock it does not take); -3: the USB devices
   could not be listed, or the programmer found could not be opened or set up. Each with its message printed. */
int programmer_init(const char *speed);
int programmer_shutdown(void);

#endif /* __PROGRAMMER_H__ */
