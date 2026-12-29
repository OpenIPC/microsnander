/*
 * flipper.h — a Flipper Zero with the microsnander app as a programmer:
 * -P flipper, or -P flipper:<port> through its serial port. An I2C master
 * only, no SPI: it is for the SigmaStar ISP (-m sigmastar) and -q.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */
#ifndef __MS_FLIPPER_H__
#define __MS_FLIPPER_H__

#include <stdbool.h>

#define FLIPPER_VID	0x0483		/* the serial port of the STM32 examples: never chosen by auto */
#define FLIPPER_PID	0x5740

/* the longest transaction: what the app takes (protocol version 1) */
#define FLIPPER_I2C_MAX	64

/* -P flipper:<port>: through this serial port of the system (/dev/ttyACM0),
   not the USB device; NULL: none named. -1: not a name */
int flipper_select(const char *port);
bool flipper_serial(void);		/* it goes through a serial port: one was named */
int flipper_init(void);			/* -1 (the message printed): not opened, or not the app */
int flipper_shutdown(void);
int flipper_i2c_speed(unsigned int speed);
int flipper_i2c_write(unsigned char addr, const unsigned char *buf, unsigned int len);
int flipper_i2c_read(unsigned char addr, unsigned char *buf, unsigned int len);
void flipper_isp_hint(void);		/* the bridge did not answer: how to start it on the Flipper */

#endif /* __MS_FLIPPER_H__ */
