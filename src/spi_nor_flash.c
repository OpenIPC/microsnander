/*
 * Copyright (C) 2018-2021 McMCC <mcmcc@mail.ru>
 * spi_nor_flash.c
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdbool.h>
#include <time.h>
#include "spi_controller.h"
#include "snorcmd_api.h"
#include "types.h"
#include "timer.h"

#define min(a,b) (((a)<(b))?(a):(b))

/******************************************************************************
 * SPI FLASH elementray definition and function
 ******************************************************************************/

#define FLASH_PAGESIZE			256

/* Flash opcodes. */
#define OPCODE_WREN			6	/* Write enable */
#define OPCODE_WRDI			4	/* Write disable */
#define OPCODE_RDSR			5	/* Read status register */
#define OPCODE_WRSR			1	/* Write status register */
#define OPCODE_RDSR2		0x35/* Read status register 2*/
#define OPCODE_WRSR2		0x31/* Write status register 2*/
#define OPCODE_RDSR3		0x15/* Read status register 3 */
#define OPCODE_WRSR3		0x11/* Write status register 3*/
#define OPCODE_READ			3	/* Read data bytes */
#define OPCODE_PP			2	/* Page program */
#define OPCODE_SE			0xD8	/* Sector erase */
#define OPCODE_RES			0xAB	/* Read Electronic Signature */
#define OPCODE_RDID			0x9F	/* Read JEDEC ID */

#define OPCODE_FAST_READ		0x0B	/* Fast Read */
#define OPCODE_DOR			0x3B	/* Dual Output Read */
#define OPCODE_QOR			0x6B	/* Quad Output Read */
#define OPCODE_DIOR			0xBB	/* Dual IO High Performance Read */
#define OPCODE_QIOR			0xEB	/* Quad IO High Performance Read */
#define OPCODE_READ_ID			0x90	/* Read Manufacturer and Device ID */

#define OPCODE_P4E			0x20	/* 4KB Parameter Sectore Erase */
#define OPCODE_P8E			0x40	/* 8KB Parameter Sectore Erase */
#define OPCODE_BE			0x60	/* Bulk Erase */
#define OPCODE_BE1			0xC7	/* Bulk Erase */
#define OPCODE_QPP			0x32	/* Quad Page Programing */

#define OPCODE_CLSR			0x30
#define OPCODE_RCR			0x35	/* Read Configuration Register */

#define OPCODE_AAI			0xAD	/* SST25: auto address increment word program */
#define OPCODE_ULBPR			0x98	/* SST26: global block protection unlock */

#define OPCODE_BRRD			0x16
#define OPCODE_BRWR			0x17
#define OPCODE_RDUID			0x4B	/* W25Q: read the unique ID */
#define OPCODE_RDSCUR_W			0x48	/* W25Q: read a security register */
#define OPCODE_DIE_SELECT		0xC2	/* stacked dies (W25M, GD25S): the active die, 0, 1 */
#define OPCODE_RD_DIE			0xF8	/* GD25S: read the active die */
#define OPCODE_RDSFDP			0x5A	/* read the SFDP table (JESD216) */

/* Status Register bits. */
#define SR_WIP				1	/* Write in progress */
#define SR_WEL				2	/* Write enable latch */
#define SR_BP0				4	/* Block protect 0 */
#define SR_BP1				8	/* Block protect 1 */
#define SR_BP2				0x10	/* Block protect 2 */
#define SR_EPE				0x20	/* Erase/Program error */
#define SR_SRWD				0x80	/* SR write protect */

/* what unprotect clears and checks in SR1: BP0-2 and SRP0. Bit 5 is TB or
   BP3 on some chips but an erase/program error flag on others, and TB
   alone protects nothing: it is written 0 with the rest, never checked */
#define SR1_PROTECT			(SR_BP0 | SR_BP1 | SR_BP2 | SR_SRWD)
#define SR2_SRP1			1
#define SR2_QE				2
#define SR2_R				4
#define SR2_LB1				8
#define SR2_LB2				0x10 
#define SR2_LB3				0x20
#define SR2_CMP				0x40
#define SR2_SUS				0x80

#define SR3_WPS				4
#define SR3_DRV0			0x20
#define SR3_DRV1			0x40
#define SR3_HOLD			0x80

#define snor_dbg(args...)
/* #define snor_dbg(args...) do { if (1) printf(args); } while(0) */

#define udelay(x)			usleep(x)

struct chip_info {
	char		*name;
	u8		id;
	u32		jedec_id;
	unsigned long	sector_size;
	unsigned int	n_sectors;
	char		addr4b;
	u8		dies;		/* stacked dies selected with 0xC2, each of the same size; 0: one */
};

struct chip_info *spi_chip_info;

/* the sector erase command: 0xD8 (64 KB), or what the SFDP table of a chip
   found by it gives with its sector size */
static u8 snor_erase_op = OPCODE_SE;

/* Stacked dies (W25M512JV, GD25S512MD): each die is a chip of its own, with its own
   registers and address mode; the commands go to the die selected last. */
static int snor_die = -1;			/* the selected die; -1: not known */

static unsigned long snor_die_size(void)
{
	unsigned long size = spi_chip_info->sector_size * spi_chip_info->n_sectors;

	return spi_chip_info->dies > 1 ? size / spi_chip_info->dies : size;
}

static int snor_wait_ready(int sleep_ms);
static int snor_select_die(int die);
static int snor_wait_busy(void);
static int snor_read_sr(u8 opcode, u8 *val);
static int snor_write_sr(u8 opcode, u8 *val);

extern unsigned int bsize;

/* SST25VF-type chips (maker 0xbf, device 0x25xx) without a 256-byte page
   program: 0x02 programs one byte, longer data goes with AAI word program.
   SST25VF064C has a page program and is not one of them. */
static int snor_is_sst25_aai(void)
{
	u32 dev = spi_chip_info->jedec_id >> 16;

	return spi_chip_info->id == 0xbf && (dev >> 8) == 0x25 && dev != 0x254b;
}

/* SST26-type chips (maker 0xbf, device 0x26xx): every block is locked at
   power-up until ULBPR, and the blocks at the ends are 8 KB and 32 KB, so
   they are erased in 4 KB sectors. */
static int snor_is_sst26(void)
{
	return spi_chip_info->id == 0xbf && (spi_chip_info->jedec_id >> 24) == 0x26;
}

/* the command that erases one whole sector of the chip found */
static u8 snor_sector_op(void)
{
	return snor_is_sst26() ? OPCODE_P4E : snor_erase_op;
}

int snor_block_locks(void) { return snor_is_sst26(); }	/* see snorcmd_api.h */

static int snor_is_macronix(void)
{
	return spi_chip_info->id == 0xc2;
}

int snor_sr1_macronix(void) { return snor_is_macronix(); }	/* see snorcmd_api.h */

/*
 * Set write enable latch with Write Enable command.
 * Returns negative if error occurred.
 */
static inline int snor_write_enable(void)
{
	int err = SPI_CONTROLLER_Chip_Select_Low();

	err |= SPI_CONTROLLER_Write_One_Byte(OPCODE_WREN);
	err |= SPI_CONTROLLER_Chip_Select_High();
	return err ? -1 : 0;
}

static inline int snor_write_disable(void)
{
	int err = SPI_CONTROLLER_Chip_Select_Low();

	err |= SPI_CONTROLLER_Write_One_Byte(OPCODE_WRDI);
	err |= SPI_CONTROLLER_Chip_Select_High();
	return err ? -1 : 0;
}

/* One status register write of the unprotect. A chip that does not take it
   keeps the write enable latch set: clear it, the callers send their own
   write enable right before the next erase or program. */
static int snor_unprotect_write(u8 opcode, u8 *val)
{
	int ret;

	if (snor_wait_ready(1))
		return -1;
	snor_write_enable();
	snor_write_sr(opcode, val);
	ret = snor_wait_busy();	/* the status register write takes time */
	snor_write_disable();
	return ret;
}

/* The write of registers 1 and 2 with one command: the only way for the chips
   that do not know WRSR2, as the older Winbond parts. */
static int snor_write_sr12(u8 sr1, u8 sr2)
{
	u8 d[2] = { sr1, sr2 };
	int ret;

	if (snor_wait_ready(1))
		return -1;
	snor_write_enable();
	SPI_CONTROLLER_Chip_Select_Low();
	SPI_CONTROLLER_Write_One_Byte(OPCODE_WRSR);
	ret = SPI_CONTROLLER_Write_NByte(d, 2, SPI_CONTROLLER_SPEED_SINGLE);
	if (SPI_CONTROLLER_Chip_Select_High())
		ret = -1;
	if (snor_wait_busy())
		ret = -1;
	snor_write_disable();
	return ret ? -1 : 0;
}

/*
 * Set all sectors (global) unprotected if they are protected.
 * Returns negative if error occurred.
 */
char snor_unprotect_why[200];

/* all: the -u of the user, every protection bit with SRP0 and SRP1; else
   (before an erase or a program) only what protects the data: BP, CMP,
   WPS; a register lock (SRP) does not stop those */
static int unprotect(int all)
{
	u8 sr = 0;
	/* Macronix: BP3 in bit 5 */
	const u8 sr1_mask = (all ? SR1_PROTECT : (SR_BP0 | SR_BP1 | SR_BP2)) | (snor_is_macronix() ? 0x20 : 0);
	const u8 sr2_mask = all ? (SR2_SRP1 | SR2_CMP) : SR2_CMP;

	snor_unprotect_why[0] = 0;
	if (snor_is_sst26()) {
		/* the block protection register, not the status register */
		int err = 0;

		if (snor_wait_ready(1))
			return -1;
		snor_write_enable();
		err |= SPI_CONTROLLER_Chip_Select_Low();
		err |= SPI_CONTROLLER_Write_One_Byte(OPCODE_ULBPR);
		err |= SPI_CONTROLLER_Chip_Select_High();
		if (err || snor_wait_busy()) {	/* the unlock done before the next WREN */
			printf("%s: ULBPR failed\n", __func__);
			return -1;
		}
		return 0;
	}

	if (snor_read_sr(OPCODE_RDSR, &sr) < 0) {
		printf("%s: read_sr fail: %x\n", __func__, sr);
		return -1;
	}

	/* BP0-2 and SRP0 (TB with them, it means nothing alone). Bit 6 is kept:
	   SEC on Winbond-type chips (nothing without BP), QE on Macronix-type ones */
	if (snor_is_sst25_aai() ? (sr & 0xbc) : (sr & sr1_mask)) {
		u8 was = sr;

		sr = snor_is_sst25_aai() ? 0 : sr & 0x40;
		if (snor_unprotect_write(OPCODE_WRSR, &sr) || snor_read_sr(OPCODE_RDSR, &sr) < 0)
			return -1;
		if (sr & (snor_is_sst25_aai() ? 0xbc : sr1_mask)) {
			snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
				 "status register 1 stays 0x%02x (was 0x%02x): %s", sr, was,
				 sr & SR_SRWD ? "SRP0 is set, so the WP# pin of the chip is probably low and locks the register "
						"(in a socket it should be pulled up; on a board, the WP line)" :
						"the chip does not take the write");
			printf("Unprotect: %s.\n", snor_unprotect_why);
			return -2;
		}
	}

	/* SST25-type chips have one status register (BP3 and BPL in it). On Macronix
	   chips 0x35 and 0x15 read something else, or nothing: bits there are not CMP,
	   SRP1 or WPS (MX25L12805D reads ff and 07), and they take no such write. */
	if (snor_is_sst25_aai() || snor_is_macronix())
		return 0;

	/* Status registers 2 and 3: a chip without them leaves MISO high and
	   reads 0xff, and ignores the write, which would leave the write enable
	   latch set. A real register 2 or 3 has reserved bits that read 0. */
	if (snor_read_sr(OPCODE_RDSR2, &sr) < 0) {
		printf("%s: read_sr2 fail: %x\n", __func__, sr);
		return -1;
	}

	/* only the protection bits: QE (quad enable) protects nothing, and a
	   chip set up for quad reads, or one with QE fixed at 1, needs it kept */
	if (sr != 0xff && (sr & sr2_mask)) {
		u8 was = sr;

		sr &= ~sr2_mask;
		if (snor_unprotect_write(OPCODE_WRSR2, &sr) || snor_read_sr(OPCODE_RDSR2, &sr) < 0)
			return -1;
		if (sr & sr2_mask) {		/* no WRSR2 on this chip, perhaps */
			u8 sr1 = 0;

			if (snor_read_sr(OPCODE_RDSR, &sr1) < 0 || snor_write_sr12(sr1, sr & ~sr2_mask) ||
			    snor_read_sr(OPCODE_RDSR2, &sr) < 0)
				return -1;
		}
		if (sr & sr2_mask) {
			snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
				 "status register 2 stays 0x%02x (was 0x%02x): %s", sr, was,
				 sr & SR2_SRP1 ? "SRP1 locks the registers until the chip is powered off and on" :
						 "the chip does not take the write");
			printf("Unprotect: %s.\n", snor_unprotect_why);
			return -2;
		}
	}

	if (snor_read_sr(OPCODE_RDSR3, &sr) < 0) {
		printf("%s: read_sr3 fail: %x\n", __func__, sr);
		return -1;
	}

	if (sr != 0xff && (sr & SR3_WPS)) {
		sr ^= SR3_WPS;
		if (snor_unprotect_write(OPCODE_WRSR3, &sr) || snor_read_sr(OPCODE_RDSR3, &sr) < 0)
			return -1;
		if (sr & SR3_WPS) {
			snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
				 "status register 3 stays 0x%02x: the chip does not take the write", sr);
			printf("Unprotect: %s.\n", snor_unprotect_why);
			return -2;
		}
	}

	return 0;
}


/* the write of a status register that clears QE, and the read back; 1: it stays */
static int snor_clear_qe_bit(u8 wr, u8 rd, u8 *sr, u8 qe)
{
	*sr &= ~qe;
	if (snor_unprotect_write(wr, sr) || snor_read_sr(rd, sr) < 0)
		return -1;
	return (*sr & qe) != 0;
}

/*
 * -uu: the protection as -u, then QE. It protects nothing, but with it set the
 * WP# and HOLD# pins are data lines. QE is bit 6 of status register 1 on
 * Macronix chips and bit 1 of status register 2 on the others; a chip without
 * that register or bit has nothing to clear. Returns as snor_unprotect().
 */
static int clear_qe(void)
{
	const int macronix = snor_is_macronix();
	const u8 rd = macronix ? OPCODE_RDSR : OPCODE_RDSR2;
	const u8 wr = macronix ? OPCODE_WRSR : OPCODE_WRSR2;
	const u8 qe = macronix ? 0x40 : SR2_QE;
	u8 sr = 0;
	int ret = unprotect(1);

	if (ret)
		return ret;
	if (snor_is_sst25_aai() || snor_is_sst26()) {
		printf("QE: this chip has no QE bit in its status registers.\n");
		return 0;
	}
	if (snor_read_sr(rd, &sr) < 0) {
		printf("%s: read_sr fail: %x\n", __func__, sr);
		return -1;
	}
	if (!macronix && sr == 0xff) {		/* no status register 2, as in unprotect() */
		printf("QE: this chip has no status register 2.\n");
		return 0;
	}
	if (!(sr & qe)) {
		printf("QE: already clear.\n");
		return 0;
	}
	ret = snor_clear_qe_bit(wr, rd, &sr, qe);
	if (ret < 0)
		return -1;
	if (ret && !macronix) {
		u8 sr1 = 0;

		if (snor_read_sr(OPCODE_RDSR, &sr1) < 0 || snor_write_sr12(sr1, sr & ~qe) ||
		    snor_read_sr(rd, &sr) < 0)
			return -1;
		ret = (sr & qe) != 0;
	}
	if (ret) {
		snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
			 "QE stays set (status register 0x%02x): the chip does not take the write, "
			 "or its QE is fixed at the factory", sr);
		printf("Unprotect: %s.\n", snor_unprotect_why);
		return -2;
	}
	printf("QE: cleared. A board that reads this chip in quad mode may not boot until QE is set again.\n");
	return 0;
}

/*
 * Read the status register until the write in progress bit is clear: the
 * chip is ready. The other bits (block protection, write enable latch, quad
 * enable) say nothing about it. Gives up after (sleep_ms + 1) / 2 seconds of
 * wall-clock time, whatever a status read costs over USB.
 * Returns non-zero if error.
 */
static long snor_ms_since(const struct timespec *t0)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (t.tv_sec - t0->tv_sec) * 1000L + (t.tv_nsec - t0->tv_nsec) / 1000000L;
}

static int snor_wait_ready(int sleep_ms)
{
	struct timespec t0;
	u8 sr = 0;

	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (;;) {
		if (snor_read_sr(OPCODE_RDSR, &sr) < 0) {
			printf("%s: status read failed\n", __func__);
			return -1;
		}
		if (!(sr & SR_WIP))
			return 0;
		if (snor_ms_since(&t0) > (sleep_ms + 1) * 500L)
			break;
		udelay(500);
	}
	printf("%s: the chip is still busy (status %02x)\n", __func__, sr);
	return -1;
}

/*
 * read status register
 */
static int snor_read_rg(u8 code, u8 *val)
{
	int retval;

	SPI_CONTROLLER_Chip_Select_Low();
	SPI_CONTROLLER_Write_One_Byte(code);
	retval = SPI_CONTROLLER_Read_NByte(val, 1, SPI_CONTROLLER_SPEED_SINGLE);
	SPI_CONTROLLER_Chip_Select_High();
	if (retval) {
		printf("%s: ret: %x\n", __func__, retval);
		return -1;
	}

	return 0;
}

/*
 * write status register
 */
static int snor_write_rg(u8 code, u8 *val)
{
	int retval;

	SPI_CONTROLLER_Chip_Select_Low();
	SPI_CONTROLLER_Write_One_Byte(code);
	retval = SPI_CONTROLLER_Write_NByte(val, 1, SPI_CONTROLLER_SPEED_SINGLE);
	SPI_CONTROLLER_Chip_Select_High();
	if (retval) {
		printf("%s: ret: %x\n", __func__, retval);
		return -1;
	}

	return 0;
}

static int snor_4byte_mode(int enable)
{
	int retval;

	if (snor_wait_ready(1))
		return -1;

	if (spi_chip_info->id == 0x1) /* Spansion */
	{
		u8 br_cfn;
		u8 br = enable ? 0x81 : 0;

		snor_write_rg(OPCODE_BRWR, &br);
		snor_read_rg(OPCODE_BRRD, &br_cfn);
		if (br_cfn != br) {
			printf("4B mode switch failed %s, 0x%02x, 0x%02x\n", enable ? "enable" : "disable" , br_cfn, br);
			return -1;
		}
	} else {
		u8 code = enable ? 0xb7 : 0xe9; /* B7: enter 4B, E9: exit 4B */

		/* Micron N25Q and MT25Q, W25Q256FV and XM25Q256C/512C take B7 and E9
		   only after a write enable; the other chips do not need one and
		   are not hurt by it. The latch is cleared after. */
		retval = snor_write_enable();
		retval |= SPI_CONTROLLER_Chip_Select_Low();
		retval |= SPI_CONTROLLER_Write_One_Byte(code);
		retval |= SPI_CONTROLLER_Chip_Select_High();
		if (retval) {
			printf("%s: ret: %x\n", __func__, retval);
			snor_write_disable();
			return -1;
		}
		if ((!enable) && (spi_chip_info->id == 0xef)) /* Winbond */
		{
			code = 0;
			snor_write_enable();
			snor_write_rg(0xc5, &code);
		}
		retval |= snor_write_disable();
		if (retval) {
			printf("%s: the write disable failed\n", __func__);
			return -1;
		}
		/* a held command that failed shows with the next read */
		if (snor_wait_ready(1)) {
			printf("4B mode switch failed %s: the USB transfer failed\n", enable ? "enable" : "disable");
			return -1;
		}
	}
	return 0;
}

/*
 * Erase one sector of flash memory at offset ``offset'' which is any
 * address within the sector which should be erased.
 *
 * Returns 0 if successful, non-zero otherwise.
 */
static int snor_erase_block(unsigned long offset, u8 op)
{
	int ret;

	snor_dbg("%s: offset:%x\n", __func__, offset);

	/* Wait until finished previous write command. */
	if (snor_wait_ready(950))
		return -1;

	if (spi_chip_info->addr4b && snor_4byte_mode(1)) {
		snor_4byte_mode(0);	/* B7 may have gone through */
		return -1;
	}

	/* Send write enable, then erase commands. */
	snor_write_enable();

	SPI_CONTROLLER_Chip_Select_Low();

	SPI_CONTROLLER_Write_One_Byte(op);
	if (spi_chip_info->addr4b)
		SPI_CONTROLLER_Write_One_Byte((offset >> 24) & 0xff);
	SPI_CONTROLLER_Write_One_Byte((offset >> 16) & 0xff);
	SPI_CONTROLLER_Write_One_Byte((offset >> 8) & 0xff);
	SPI_CONTROLLER_Write_One_Byte(offset & 0xff);

	SPI_CONTROLLER_Chip_Select_High();

	ret = snor_wait_ready(950);

	/* a chip left in 4-byte mode would not boot: that fails the erase */
	if (spi_chip_info->addr4b && snor_4byte_mode(0))
		ret = -1;

	return ret;
}

static int full_erase_chip(void)
{
	int ret;

	timer_start();
	/* Wait until finished previous write command. */
	if (snor_wait_ready(3))
		return -1;

	/* Unprotect first: clearing the protection ends with the write enable
	   latch cleared, so the write enable goes right before the erase. */
	if (unprotect(0) < 0) {
		timer_end();
		return -1;
	}
	snor_write_enable();

	SPI_CONTROLLER_Chip_Select_Low();
	SPI_CONTROLLER_Write_One_Byte(OPCODE_BE1);
	SPI_CONTROLLER_Chip_Select_High();

	/* up to some minutes on the big chips: give it about 17 */
	ret = snor_wait_ready(2000);
	snor_write_disable();
	timer_end();

	return ret;
}

static struct chip_info chips_data [] = {
	/* REVISIT: fill in JEDEC ids, for parts that have them */
	{ "AT25DF321",		0x1f, 0x47000000, 64 * 1024, 64,  0 },
	{ "AT26DF161",		0x1f, 0x46000000, 64 * 1024, 32,  0 },
	{ "AT26F004",          0x1f, 0x04000000, 64 * 1024, 8,  0 },
	{ "AT25DF021",         0x1f, 0x43000000, 64 * 1024, 4,  0 },
	{ "AT25DF021A",        0x1f, 0x43010000, 64 * 1024, 4,  0 },
	{ "AT25DF041A",        0x1f, 0x44010000, 64 * 1024, 8,  0 },
	{ "AT25DF081A",        0x1f, 0x45010000, 64 * 1024, 16, 0 },
	{ "AT25DL081",         0x1f, 0x45020000, 64 * 1024, 16, 0 },
	{ "AT26DF161A",        0x1f, 0x46010000, 64 * 1024, 32, 0 },
	{ "AT25DF161",         0x1f, 0x46020000, 64 * 1024, 32, 0 },
	{ "AT25DL161",         0x1f, 0x46030000, 64 * 1024, 32, 0 },
	{ "AT25DF321A",        0x1f, 0x47010000, 64 * 1024, 64, 0 },
	{ "AT25DF641",         0x1f, 0x48000000, 64 * 1024, 128,0 },
	{ "AT25FS040",         0x1f, 0x66040000, 64 * 1024, 8,  0 },
	{ "AT25SF041",         0x1f, 0x84010000, 64 * 1024, 8,  0 },
	{ "AT25SF081",         0x1f, 0x85010000, 64 * 1024, 16, 0 },
	{ "AT25DQ161",         0x1f, 0x86000000, 64 * 1024, 32, 0 },
	{ "AT25SF161",         0x1f, 0x86010000, 64 * 1024, 32, 0 },
	{ "AT25SF321",         0x1f, 0x87010000, 64 * 1024, 64, 0 },

	{ "F25L016",		0x8c, 0x21150000, 64 * 1024, 32,  0 }, //ESMT
	{ "F25L16QA",		0x8c, 0x41158c41, 64 * 1024, 32,  0 },
	{ "F25L032",		0x8c, 0x21160000, 64 * 1024, 64,  0 },
	{ "F25L32QA",		0x8c, 0x41168c41, 64 * 1024, 64,  0 },
	{ "F25L064",		0x8c, 0x21170000, 64 * 1024, 128, 0 },
	{ "F25L64QA",		0x8c, 0x41170000, 64 * 1024, 128, 0 },
	{ "F25L016A",          0x8c, 0x20150000, 64 * 1024, 32, 0 },
	{ "F25L32PA",          0x8c, 0x20160000, 64 * 1024, 64, 0 },

	{ "GD25Q16",		0xc8, 0x40150000, 64 * 1024, 32,  0 },
	{ "GD25Q32",		0xc8, 0x40160000, 64 * 1024, 64,  0 },
	{ "GD25Q64CSIG",	0xc8, 0x4017c840, 64 * 1024, 128, 0 },
	{ "GD25Q128CSIG",	0xc8, 0x4018c840, 64 * 1024, 256, 0 },
	{ "YC25Q128",		0xd8, 0x4018d840, 64 * 1024, 256, 0 },
	{ "GD25Q256CSIG",	0xc8, 0x4019c840, 64 * 1024, 512, 1 },
	{ "GD25S512MD",		0xc8, 0x40190000, 64 * 1024, 1024, 1, 2 },	/* two GD25B256D dies, the ID of one */
	{ "GD25Q20C",		0xc8, 0x40120000, 64 * 1024, 4,   0 },
	{ "GD25Q40C",		0xc8, 0x40130000, 64 * 1024, 8,   0 },
	{ "GD25Q80C",		0xc8, 0x40140000, 64 * 1024, 16,  0 },
	{ "GD25LQ80C",		0xc8, 0x60140000, 64 * 1024, 16,  0 },
	{ "GD25WD80C",		0xc8, 0x64140000, 64 * 1024, 16,  0 },
	{ "GD25WQ80E",		0xc8, 0x65140000, 64 * 1024, 16,  0 },
	{ "GD25LQ16C",		0xc8, 0x60150000, 64 * 1024, 32,  0 },
	{ "GD25WQ16E",		0xc8, 0x65150000, 64 * 1024, 32,  0 },
	{ "GD25LQ32E",		0xc8, 0x60160000, 64 * 1024, 64,  0 },
	{ "GD25WQ32E",		0xc8, 0x65160000, 64 * 1024, 64,  0 },
	{ "GD25LQ64E",		0xc8, 0x60170000, 64 * 1024, 128, 0 },
	{ "GD25LQ128D",		0xc8, 0x60180000, 64 * 1024, 256, 0 },
	{ "GD25F256F",		0xc8, 0x43190000, 64 * 1024, 512, 1 },
	{ "GD25LB256E",		0xc8, 0x6719ff00, 64 * 1024, 512, 1 },
	{ "GD25D05C",          0xc8, 0x40100000, 64 * 1024, 1,  0 },
	{ "GD25D10C",          0xc8, 0x40110000, 64 * 1024, 2,  0 },
	{ "GD25VE20C",         0xc8, 0x42120000, 64 * 1024, 4,  0 },
	{ "GD25VE40C",         0xc8, 0x42130000, 64 * 1024, 8,  0 },
	{ "GD25VQ80C",         0xc8, 0x42140000, 64 * 1024, 16, 0 },
	{ "GD25VE16C",         0xc8, 0x42150000, 64 * 1024, 32, 0 },
	{ "GD25F64F",          0xc8, 0x43170000, 64 * 1024, 128,0 },
	{ "GD25F128F",         0xc8, 0x43180000, 64 * 1024, 256,0 },
	{ "GD25LD05C",         0xc8, 0x60100000, 64 * 1024, 1,  0 },
	{ "GD25LD10C",         0xc8, 0x60110000, 64 * 1024, 2,  0 },
	{ "GD25LD20C",         0xc8, 0x60120000, 64 * 1024, 4,  0 },
	{ "GD25LD40C",         0xc8, 0x60130000, 64 * 1024, 8,  0 },
	{ "GD25LB256D",        0xc8, 0x60190000, 64 * 1024, 512,1 },
	{ "GD25LF80E",         0xc8, 0x63140000, 64 * 1024, 16, 0 },
	{ "GD25LF16E",         0xc8, 0x63150000, 64 * 1024, 32, 0 },
	{ "GD25LF32E",         0xc8, 0x63160000, 64 * 1024, 64, 0 },
	{ "GD25LF64E",         0xc8, 0x63170000, 64 * 1024, 128,0 },
	{ "GD25LF128E",        0xc8, 0x63180000, 64 * 1024, 256,0 },
	{ "GD25LF255E",        0xc8, 0x63190000, 64 * 1024, 512,1 },
	{ "GD25WD05C",         0xc8, 0x64100000, 64 * 1024, 1,  0 },
	{ "GD25WD10C",         0xc8, 0x64110000, 64 * 1024, 2,  0 },
	{ "GD25WD20C",         0xc8, 0x64120000, 64 * 1024, 4,  0 },
	{ "GD25WD40C",         0xc8, 0x64130000, 64 * 1024, 8,  0 },

	{ "MX25L1605D",		0xc2, 0x2015c220, 64 * 1024, 32,  0 },
	{ "MX25L3205D",		0xc2, 0x2016c220, 64 * 1024, 64,  0 },
	{ "MX25L6405D",		0xc2, 0x2017c220, 64 * 1024, 128, 0 },
	{ "MX25L12805D",	0xc2, 0x2018c220, 64 * 1024, 256, 0 },
	{ "MX25L25635E",	0xc2, 0x2019c220, 64 * 1024, 512, 1 },
	{ "MX25L51245G",	0xc2, 0x201ac220, 64 * 1024, 1024, 1 },
	{ "MX25L4005A",		0xc2, 0x2013c220, 64 * 1024, 8,   0 },
	{ "MX25L8005M",		0xc2, 0x2014c220, 64 * 1024, 16,  0 },
	{ "MX25U1635F",		0xc2, 0x2535c220, 64 * 1024, 32,  0 },
	{ "MX25U3235F",		0xc2, 0x2536c220, 64 * 1024, 64,  0 },
	{ "MX25U6435F",		0xc2, 0x2537c220, 64 * 1024, 128, 0 },
	{ "MX25U12835F",		0xc2, 0x2538c220, 64 * 1024, 256, 0 },
	{ "MX25U25643G",		0xc2, 0x2539c220, 64 * 1024, 512, 1 },
	{ "MX25U51245G",		0xc2, 0x253ac220, 64 * 1024, 1024, 1 },
	{ "MX25L512C",         0xc2, 0x20100000, 64 * 1024, 1,  0 },
	{ "MX25L1005",         0xc2, 0x20110000, 64 * 1024, 2,  0 },
	{ "MX25L2005",         0xc2, 0x20120000, 64 * 1024, 4,  0 },
	{ "MX25L5121E",        0xc2, 0x22100000, 64 * 1024, 1,  0 },
	{ "MX25L1021E",        0xc2, 0x22110000, 64 * 1024, 2,  0 },
	{ "MX25V8035F",        0xc2, 0x23140000, 64 * 1024, 16, 0 },
	{ "MX25V1635F",        0xc2, 0x23150000, 64 * 1024, 32, 0 },
	{ "MX25L1633E",        0xc2, 0x24150000, 64 * 1024, 32, 0 },
	{ "MX25L1635E",        0xc2, 0x25150000, 64 * 1024, 32, 0 },
	{ "MX25U5121E",        0xc2, 0x25300000, 64 * 1024, 1,  0 },
	{ "MX25U1021E",        0xc2, 0x25310000, 64 * 1024, 2,  0 },
	{ "MX25U2033E",        0xc2, 0x25320000, 64 * 1024, 4,  0 },
	{ "MX25U4032E",        0xc2, 0x25330000, 64 * 1024, 8,  0 },
	{ "MX25U8032E",        0xc2, 0x25340000, 64 * 1024, 16, 0 },
	{ "MX25V4035",         0xc2, 0x25530000, 64 * 1024, 8,  0 },
	{ "MX25V8035",         0xc2, 0x25540000, 64 * 1024, 16, 0 },
	{ "MX25L6455E",        0xc2, 0x26170000, 64 * 1024, 128,0 },
	{ "MX25L12855E",       0xc2, 0x26180000, 64 * 1024, 256,0 },
	{ "MX25R512F",         0xc2, 0x28100000, 64 * 1024, 1,  0 },
	{ "MX25R1035F",        0xc2, 0x28110000, 64 * 1024, 2,  0 },
	{ "MX25R1635F",        0xc2, 0x28150000, 64 * 1024, 32, 0 },
	{ "MX25R3235F",        0xc2, 0x28160000, 64 * 1024, 64, 0 },
	{ "MX25R6435F",        0xc2, 0x28170000, 64 * 1024, 128,0 },
	{ "MX25L3225D",        0xc2, 0x5e160000, 64 * 1024, 64, 0 },
	{ "MX25L3255E",        0xc2, 0x9e160000, 64 * 1024, 64, 0 },

	{ "FL016AIF",		0x01, 0x02140000, 64 * 1024, 32,  0 },
	{ "FL064AIF",		0x01, 0x02160000, 64 * 1024, 128, 0 },
	{ "S25FL032P",		0x01, 0x02154D00, 64 * 1024, 64,  0 },
	{ "S25FL064P",		0x01, 0x02164D00, 64 * 1024, 128, 0 },
	{ "S25FL128P",		0x01, 0x20180301, 64 * 1024, 256, 0 },
	{ "S25FL129P",		0x01, 0x20184D01, 64 * 1024, 256, 0 },
	{ "S25FL256S",		0x01, 0x02194D01, 64 * 1024, 512, 1 },
	{ "S25FL116K",		0x01, 0x40150140, 64 * 1024, 32,  0 },
	{ "S25FL132K",		0x01, 0x40160140, 64 * 1024, 64,  0 },
	{ "S25FL164K",		0x01, 0x40170140, 64 * 1024, 128, 0 },
	{ "S25FL512S",		0x01, 0x02204d00, 256 * 1024, 256, 1 },
	{ "S25FL004A",         0x01, 0x02120000, 64 * 1024, 8,  0 },
	{ "S25FL008A",         0x01, 0x02130000, 64 * 1024, 16, 0 },
	{ "S25FL204K",         0x01, 0x40130000, 64 * 1024, 8,  0 },
	{ "S25FL208K",         0x01, 0x40140000, 64 * 1024, 16, 0 },
	{ "S25FL064L",         0x01, 0x60170000, 64 * 1024, 128,0 },
	{ "S25FL128L",         0x01, 0x60180000, 64 * 1024, 256,0 },
	{ "S25FL256L",         0x01, 0x60190000, 64 * 1024, 512,1 },

	{ "EN25F16",		0x1c, 0x31151c31, 64 * 1024, 32,  0 },
	{ "EN25Q16",		0x1c, 0x30151c30, 64 * 1024, 32,  0 },
	{ "EN25QH16",		0x1c, 0x70151c70, 64 * 1024, 32,  0 },
	{ "EN25Q32B",		0x1c, 0x30161c30, 64 * 1024, 64,  0 },
	{ "EN25F32",		0x1c, 0x31161c31, 64 * 1024, 64,  0 },
	{ "EN25F64",		0x1c, 0x20171c20, 64 * 1024, 128, 0 },
	{ "EN25Q64",		0x1c, 0x30171c30, 64 * 1024, 128, 0 },
	{ "EN25QA64A",		0x1c, 0x60170000, 64 * 1024, 128, 0 },
	{ "EN25QH64A",		0x1c, 0x70171c70, 64 * 1024, 128, 0 },
	{ "EN25Q128",		0x1c, 0x30181c30, 64 * 1024, 256, 0 },
	{ "EN25QA128A",		0x1c, 0x60180000, 64 * 1024, 256, 0 },
	{ "EN25QH128A",		0x1c, 0x70181c70, 64 * 1024, 256, 0 },
	{ "GM25Q64A",		0x1c, 0x40171c40, 64 * 1024, 128, 0 },
	{ "GM25Q128A",		0x1c, 0x40181c40, 64 * 1024, 256, 0 },
	{ "EN25XQ128A",		0x1c, 0x71181c71, 64 * 1024, 256, 0 },
	{ "EN25Q256",		0x1c, 0x70191c70, 64 * 1024, 512, 1 },
	{ "EN25P20",           0x1c, 0x20120000, 64 * 1024, 4,  0 },
	{ "EN25P40",           0x1c, 0x20130000, 64 * 1024, 8,  0 },
	{ "EN25P80",           0x1c, 0x20140000, 64 * 1024, 16, 0 },
	{ "EN25P16",           0x1c, 0x20150000, 64 * 1024, 32, 0 },
	{ "EN25P32",           0x1c, 0x20160000, 64 * 1024, 64, 0 },
	{ "EN25Q40",           0x1c, 0x30130000, 64 * 1024, 8,  0 },
	{ "EN25Q80",           0x1c, 0x30140000, 64 * 1024, 16, 0 },
	{ "EN25F10",           0x1c, 0x31110000, 64 * 1024, 2,  0 },
	{ "EN25F20",           0x1c, 0x31120000, 64 * 1024, 4,  0 },
	{ "EN25F40",           0x1c, 0x31130000, 64 * 1024, 8,  0 },
	{ "EN25F80",           0x1c, 0x31140000, 64 * 1024, 16, 0 },
	{ "EN25S10",           0x1c, 0x38110000, 64 * 1024, 2,  0 },
	{ "EN25S20",           0x1c, 0x38120000, 64 * 1024, 4,  0 },
	{ "EN25S40",           0x1c, 0x38130000, 64 * 1024, 8,  0 },
	{ "EN25S80",           0x1c, 0x38140000, 64 * 1024, 16, 0 },
	{ "EN25S16",           0x1c, 0x38150000, 64 * 1024, 32, 0 },
	{ "EN25S32",           0x1c, 0x38160000, 64 * 1024, 64, 0 },
	{ "EN25S64",           0x1c, 0x38170000, 64 * 1024, 128,0 },
	{ "EN25QE16A",         0x1c, 0x41150000, 64 * 1024, 32, 0 },
	{ "EN25QE32A",         0x1c, 0x41160000, 64 * 1024, 64, 0 },
	{ "EN25SE16A",         0x1c, 0x48150000, 64 * 1024, 32, 0 },
	{ "EN25SE32A",         0x1c, 0x48160000, 64 * 1024, 64, 0 },
	{ "EN25QA32",          0x1c, 0x60160000, 64 * 1024, 64, 0 },
	{ "EN25QH32",          0x1c, 0x70160000, 64 * 1024, 64, 0 },
	{ "EN25QX128A",        0x1c, 0x71170000, 64 * 1024, 128,0 },

	{ "W25X05",		0xef, 0x30100000, 64 * 1024, 1,   0 },
	{ "W25X10",		0xef, 0x30110000, 64 * 1024, 2,   0 },
	{ "W25X20",		0xef, 0x30120000, 64 * 1024, 4,   0 },
	{ "W25X40",		0xef, 0x30130000, 64 * 1024, 8,   0 },
	{ "W25X80",		0xef, 0x30140000, 64 * 1024, 16,  0 },
	{ "W25X16",		0xef, 0x30150000, 64 * 1024, 32,  0 },
	{ "W25X32VS",		0xef, 0x30160000, 64 * 1024, 64,  0 },
	{ "W25X64",		0xef, 0x30170000, 64 * 1024, 128, 0 },
	{ "W25Q20CL",		0xef, 0x40120000, 64 * 1024, 4,   0 },
	{ "W25Q20BW",		0xef, 0x50120000, 64 * 1024, 4,   0 },
	{ "W25Q20EW",		0xef, 0x60120000, 64 * 1024, 4,   0 },
	{ "W25Q80BW",		0xef, 0x50140000, 64 * 1024, 16,  0 },
	{ "W25Q80BL",		0xef, 0x40140000, 64 * 1024, 16,  0 },
	{ "W25Q16JQ",		0xef, 0x40150000, 64 * 1024, 32,  0 },
	{ "W25Q16JM",		0xef, 0x70150000, 64 * 1024, 32,  0 },
	{ "W25Q32BV",		0xef, 0x40160000, 64 * 1024, 64,  0 },
	{ "W25Q32DW",		0xef, 0x60160000, 64 * 1024, 64,  0 },
	{ "W25Q64BV",		0xef, 0x40170000, 64 * 1024, 128, 0 },
	{ "W25Q64DW",		0xef, 0x60170000, 64 * 1024, 128, 0 },
	{ "W25Q128BV",		0xef, 0x40180000, 64 * 1024, 256, 0 },
	{ "W25Q128FW",		0xef, 0x60180000, 64 * 1024, 256, 0 },
	{ "W25Q256FV",		0xef, 0x40190000, 64 * 1024, 512, 1 },
	{ "W25M512JV",		0xef, 0x71190000, 64 * 1024, 1024, 1, 2 },	/* two W25Q256JV dies */
	{ "W25Q32JWIM",		0xef, 0x80160000, 64 * 1024, 64,  0 },
	{ "W25Q64JVIM",		0xef, 0x70170000, 64 * 1024, 128, 0 },
	{ "W25Q64JWIM",		0xef, 0x80170000, 64 * 1024, 128, 0 },
	{ "W25Q256JW",		0xef, 0x60190000, 64 * 1024, 512, 1 },
	{ "W25Q256JWIM",		0xef, 0x80190000, 64 * 1024, 512, 1 },
	{ "W25Q512JV",		0xef, 0x40200000, 64 * 1024, 1024, 1 },
	{ "W25Q512JVIM",		0xef, 0x70200000, 64 * 1024, 1024, 1 },
	{ "W25Q512NW",		0xef, 0x60200000, 64 * 1024, 1024, 1 },
	{ "W25Q512NWIM",		0xef, 0x80200000, 64 * 1024, 1024, 1 },
	{ "W25P80",            0xef, 0x20140000, 64 * 1024, 16, 0 },
	{ "W25P16",            0xef, 0x20150000, 64 * 1024, 32, 0 },
	{ "W25P32",            0xef, 0x20160000, 64 * 1024, 64, 0 },
	{ "W25Q40",            0xef, 0x40130000, 64 * 1024, 8,  0 },
	{ "W25Q40BW",          0xef, 0x50130000, 64 * 1024, 8,  0 },
	{ "W25Q10EW",          0xef, 0x60110000, 64 * 1024, 2,  0 },
	{ "W25Q40EW",          0xef, 0x60130000, 64 * 1024, 8,  0 },
	{ "W25Q80EW",          0xef, 0x60140000, 64 * 1024, 16, 0 },
	{ "W25Q16DW",          0xef, 0x60150000, 64 * 1024, 32, 0 },
	{ "W25Q32JV-M",        0xef, 0x70160000, 64 * 1024, 64, 0 },
	{ "W25Q128JV-M",       0xef, 0x70180000, 64 * 1024, 256,0 },
	{ "W25Q256JV-M",       0xef, 0x70190000, 64 * 1024, 512,1 },
	{ "W25Q128JW-M",       0xef, 0x80180000, 64 * 1024, 256,0 },

	{ "M25P016",		0x20, 0x20150000, 64 * 1024, 32,  0 },
	{ "N25Q032A13",		0x20, 0xba161000, 64 * 1024, 64,  0 },
	{ "N25Q064A13",		0x20, 0xba171000, 64 * 1024, 128, 0 },
	{ "M25P128",		0x20, 0x20180000, 64 * 1024, 256, 0 },
	{ "N25Q128A13",		0x20, 0xba181000, 64 * 1024, 256, 0 },
	{ "XM25QH32B",		0x20, 0x40160000, 64 * 1024, 64,  0 },
	{ "XM25QH32A",		0x20, 0x70160000, 64 * 1024, 64,  0 },
	{ "XM25QH64A",		0x20, 0x70170000, 64 * 1024, 128, 0 },
	{ "XM25QH128A",		0x20, 0x70182070, 64 * 1024, 256, 0 },
	{ "XM25QH64C",		0x20, 0x40170000, 64 * 1024, 128, 0 },
	{ "XM25QH128C",		0x20, 0x40182070, 64 * 1024, 256, 0 },
	{ "N25Q256A13",		0x20, 0xba191000, 64 * 1024, 512, 1 },
	{ "MT25QL512AB",	0x20, 0xba201044, 64 * 1024, 1024, 1 },
	{ "M25P05",		0x20, 0x20100000, 64 * 1024, 1,   0 },
	{ "M25P10",		0x20, 0x20110000, 64 * 1024, 2,   0 },
	{ "M25P20",		0x20, 0x20120000, 64 * 1024, 4,   0 },
	{ "M25P40",		0x20, 0x20130000, 64 * 1024, 8,   0 },
	{ "M25P80",		0x20, 0x20140000, 64 * 1024, 16,  0 },
	{ "M25P32",		0x20, 0x20160000, 64 * 1024, 64,  0 },
	{ "M25P64",		0x20, 0x20170000, 64 * 1024, 128, 0 },
	{ "N25Q016A11",		0x20, 0xbb151000, 64 * 1024, 32,  0 },
	{ "N25Q032A11",		0x20, 0xbb161000, 64 * 1024, 64,  0 },
	{ "N25Q064A11",		0x20, 0xbb171000, 64 * 1024, 128, 0 },
	{ "N25Q128A11",		0x20, 0xbb181000, 64 * 1024, 256, 0 },
	{ "MT25QU256AB",		0x20, 0xbb191000, 64 * 1024, 512, 1 },
	{ "MT25QU512AB",		0x20, 0xbb201044, 64 * 1024, 1024, 1 },
	{ "XM25QH10B",		0x20, 0x40110000, 64 * 1024, 2,   0 },
	{ "XM25QH20B",		0x20, 0x40120000, 64 * 1024, 4,   0 },
	{ "XM25QU41B",		0x20, 0x50130000, 64 * 1024, 8,   0 },
	{ "XM25QH40B",		0x20, 0x40130000, 64 * 1024, 8,   0 },
	{ "XM25QU80B",		0x20, 0x50140000, 64 * 1024, 16,  0 },
	{ "XM25QH80B",		0x20, 0x40140000, 64 * 1024, 16,  0 },
	{ "XM25QU16B",		0x20, 0x50150000, 64 * 1024, 32,  0 },
	{ "XM25QH16C",		0x20, 0x40150000, 64 * 1024, 32,  0 },
	{ "XM25QW16C",		0x20, 0x42150000, 64 * 1024, 32,  0 },
	{ "XM25QW32C",		0x20, 0x42160000, 64 * 1024, 64,  0 },
	{ "XM25LU32C",		0x20, 0x50160000, 64 * 1024, 64,  0 },
	{ "XM25LU64C",		0x20, 0x41170000, 64 * 1024, 128, 0 },
	{ "XM25QW64C",		0x20, 0x42170000, 64 * 1024, 128, 0 },
	{ "XM25LU128C",		0x20, 0x41180000, 64 * 1024, 256, 0 },
	{ "XM25QW128C",		0x20, 0x42180000, 64 * 1024, 256, 0 },
	{ "XM25QH256C",		0x20, 0x40190000, 64 * 1024, 512, 1 },
	{ "XM25QU256C",		0x20, 0x41190000, 64 * 1024, 512, 1 },
	{ "XM25QW256C",		0x20, 0x42190000, 64 * 1024, 512, 1 },
	{ "XM25QH512C",		0x20, 0x40200000, 64 * 1024, 1024, 1 },
	{ "XM25QU512C",		0x20, 0x41200000, 64 * 1024, 1024, 1 },
	{ "XM25QW512C",		0x20, 0x42200000, 64 * 1024, 1024, 1 },
	{ "XM25QH64B",         0x20, 0x60170000, 64 * 1024, 128,0 },
	{ "XM25QH128B",        0x20, 0x60180000, 64 * 1024, 256,0 },
	{ "M25PX80",           0x20, 0x71140000, 64 * 1024, 16, 0 },
	{ "M25PX16",           0x20, 0x71150000, 64 * 1024, 32, 0 },
	{ "M25PX32",           0x20, 0x71160000, 64 * 1024, 64, 0 },
	{ "M25PX64",           0x20, 0x71170000, 64 * 1024, 128,0 },
	{ "M25PE20",           0x20, 0x80120000, 64 * 1024, 4,  0 },
	{ "M25PE80",           0x20, 0x80140000, 64 * 1024, 16, 0 },
	{ "M25PE16",           0x20, 0x80150000, 64 * 1024, 32, 0 },

	{ "ZB25VQ16",		0x5e, 0x40150000, 64 * 1024, 32,  0 },
	{ "ZB25VQ32",		0x5e, 0x40160000, 64 * 1024, 64,  0 },
	{ "ZB25VQ64",		0x5e, 0x40170000, 64 * 1024, 128, 0 },
	{ "ZB25VQ128",		0x5e, 0x40180000, 64 * 1024, 256, 0 },
	{ "ZB25VQ32D",		0x5e, 0x80160000, 64 * 1024, 64,  0 },
	{ "ZB25LQ16",		0x5e, 0x50150000, 64 * 1024, 32,  0 },
	{ "ZB25LQ32",		0x5e, 0x50160000, 64 * 1024, 64,  0 },
	{ "ZB25LQ64",		0x5e, 0x50170000, 64 * 1024, 128, 0 },
	{ "ZB25LQ128",		0x5e, 0x50180000, 64 * 1024, 256, 0 },

	{ "BY25Q16BS",		0x68, 0x40150000, 64 * 1024, 32,  0 },
	{ "BY25Q32BS",		0x68, 0x40160000, 64 * 1024, 64,  0 },
	{ "BY25Q64AS",		0x68, 0x40170000, 64 * 1024, 128, 0 },
	{ "BY25Q128AS",		0x68, 0x40180000, 64 * 1024, 256, 0 },
	{ "BY25D05AS",		0x68, 0x40100000, 64 * 1024, 1,   0 },
	{ "BY25D10AS",		0x68, 0x40110000, 64 * 1024, 2,   0 },
	{ "BY25D20AS",		0x68, 0x40120000, 64 * 1024, 4,   0 },
	{ "BY25D40AS",		0x68, 0x40130000, 64 * 1024, 8,   0 },
	{ "BY25Q40BL",		0x68, 0x10130000, 64 * 1024, 8,   0 },
	{ "BY25Q40BL",		0x68, 0x60130000, 64 * 1024, 8,   0 },
	{ "BY25Q80BS",		0x68, 0x40140000, 64 * 1024, 16,  0 },
	{ "BY25Q16BL",		0x68, 0x10150000, 64 * 1024, 32,  0 },
	{ "BY25Q32AL",		0x68, 0x60160000, 64 * 1024, 64,  0 },
	{ "BY25Q64AL",		0x68, 0x60170000, 64 * 1024, 128, 0 },
	{ "BY25Q128EL",		0x68, 0x60180000, 64 * 1024, 256, 0 },
	{ "BY25Q256ES",		0x68, 0x40190000, 64 * 1024, 512, 1 },

	{ "XT25F16B",		0x0b, 0x40150000, 64 * 1024, 32,  0 },
	{ "XT25F32B",		0x0b, 0x40160000, 64 * 1024, 64,  0 },
	{ "XT25F64B",		0x0b, 0x40170000, 64 * 1024, 128, 0 },
	{ "XT25F128B",		0x0b, 0x40180000, 64 * 1024, 256, 0 },
	{ "XT25F04D",		0x0b, 0x40130000, 64 * 1024, 8,   0 },
	{ "XT25F08B",		0x0b, 0x40140000, 64 * 1024, 16,  0 },
	{ "XT25F08D",		0x0b, 0x60140000, 64 * 1024, 16,  0 },
	{ "XT25Q16D",		0x0b, 0x60150000, 64 * 1024, 32,  0 },
	{ "XT25Q64D",		0x0b, 0x60170000, 64 * 1024, 128, 0 },
	{ "XT25Q32F",		0x0b, 0x60160000, 64 * 1024, 64,  0 },
	{ "XT25Q128D",		0x0b, 0x60180000, 64 * 1024, 256, 0 },
	{ "XT25Q256F",		0x0b, 0x60190000, 64 * 1024, 512, 1 },
	{ "XT25W512B",		0x0b, 0x651a0000, 64 * 1024, 1024, 1 },
	{ "XT25F02E",          0x0b, 0x40120000, 64 * 1024, 4,  0 },

	{ "PM25LQ016",		0x7f, 0x9d450000, 64 * 1024, 32,  0 },
	{ "PM25LQ032",		0x7f, 0x9d460000, 64 * 1024, 64,  0 },
	{ "PM25LQ064",		0x7f, 0x9d470000, 64 * 1024, 128, 0 },
	{ "PM25LQ128",		0x7f, 0x9d480000, 64 * 1024, 256, 0 },
	{ "IS25LD020",         0x7f, 0x9d220000, 64 * 1024, 4,  0 },

	{ "IC25LP016",		0x9d, 0x60150000, 64 * 1024, 32,  0 },
	{ "IC25LP032",		0x9d, 0x60160000, 64 * 1024, 64,  0 },
	{ "IC25LP064",		0x9d, 0x60170000, 64 * 1024, 128, 0 },
	{ "IC25LP128",		0x9d, 0x60180000, 64 * 1024, 256, 0 },
	{ "IS25LQ010",		0x9d, 0x40110000, 64 * 1024, 2,   0 },
	{ "IS25LQ020",		0x9d, 0x40120000, 64 * 1024, 4,   0 },
	{ "IS25WP040D",		0x9d, 0x70130000, 64 * 1024, 8,   0 },
	{ "IS25LP080D",		0x9d, 0x60140000, 64 * 1024, 16,  0 },
	{ "IS25WP080D",		0x9d, 0x70140000, 64 * 1024, 16,  0 },
	{ "IS25WP016D",		0x9d, 0x70150000, 64 * 1024, 32,  0 },
	{ "IS25WP032D",		0x9d, 0x70160000, 64 * 1024, 64,  0 },
	{ "IS25WP064D",		0x9d, 0x70170000, 64 * 1024, 128, 0 },
	{ "IS25WP128F",		0x9d, 0x70180000, 64 * 1024, 256, 0 },
	{ "IS25LP256D",		0x9d, 0x60190000, 64 * 1024, 512, 1 },
	{ "IS25WP256D",		0x9d, 0x70190000, 64 * 1024, 512, 1 },
	{ "IS25LP512M",		0x9d, 0x601a0000, 64 * 1024, 1024, 1 },
	{ "IS25WP512M",		0x9d, 0x701a0000, 64 * 1024, 1024, 1 },
	{ "IS25WQ020",         0x9d, 0x11520000, 64 * 1024, 4,  0 },
	{ "IS25WQ040",         0x9d, 0x12530000, 64 * 1024, 8,  0 },
	{ "IS25LQ016C",        0x9d, 0x14450000, 64 * 1024, 32, 0 },
	{ "IS25LP040EB",       0x9d, 0x40130000, 64 * 1024, 8,  0 },

	{ "FM25Q16",		0xa1, 0x40150000, 64 * 1024, 32,  0 },
	{ "FM25Q32",		0xa1, 0x40160000, 64 * 1024, 64,  0 },
	{ "FM25Q64",		0xa1, 0x40170000, 64 * 1024, 128, 0 },
	{ "FM25Q128",		0xa1, 0x40180000, 64 * 1024, 256, 0 },
	{ "FM25W16",		0xa1, 0x28150000, 64 * 1024, 32,  0 },
	{ "FM25W32",		0xa1, 0x28160000, 64 * 1024, 64,  0 },
	{ "FM25W64",		0xa1, 0x28170000, 64 * 1024, 128, 0 },
	{ "FM25W128",		0xa1, 0x28180000, 64 * 1024, 256, 0 },
	{ "FM25W04",		0xa1, 0x28130000, 64 * 1024, 8,   0 },
	{ "FM25Q04",		0xa1, 0x40130000, 64 * 1024, 8,   0 },
	{ "FM25Q08",		0xa1, 0x40140000, 64 * 1024, 16,  0 },

	{ "FM25Q16A",		0xf8, 0x32150000, 64 * 1024, 32,  0 },
	{ "FM25Q32A",		0xf8, 0x32160000, 64 * 1024, 64,  0 },
	{ "FM25Q64A",		0xf8, 0x32170000, 64 * 1024, 128, 0 },
	{ "FM25Q128A",		0xf8, 0x32180000, 64 * 1024, 256, 0 },
	{ "FM25Q04A",		0xf8, 0x32130000, 64 * 1024, 8,   0 },
	{ "FM25M04A",		0xf8, 0x42130000, 64 * 1024, 8,   0 },
	{ "FM25Q08A",		0xf8, 0x32140000, 64 * 1024, 16,  0 },
	{ "FM25M08A",		0xf8, 0x42140000, 64 * 1024, 16,  0 },
	{ "FM25M16A",		0xf8, 0x42150000, 64 * 1024, 32,  0 },
	{ "FM25M32B",		0xf8, 0x42160000, 64 * 1024, 64,  0 },
	{ "FM25M64A",		0xf8, 0x42170000, 64 * 1024, 128, 0 },
	{ "FM25M4AA",          0xf8, 0x42180000, 64 * 1024, 256,0 },
	{ "FM25M64C",          0xf8, 0x43170000, 64 * 1024, 128,0 },

	{ "PN25F16",		0xe0, 0x40150000, 64 * 1024, 32,  0 },
	{ "PN25F32",		0xe0, 0x40160000, 64 * 1024, 64,  0 },
	{ "PN25F64",		0xe0, 0x40170000, 64 * 1024, 128, 0 },
	{ "PN25F128",		0xe0, 0x40180000, 64 * 1024, 256, 0 },

	{ "P25Q16H",		0x85, 0x60150000, 64 * 1024, 32,  0 },
	{ "P25Q32H",		0x85, 0x60160000, 64 * 1024, 64,  0 },
	{ "P25Q64H",		0x85, 0x60170000, 64 * 1024, 128, 0 },
	{ "P25Q128H",		0x85, 0x60180000, 64 * 1024, 256, 0 },
	{ "PY25Q128HA",		0x85, 0x20180000, 64 * 1024, 256, 0 },
	{ "P25D05H",		0x85, 0x60100000, 64 * 1024, 1,   0 },
	{ "P25D10H",		0x85, 0x60110000, 64 * 1024, 2,   0 },
	{ "P25D20H",		0x85, 0x60120000, 64 * 1024, 4,   0 },
	{ "P25D40H",		0x85, 0x60130000, 64 * 1024, 8,   0 },
	{ "P25D80H",		0x85, 0x60140000, 64 * 1024, 16,  0 },
	{ "PY25Q64HA",		0x85, 0x20170000, 64 * 1024, 128, 0 },
	{ "PY25Q32HB",		0x85, 0x20160000, 64 * 1024, 64,  0 },
	{ "PY25F256LD",		0x85, 0x63190000, 64 * 1024, 512, 1 },
	{ "PY25F512LD",		0x85, 0x631a0000, 64 * 1024, 1024, 1 },

	{ "SK25P32",		0x25, 0x60162560, 64 * 1024, 64,  0 },
	{ "SK25P64",		0x25, 0x60172560, 64 * 1024, 128, 0 },
	{ "SK25P128",		0x25, 0x60182560, 64 * 1024, 256, 0 },

	{ "NM25Q64E",		0x52, 0x22170000, 64 * 1024, 128, 0 },
	{ "NM25Q128E",		0x52, 0x21180000, 64 * 1024, 256, 0 },
	{ "NM25L256F",		0x52, 0x10190000, 64 * 1024, 512, 1 },
	{ "A25L10PU",		0x37, 0x20110000, 64 * 1024, 2,   0 },
	{ "A25L20PU",		0x37, 0x20120000, 64 * 1024, 4,   0 },
	{ "A25L040",		0x37, 0x30130000, 64 * 1024, 8,   0 },
	{ "A25LQ080",		0x37, 0x40140000, 64 * 1024, 16,  0 },
	{ "A25L080",		0x37, 0x30140000, 64 * 1024, 16,  0 },
	{ "A25LQ16",		0x37, 0x40150000, 64 * 1024, 32,  0 },
	{ "A25LQ32",		0x37, 0x40160000, 64 * 1024, 64,  0 },
	{ "A25L032",		0x37, 0x30160000, 64 * 1024, 64,  0 },
	{ "A25LQ64",		0x37, 0x40170000, 64 * 1024, 128, 0 },
	{ "ES25P10",		0x4a, 0x20110000, 64 * 1024, 2,   0 },
	{ "ES25P20",		0x4a, 0x20120000, 64 * 1024, 4,   0 },
	{ "ES25P40",		0x4a, 0x20130000, 64 * 1024, 8,   0 },
	{ "ES25P80",		0x4a, 0x20140000, 64 * 1024, 16,  0 },
	{ "ES25P16",		0x4a, 0x20150000, 64 * 1024, 32,  0 },
	{ "ES25P32",		0x4a, 0x20160000, 64 * 1024, 64,  0 },
	{ "ES25M40A",		0x4a, 0x32130000, 64 * 1024, 8,   0 },
	{ "ES25M80A",		0x4a, 0x32140000, 64 * 1024, 16,  0 },
	{ "ES25M16A",		0x4a, 0x32150000, 64 * 1024, 32,  0 },
	{ "DQ25Q64AS",		0x54, 0x40170000, 64 * 1024, 128, 0 },
	{ "DQ25Q128AL",		0x54, 0x60180000, 64 * 1024, 256, 0 },
	{ "MD25D20",		0x51, 0x40120000, 64 * 1024, 4,   0 },
	{ "MD25D40",		0x51, 0x40130000, 64 * 1024, 8,   0 },
	{ "LE25U20AMB",		0x62, 0x06120000, 64 * 1024, 4,   0 },
	{ "LE25U40CMC",		0x62, 0x06130000, 64 * 1024, 8,   0 },
	{ "SST25WF020A",       0x62, 0x16120000, 64 * 1024, 4,  0 },
	{ "SST25WF040B",       0x62, 0x16130000, 64 * 1024, 8,  0 },
	{ "SST25WF080B",       0x62, 0x16140000, 64 * 1024, 16, 0 },
	{ "ZD25Q16A",		0xba, 0x40150000, 64 * 1024, 32,  0 },
	{ "ZD25Q32A",		0xba, 0x40160000, 64 * 1024, 64,  0 },
	{ "ZD25Q64A",		0xba, 0x40170000, 64 * 1024, 128, 0 },
	{ "ZD25Q128A",		0xba, 0x40180000, 64 * 1024, 256, 0 },
	{ "ZD25Q16B",		0xba, 0x32150000, 64 * 1024, 32,  0 },
	{ "ZD25Q32B",		0xba, 0x32160000, 64 * 1024, 64,  0 },
	{ "ZD25Q64B",		0xba, 0x32170000, 64 * 1024, 128, 0 },
	{ "ZD25Q128B",		0xba, 0x32180000, 64 * 1024, 256, 0 },
	{ "PCT25VF020B",		0xbf, 0x258c0000, 64 * 1024, 4,   0 },
	{ "PCT25VF040B",		0xbf, 0x258d0000, 64 * 1024, 8,   0 },
	{ "PCT25VF080B",		0xbf, 0x258e0000, 64 * 1024, 16,  0 },
	{ "PCT25VF016B",		0xbf, 0x25410000, 64 * 1024, 32,  0 },
	{ "PCT25VF032B",		0xbf, 0x254a0000, 64 * 1024, 64,  0 },
	{ "PCT25VF064C",		0xbf, 0x254b0000, 64 * 1024, 128, 0 },
	{ "PCT26VF016",		0xbf, 0x26010000, 4 * 1024, 512,  0 },
	{ "PCT26VF032",		0xbf, 0x26020000, 4 * 1024, 1024, 0 },
	{ "SST25WF512",        0xbf, 0x25010000, 64 * 1024, 1,  0 },
	{ "SST25WF010",        0xbf, 0x25020000, 64 * 1024, 2,  0 },
	{ "SST25WF020",        0xbf, 0x25030000, 64 * 1024, 4,  0 },
	{ "SST25WF040",        0xbf, 0x25040000, 64 * 1024, 8,  0 },
	{ "SST25WF080",        0xbf, 0x25050000, 64 * 1024, 16, 0 },
	{ "SST26VF016B",       0xbf, 0x26410000, 4 * 1024, 512, 0 },
	{ "SST26VF064B",       0xbf, 0x26430000, 4 * 1024, 2048, 0 },
	{ "ZD25Q16C",		0xba, 0x60150000, 64 * 1024, 32,  0 },
	{ "ZD25Q32C",		0xba, 0x60160000, 64 * 1024, 64,  0 },
	{ "ZD25Q64C",		0xba, 0x60170000, 64 * 1024, 128, 0 },
	{ "ZD25Q128C",		0xba, 0x60180000, 64 * 1024, 256, 0 },

	{ "QB25F160S33B",      0x89, 0x89110000, 64 * 1024, 32, 0 },
	{ "QB25F320S33B",      0x89, 0x89120000, 64 * 1024, 64, 0 },
	{ "QB25F640S33B",      0x89, 0x89130000, 64 * 1024, 128,0 },
	{ "DS25M4AB",          0xe5, 0x42180000, 64 * 1024, 256,0 },
};

/*
 * read SPI flash device ID
 */
static int snor_read_devid(u8 *rxbuf, int n_rx)
{
	int retval = 0;

	SPI_CONTROLLER_Chip_Select_Low();
	SPI_CONTROLLER_Write_One_Byte(OPCODE_RDID);

	retval = SPI_CONTROLLER_Read_NByte(rxbuf, n_rx, SPI_CONTROLLER_SPEED_SINGLE);
	/* a failure of a held command comes with CS high */
	if (SPI_CONTROLLER_Chip_Select_High())
		retval = -1;
	if (retval) {
		printf("%s: ret: %x\n", __func__, retval);
		return retval;
	}

	return 0;
}

/*
 * read status register
 */
static int snor_read_sr(u8 opcode, u8 *val)
{
	int retval = 0;

	SPI_CONTROLLER_Chip_Select_Low();
	SPI_CONTROLLER_Write_One_Byte(opcode);

	retval = SPI_CONTROLLER_Read_NByte(val, 1, SPI_CONTROLLER_SPEED_SINGLE);
	SPI_CONTROLLER_Chip_Select_High();
	if (retval) {
		printf("%s: ret: %x\n", __func__, retval);
		return retval;
	}

	return 0;
}

/*
 * write status register
 */
static int snor_write_sr(u8 opcode, u8 *val)
{
	int retval = 0;

	SPI_CONTROLLER_Chip_Select_Low();
	SPI_CONTROLLER_Write_One_Byte(opcode);

	retval = SPI_CONTROLLER_Write_NByte(val, 1, SPI_CONTROLLER_SPEED_SINGLE);
	SPI_CONTROLLER_Chip_Select_High();
	if (retval) {
		printf("%s: ret: %x\n", __func__, retval);
		return retval;
	}
	return 0;
}

static int snor_read_sfdp(u32 addr, u8 *buf, int len)
{
	int err = SPI_CONTROLLER_Chip_Select_Low();

	err |= SPI_CONTROLLER_Write_One_Byte(OPCODE_RDSFDP);
	err |= SPI_CONTROLLER_Write_One_Byte((addr >> 16) & 0xff);
	err |= SPI_CONTROLLER_Write_One_Byte((addr >> 8) & 0xff);
	err |= SPI_CONTROLLER_Write_One_Byte(addr & 0xff);
	err |= SPI_CONTROLLER_Write_One_Byte(0xff);	/* dummy byte */
	err |= SPI_CONTROLLER_Read_NByte(buf, len, SPI_CONTROLLER_SPEED_SINGLE);
	err |= SPI_CONTROLLER_Chip_Select_High();
	return err ? -1 : 0;
}

/* The basic flash parameter table of the SFDP (JESD216) into p (its first
   16 words at most); its length in words, or 0 when the chip has none */
static u32 sfdp_basic(u8 p[64])
{
	u8 h[16];
	u32 n, ptr;

	if (snor_read_sfdp(0, h, sizeof(h)) || memcmp(h, "SFDP", 4))
		return 0;
	/* the first parameter header is that of the basic table: ID FF00, version 1.x */
	if (h[8] != 0x00 || h[15] != 0xff || h[10] != 1)
		return 0;
	n = h[11];			/* its length in 32-bit words */
	if (n < 9)
		return 0;
	if (n > 16)
		n = 16;
	ptr = h[12] | (h[13] << 8) | (h[14] << 16);
	if (snor_read_sfdp(ptr, p, n * 4))
		return 0;
	return n;
}

/* 1: the SFDP lists a sector map table (ID FF81): sectors of more than one size */
static int sfdp_sector_map(void)
{
	u8 h[8 + 8 * 8];
	int n;

	if (snor_read_sfdp(0, h, 8) || memcmp(h, "SFDP", 4))
		return 0;
	n = h[6] + 1;			/* parameter headers */
	if (n > 8)
		n = 8;
	if (snor_read_sfdp(8, h + 8, 8 * n))
		return 1;		/* not known: as if it had one */
	for (int i = 0; i < n; i++)
		if (h[8 + 8 * i] == 0x81 && h[8 + 8 * i + 7] == 0xff)
			return 1;
	return 0;
}

/* The erase commands of 4 KB and 32 KB that the SFDP table lists (words 8
   and 9: up to four types, size 2^N and command); 0: not listed */
static u8 snor_op_4k, snor_op_32k;

static void sfdp_small_erase(const u8 p[64])
{
	for (int i = 0; i < 4; i++) {
		u8 e = p[28 + 2 * i], c = p[29 + 2 * i];

		if (!c)
			continue;
		if (e == 12 && !snor_op_4k)
			snor_op_4k = c;
		if (e == 15 && !snor_op_32k)
			snor_op_32k = c;
	}
}

static const char *snor_kb(unsigned long n, char *out, size_t size)
{
	if (n >= (1UL << 20) && !(n & ((1UL << 20) - 1)))
		snprintf(out, size, "%lu MB", n >> 20);
	else
		snprintf(out, size, "%lu KB", n >> 10);
	return out;
}

/* A chip whose ID is not in the table: its size, sector erase and address mode
   from its own SFDP table (JESD216), the basic flash parameters. NULL when it
   has none or they do not fit. */
static struct chip_info *chip_sfdp(const u8 id[5])
{
	char sz[16];
	static struct chip_info info;
	static char name[24];
	u8 p[64];
	u32 dw[16], n, i, enter = 0, leave = 0;
	unsigned long long size;
	int best = -1;
	u8 op = 0;

	if (!(n = sfdp_basic(p)))
		return NULL;
	for (i = 0; i < n; i++)
		dw[i] = p[4 * i] | (p[4 * i + 1] << 8) | (p[4 * i + 2] << 16) | ((u32)p[4 * i + 3] << 24);

	/* word 2: the size in bits, as N - 1 or as 2^N */
	if (dw[1] & 0x80000000) {
		u32 e = dw[1] & 0x7fffffff;

		if (e < 19 || e > 31)
			return NULL;
		size = 1ULL << (e - 3);
	} else
		size = ((unsigned long long)dw[1] + 1) / 8;
	if (size < 64 * 1024 || size > 256ULL << 20)
		return NULL;

	/* words 8 and 9: up to four erase types, size 2^N and command; the
	   64 KB one (0xD8 if there are two), else the largest below it */
	for (i = 0; i < 4; i++) {
		u8 e = p[28 + 2 * i], c = p[29 + 2 * i];

		if (e < 12 || e > 16 || !c)
			continue;
		if ((int)e > best || ((int)e == best && c == OPCODE_SE)) {
			best = e;
			op = c;
		}
	}
	if (best < 0)
		return NULL;

	/* word 1, bits 18:17: 4-byte addresses only; this driver sends 3 address
	   bytes out of the 4-byte mode, whatever the size */
	if (((dw[0] >> 17) & 3) == 2) {
		printf("SFDP: the chip takes 4-byte addresses only, which this program does not send.\n");
		return NULL;
	}
	info.addr4b = size > 16 << 20;
	if (info.addr4b) {
		/* word 16: how to enter the 4-byte mode, B7 (bit 24) or a write enable
		   then B7 (bit 25), and how to leave it, E9 (bit 14) or a write enable
		   then E9 (bit 15): what this driver sends. A chip left in that mode
		   would not boot. */
		if (n >= 16) {
			enter = dw[15] >> 24;
			leave = (dw[15] >> 14) & 0x3ff;
		}
		if (!(enter & 0x03) || !(leave & 0x03)) {
			printf("SFDP: %llu MB, but no B7 and E9 for the 4-byte mode: only the first 16 MB.\n", size >> 20);
			size = 16 << 20;
			info.addr4b = 0;
		}
	}

	snprintf(name, sizeof(name), "SFDP-%02X%02X%02X", id[0], id[1], id[2]);
	info.name = name;
	info.id = id[0];
	info.jedec_id = (u32)(id[1] << 24) | (id[2] << 16) | (id[3] << 8) | id[4];
	info.sector_size = 1UL << best;
	info.n_sectors = size >> best;
	info.dies = 0;
	snor_erase_op = op;
	printf("Chip:       %s, SPI NOR, %s (ID %02x %02x %02x), not in the chip list: the size is from "
	       "its SFDP table\n", name, snor_kb(size, sz, sizeof(sz)), id[0], id[1], id[2]);
	verbose("SFDP: sector erase %lu KB (%02Xh)%s\n", info.sector_size >> 10, op,
		info.addr4b ? ", 4-byte addresses" : "");
	return &info;
}

/* Die die selected (C2h), then what the chip tells as its active die (F8h);
   -1: the transfer failed */
static int snor_active_die(u8 die)
{
	u8 got = 0xff;
	int err = SPI_CONTROLLER_Chip_Select_Low();

	err |= SPI_CONTROLLER_Write_One_Byte(OPCODE_DIE_SELECT);
	err |= SPI_CONTROLLER_Write_One_Byte(die);
	err |= SPI_CONTROLLER_Chip_Select_High();
	err |= SPI_CONTROLLER_Chip_Select_Low();
	err |= SPI_CONTROLLER_Write_One_Byte(OPCODE_RD_DIE);
	err |= SPI_CONTROLLER_Read_NByte(&got, 1, SPI_CONTROLLER_SPEED_SINGLE);
	err |= SPI_CONTROLLER_Chip_Select_High();
	return err ? -1 : got;
}

/* A chip of stacked dies with the ID of a single one: the GD25S512MD, two
   GD25B256D dies, answers C8 40 19 as the GD25Q256C. Only a chip of two dies
   takes the die select (C2h) and tells the active die (F8h); a single die
   ignores both, and its data line reads the same byte for any die. The
   entry of the dies, or one; die 0 is selected again. NULL when that is not
   sure: a failed transfer, or die 1 answered and die 0 then did not, so the
   chip may be left on die 1, where the entry of one die would never go back. */
static struct chip_info *snor_stacked(struct chip_info *one)
{
	for (unsigned i = 0; i < sizeof(chips_data) / sizeof(chips_data[0]); i++) {
		struct chip_info *e = &chips_data[i];

		if (e != one && e->dies > 1 && e->id == one->id && (e->jedec_id >> 16) == (one->jedec_id >> 16)) {
			int d1 = snor_active_die(1), d0 = snor_active_die(0);

			if (d1 < 0 || d0 < 0) {
				printf("The die select of %s failed on USB.\n", e->name);
				return NULL;
			}
			if (d1 != 1)
				return one;
			if (d0 != 0) {
				printf("%s: die 1 answered, but die 0 could not be selected again (F8h: %02x).\n", e->name, d0);
				return NULL;
			}
			return e;
		}
	}
	return one;
}

struct chip_info *chip_prob(void)
{
	struct chip_info *info = NULL, *match = NULL;
	u8 buf[5];
	u32 jedec, jedec_strip, weight;
	char sz[16];
	int i;

	snor_erase_op = OPCODE_SE;
	snor_op_4k = snor_op_32k = 0;
	memset(buf, 0, sizeof(buf));
	if (snor_read_devid(buf, 5)) {
		printf("Chip:       the ID read failed on USB.\n");
		return NULL;
	}
	jedec = (u32)((u32)(buf[1] << 24) | ((u32)buf[2] << 16) | ((u32)buf[3] <<8) | (u32)buf[4]);
	jedec_strip = jedec & 0xffff0000;

	verbose("SPI NOR probe: ID %02x %02x %02x %02x %02x\n", buf[0], buf[1], buf[2], buf[3], buf[4]);

	// FIXME, assign default as AT25D
	weight = 0xffffffff;
	match = &chips_data[0];
	for (i = 0; i < sizeof(chips_data)/sizeof(chips_data[0]); i++) {
		info = &chips_data[i];
		if (info->id == buf[0]) {
			if ((info->jedec_id == jedec) || ((info->jedec_id & 0xffff0000) == jedec_strip)) {
				u8 sr,sr2,sr3=0;

				if (info->dies < 2 && !(info = snor_stacked(info)))
					return NULL;
				snor_read_sr(OPCODE_RDSR, &sr);

				printf("Chip:       %s, SPI NOR, %s (ID %02x %02x %02x)\n", info->name,
				       snor_kb(info->sector_size * info->n_sectors, sz, sizeof(sz)), buf[0], buf[1], buf[2]);
				if (info->id == 0xc2) {	/* Macronix: one status register */
					verbose("Status register: %02x\n", sr);
					return info;
				}
				snor_read_sr(OPCODE_RDSR2, &sr2);
				snor_read_sr(OPCODE_RDSR3, &sr3);
				verbose("Status registers: %02x %02x %02x\n", sr, sr2, sr3);
				return info;
			}

			if (weight > (info->jedec_id ^ jedec)) {
				weight = info->jedec_id ^ jedec;
				match = info;
			}
		}
	}
	/* not in the table: the chip may still describe itself */
	if (!(buf[0] == buf[1] && buf[1] == buf[2] && (buf[0] == 0xff || buf[0] == 0x00)) &&
	    (match = chip_sfdp(buf)) != NULL)
		return match;
	/* the same byte three times is the data line, not a chip */
	if (buf[0] == buf[1] && buf[1] == buf[2] && (buf[0] == 0xff || buf[0] == 0x00))
		printf("Chip:       none found (ID %02x %02x %02x): %s\n", buf[0], buf[1], buf[2], buf[0] ?
		       "no chip answers, the data line stays high. Check the clip or the socket and pin 1, "
		       "the chip's power and voltage; on a board, keep its SoC off the bus (in reset or unpowered)" :
		       "the data line stays low. The chip may have no power, the clip may be the wrong way round, "
		       "or something on the board holds the line");
	else
		printf("Chip:       not in the chip list (ID %02x %02x %02x), and it has no usable SFDP table; "
		       "-L lists the chips\n", buf[0], buf[1], buf[2]);
	match = NULL; /* Not support JEDEC calculate info */

	return match;
}

/* The table entry for a JEDEC ID that a programmer read itself (one that
   does the SPI in its own firmware): the name, or NULL. */
const char *snor_lookup(const unsigned char id[3], unsigned long *size, unsigned long *sector, int *addr4b)
{
	u32 dev = ((u32)id[1] << 24) | ((u32)id[2] << 16);

	for (unsigned i = 0; i < sizeof(chips_data) / sizeof(chips_data[0]); i++) {
		const struct chip_info *info = &chips_data[i];

		if (info->id == id[0] && (info->jedec_id & 0xffff0000) == dev) {
			*size = info->sector_size * info->n_sectors;
			*sector = info->sector_size;
			*addr4b = info->addr4b;
			return info->name;
		}
	}
	return NULL;
}

/* Status registers 1, 2 and 3 of the chip found by snor_init(); on a chip of
   several dies, those of the die that holds addr (each die has its own) */
int snor_read_status_at(unsigned long addr, unsigned char sr[3])
{
	int ret = 0;

	if (snor_select_die(spi_chip_info->dies > 1 ? addr / snor_die_size() : 0) < 0 ||
	    snor_read_sr(OPCODE_RDSR, &sr[0]) < 0 || snor_read_sr(OPCODE_RDSR2, &sr[1]) < 0 ||
	    snor_read_sr(OPCODE_RDSR3, &sr[2]) < 0)
		ret = -1;
	if (snor_select_die(0) < 0)
		ret = -1;
	return ret;
}

int snor_read_status(unsigned char sr[3])
{
	return snor_read_status_at(0, sr);
}

/* Winbond W25Q, and the W25M of W25Q dies: the protection table, the unique
   ID (4Bh) and the security registers (48h) of their datasheets */
static int snor_is_w25q(void)
{
	u8 type = spi_chip_info->jedec_id >> 24;

	/* 40h, 70h: 3 V; 50h, 60h, 80h: 1.8 V; 71h: W25M */
	return spi_chip_info->id == 0xef && (type == 0x40 || type == 0x50 || type == 0x60 ||
					      type == 0x70 || type == 0x71 || type == 0x80);
}

/* The read-only part of a W25Q die from its status registers: the tables of
   the datasheets. Up to 16 MB: BP2-0 in bits 4:2, TB in bit 5, SEC (4 KB
   steps) in bit 6; from 32 MB: BP3-0 in bits 5:2, TB in bit 6. BP 1 is one
   64 KB block, or more where the BP values are too few to reach the whole
   chip in steps that double (with 3 bits: the size / 64 from 8 MB up); each
   BP step doubles it. CMP in register 2 protects the rest instead. 0: decoded into *from, *len (len 0:
   none); -1: a setting the tables do not have. */
static int w25q_protected(const u8 sr[3], unsigned long size, unsigned long *from, unsigned long *len)
{
	const int bits4 = size >= (32UL << 20);
	const unsigned bp_max = bits4 ? 15 : 7;
	unsigned bp = bits4 ? (sr[0] >> 2) & 0x0f : (sr[0] >> 2) & 0x07;
	int tb = bits4 ? (sr[0] >> 6) & 1 : (sr[0] >> 5) & 1;
	int sec = !bits4 && (sr[0] & 0x40);
	int cmp = sr[1] != 0xff && (sr[1] & SR2_CMP);
	unsigned long part;

	if (!bp)
		part = 0;
	else if (bp == bp_max && !bits4)
		part = size;
	else if (sec) {
		if (bp > 5)
			return -1;
		part = 4096UL << (bp > 4 ? 3 : bp - 1);
	} else {
		/* blocks of 64 KB, with BP slots for all but none and all */
		unsigned long min = 64 * 1024;
		unsigned slots = bits4 ? 14 : 6, need = 0;

		while ((64UL * 1024 << need) < size)
			need++;
		if (need > slots)
			min <<= need - slots;
		part = bp - 1 >= 31 ? size : min << (bp - 1);
		if (part > size)
			part = size;
	}
	if (cmp)
		part = size - part;
	/* CMP=0: the part at the top (TB=0) or the bottom; CMP=1: the rest, at
	   the other end */
	*len = part;
	*from = (tb ^ cmp) || !part ? 0 : size - part;
	return 0;
}

/* A W25Q takes 4Bh and 48h with 3 address bytes only out of the 4-byte
   address mode (in it they have one byte more): a chip over 16 MB is taken
   out of it first. */
static int w25q_cmd(int die, u8 code, unsigned long addr, int dummy, u8 *buf, unsigned long len)
{
	u8 c[8];
	int n = 0, err = 0;

	if (snor_select_die(die) < 0 || snor_wait_ready(1) ||
	    (spi_chip_info->addr4b && snor_4byte_mode(0) < 0)) {
		snor_select_die(0);
		return -1;
	}
	c[n++] = code;
	c[n++] = addr >> 16;
	c[n++] = addr >> 8;
	c[n++] = addr;
	while (dummy-- > 0)
		c[n++] = 0;
	err |= SPI_CONTROLLER_Chip_Select_Low();
	err |= SPI_CONTROLLER_Write_NByte(c, n, SPI_CONTROLLER_SPEED_SINGLE);
	err |= SPI_CONTROLLER_Read_NByte(buf, len, SPI_CONTROLLER_SPEED_SINGLE);
	err |= SPI_CONTROLLER_Chip_Select_High();
	if (snor_select_die(0) < 0)
		err = -1;
	return err ? -1 : 0;
}

/* 4Bh and four dummy bytes (the first three take the place of an address),
   then the 64-bit ID */
static int snor_read_uid(int die, u8 uid[8])
{
	return w25q_cmd(die, OPCODE_RDUID, 0, 1, uid, 8);
}

/* -O: the three 256-byte security registers of each die (W25Q only), into
   buf of snor_security_size() bytes. 0; -1: the read failed; -2: the chip
   has none that the program knows. */
long snor_security_size(void)
{
	unsigned dies = spi_chip_info->dies > 1 ? spi_chip_info->dies : 1;

	return snor_is_w25q() ? dies * 3 * 256L : 0;
}

int snor_read_security(unsigned char *buf)
{
	unsigned dies = spi_chip_info->dies > 1 ? spi_chip_info->dies : 1;

	if (!snor_is_w25q())
		return -2;
	for (unsigned d = 0; d < dies; d++)
		for (unsigned r = 1; r <= 3; r++) {
			if (ms_stop)
				return -1;
			/* register r at 0x00r000, a dummy byte before the data */
			if (w25q_cmd(d, OPCODE_RDSCUR_W, r << 12, 1, buf + (d * 3 + r - 1) * 256, 256) < 0)
				return -1;
		}
	return 0;
}

/* -i: what of the chip is read-only, and its unique ID where the datasheet
   gives one; a line each */
int snor_info(void)
{
	const unsigned dies = spi_chip_info->dies > 1 ? spi_chip_info->dies : 1;
	const unsigned long dsize = snor_die_size();
	char a[32];

	if (snor_is_sst26()) {
		printf("Protection: every block is locked at power-up; -u, an erase or a write unlocks them.\n");
		return 0;
	}
	for (unsigned d = 0; d < dies; d++) {
		u8 sr[3];
		unsigned long from, len;
		char die[16] = "";
		/* bits 2-5 hold BP0-BP3 on most chips, bit 6 BP3 or BP4 on some (Micron,
		   GigaDevice); on Macronix bit 6 is QE */
		u8 bp_mask = snor_is_sst25_aai() ? 0x3c : snor_is_macronix() ? 0x3c : 0x7c;

		if (dies > 1)
			snprintf(die, sizeof(die), " (die %u)", d);
		if (snor_read_status_at(d * dsize, sr) < 0) {
			printf("Protection%s: the status registers did not come back.\n", die);
			return -1;
		}
		/* the tables of the datasheets from 1 MB up; the smaller W25Q have steps of their own */
		if (snor_is_w25q() && dsize >= (1UL << 20)) {
			if (sr[2] != 0xff && (sr[2] & SR3_WPS))
				printf("Protection%s: individual block locks are on (WPS = 1); which blocks are locked "
				       "is not read; -u clears WPS.\n", die);
			else if (w25q_protected(sr, dsize, &from, &len) < 0)
				printf("Protection%s: status register 1 is 0x%02x, a setting the datasheet does not list; -u clears it.\n", die, sr[0]);
			else if (!len)
				printf("Protection%s: none\n", die);
			else if (len == dsize)
				printf("Protection%s: the whole %s is read-only; -u clears it.\n", die, dies > 1 ? "die" : "chip");
			else
				printf("Protection%s: 0x%06lX-0x%06lX (%s, the %s) is read-only; -u clears it.\n", die,
				       d * dsize + from, d * dsize + from + len - 1, snor_kb(len, a, sizeof(a)),
				       from ? "top" : "bottom");
			continue;
		}
		/* other makers: whether a protect bit is set; the ranges differ */
		if (!(sr[0] & bp_mask) && (snor_is_macronix() || sr[1] == 0xff || !(sr[1] & SR2_CMP)))
			printf("Protection%s: none\n", die);
		else
			printf("Protection%s: protect bits are set (status register 1: 0x%02x), the range is not known "
			       "for this chip; -u clears them.\n", die, sr[0]);
	}

	if (snor_is_w25q()) {
		for (unsigned d = 0; d < dies; d++) {
			u8 uid[8];
			char die[16] = "";

			if (dies > 1)
				snprintf(die, sizeof(die), " (die %u)", d);
			if (snor_read_uid(d, uid) < 0) {
				printf("Unique ID%s: the read failed.\n", die);
				return -1;
			}
			printf("Unique ID%s: %02x%02x%02x%02x%02x%02x%02x%02x\n", die,
			       uid[0], uid[1], uid[2], uid[3], uid[4], uid[5], uid[6], uid[7]);
		}
	}
	return 0;
}

long snor_init(void)
{
	spi_chip_info = chip_prob();

	if(spi_chip_info == NULL)
		return -1;

	bsize = spi_chip_info->sector_size;
	flash_chip_name = spi_chip_info->name;
	snor_die = -1;
	if (snor_select_die(0) < 0) {	/* a run stopped on another die left it selected */
		printf("Chip:       %s: die 0 cannot be selected (the USB transfer failed).\n", spi_chip_info->name);
		return -1;
	}
	/* Smaller erase blocks only where the chip's own SFDP table lists them:
	   not every chip has them (M25P: 64 KB only), and the table has the
	   commands. SST26 erases in 4 KB sectors already, its own way. */
	if (spi_chip_info->sector_size > 4096 && !snor_is_sst26() && spi_chip_info->id != 0x01) {
		u8 p[64];

		/* only where 4 KB erase works all over the chip: word 1, bits 1:0 = 01,
		   and no sector map table (a chip of mixed sectors, as Spansion S25FL-S
		   with 4 KB parameter sectors at one end, which is left out too) */
		if (sfdp_basic(p) && (p[0] & 0x03) == 0x01 && !sfdp_sector_map())
			sfdp_small_erase(p);
		if (snor_op_32k && spi_chip_info->sector_size <= 32768)
			snor_op_32k = 0;
	}
	printf("Erase:      ");
	if (snor_op_4k)
		printf("4 KB, ");
	if (snor_op_32k)
		printf("32 KB, ");
	printf("%lu KB blocks\n", spi_chip_info->sector_size >> 10);
	if (snor_op_4k)
		verbose("Erase command 4 KB: %02Xh (SFDP table)\n", snor_op_4k);
	if (snor_op_32k)
		verbose("Erase command 32 KB: %02Xh (SFDP table)\n", snor_op_32k);
	verbose("Erase command %lu KB: %02Xh\n", spi_chip_info->sector_size >> 10, snor_sector_op());

	return spi_chip_info->sector_size * spi_chip_info->n_sectors;
}

static int snor_erase_die(unsigned long offs, unsigned long len)
{
	unsigned long plen = len;
	snor_dbg("%s: offs:%x len:%x\n", __func__, offs, len);

	/* sanity checks */
	if (len == 0)
		return -1;

	if (ms_stop)
		return -1;
	if(!offs && len == snor_die_size())
	{
		printf("Please Wait......\n");
		return full_erase_chip();
	}

	timer_start();

	if (unprotect(0) < 0) {
		timer_end();
		return -1;
	}

	/* now erase those blocks: whole sectors where the range covers them,
	   32 KB and 4 KB blocks at its ends */
	while (len > 0) {
		unsigned long step = spi_chip_info->sector_size;
		u8 op = snor_sector_op();

		if (offs % step || len < step) {
			if (snor_op_32k && !(offs % 32768) && len >= 32768) {
				step = 32768;
				op = snor_op_32k;
			} else {
				step = 4096;
				op = snor_op_4k;
			}
		}
		if (ms_stop || snor_erase_block(offs, op)) {
			printf("\nErase failed at 0x%lx\n", offs);
			timer_end();
			return -1;
		}

		offs += step;
		len -= step;
		if( timer_progress() )
		{
			printf("\bErase %ld%% [%lu] of [%lu] bytes      ", 100 * (plen - len) / plen, plen - len, plen);
			printf("\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b");
			fflush(stdout);
		}
	}
	printf("Erase 100%% [%lu] of [%lu] bytes      \n", plen - len, plen);
	timer_end();

	return 0;
}

static int snor_read_die(unsigned char *buf, unsigned long from, unsigned long len)
{
	u32 read_addr, physical_read_addr, remain_len, data_offset;
	int failed;

	snor_dbg("%s: from:%x len:%x \n", __func__, from, len);

	/* sanity checks */
	if (len == 0)
		return 0;

	timer_start();
	/* Wait till previous write/erase is done. */
	if (snor_wait_ready(1)) {
		/* REVISIT status return?? */
		return -1;
	}

	read_addr = from;
	remain_len = len;
	failed = 0;

	while(remain_len > 0) {
		if (ms_stop) {
			failed = 1;
			break;
		}

		physical_read_addr = read_addr;
		data_offset = (physical_read_addr % (spi_chip_info->sector_size));

		if (spi_chip_info->addr4b && snor_4byte_mode(1)) {
			snor_4byte_mode(0);	/* B7 may have gone through */
			failed = 1;
			break;
		}

		SPI_CONTROLLER_Chip_Select_Low();

		/* Set up the write data buffer. */
		SPI_CONTROLLER_Write_One_Byte(OPCODE_READ);

		if (spi_chip_info->addr4b)
			SPI_CONTROLLER_Write_One_Byte((physical_read_addr >> 24) & 0xff);
		SPI_CONTROLLER_Write_One_Byte((physical_read_addr >> 16) & 0xff);
		SPI_CONTROLLER_Write_One_Byte((physical_read_addr >> 8) & 0xff);
		SPI_CONTROLLER_Write_One_Byte(physical_read_addr & 0xff);

		if( (data_offset + remain_len) < spi_chip_info->sector_size )
		{
			if(SPI_CONTROLLER_Read_NByte(&buf[len - remain_len], remain_len, SPI_CONTROLLER_SPEED_SINGLE)) {
				SPI_CONTROLLER_Chip_Select_High();
				if (spi_chip_info->addr4b)
					snor_4byte_mode(0);
				failed = 1;
				break;
			}
			remain_len = 0;
		} else {
			if(SPI_CONTROLLER_Read_NByte(&buf[len - remain_len], spi_chip_info->sector_size - data_offset, SPI_CONTROLLER_SPEED_SINGLE)) {
				SPI_CONTROLLER_Chip_Select_High();
				if (spi_chip_info->addr4b)
					snor_4byte_mode(0);
				failed = 1;
				break;
			}
			remain_len -= spi_chip_info->sector_size - data_offset;
			read_addr += spi_chip_info->sector_size - data_offset;
			if( timer_progress() ) {
				printf("\bRead %ld%% [%lu] of [%lu] bytes      ", 100 * (len - remain_len) / len, len - remain_len, len);
				printf("\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b");
				fflush(stdout);
			}
		}

		SPI_CONTROLLER_Chip_Select_High();

		/* a chip left in 4-byte mode would not boot: that fails the read */
		if (spi_chip_info->addr4b && snor_4byte_mode(0)) {
			failed = 1;
			break;
		}
	}
	if (failed) {
		printf("\nRead failed at 0x%08x after [%lu] of [%lu] bytes\n", read_addr, len - remain_len, len);
		timer_end();
		return -1;
	}
	if (!timer_quiet)
		printf("Read 100%% [%lu] of [%lu] bytes      \n", len - remain_len, len);
	timer_end();

	return len;
}

/* Wait for the end of a byte or word program: the busy bit only (in AAI
   mode bit 6 of the status register is set, so snor_wait_ready() cannot be used). */
static int snor_wait_busy(void)
{
	u8 sr = 0;
	int count;

	for (count = 0; count < 1000; count++) {
		if (snor_read_sr(OPCODE_RDSR, &sr) < 0)
			return -1;
		if (!(sr & SR_WIP))
			return 0;
	}
	return -1;
}

static int snor_send_addr(unsigned long addr)
{
	int err = 0;

	err |= SPI_CONTROLLER_Write_One_Byte((addr >> 16) & 0xff);
	err |= SPI_CONTROLLER_Write_One_Byte((addr >> 8) & 0xff);
	err |= SPI_CONTROLLER_Write_One_Byte(addr & 0xff);
	return err;
}

static int snor_program_byte(unsigned long addr, u8 data)
{
	int err = 0;

	snor_write_enable();
	err |= SPI_CONTROLLER_Chip_Select_Low();
	err |= SPI_CONTROLLER_Write_One_Byte(OPCODE_PP);
	err |= snor_send_addr(addr);
	err |= SPI_CONTROLLER_Write_One_Byte(data);
	err |= SPI_CONTROLLER_Chip_Select_High();
	if (err)
		return -1;
	return snor_wait_busy();
}

/* SST25VF-type write: a byte program for an odd first or last byte, AAI word
   program (two bytes per command) for the rest, write disable at the end. */
static int snor_write_aai(unsigned char *buf, unsigned long to, unsigned long len)
{
	unsigned long plen = len;
	int aai = 0;

	if (unprotect(0) < 0)
		goto fail;

	if ((to & 1) && len) {
		if (snor_program_byte(to, *buf))
			goto fail;
		to++; buf++; len--;
	}
	while (len >= 2) {
		int err = 0;

		if (ms_stop)
			goto fail;
		if (!aai)
			snor_write_enable();
		err |= SPI_CONTROLLER_Chip_Select_Low();
		err |= SPI_CONTROLLER_Write_One_Byte(OPCODE_AAI);
		if (!aai)
			err |= snor_send_addr(to);
		err |= SPI_CONTROLLER_Write_One_Byte(buf[0]);
		err |= SPI_CONTROLLER_Write_One_Byte(buf[1]);
		err |= SPI_CONTROLLER_Chip_Select_High();
		aai = 1;
		/* the word counts only when its command went out and the chip is ready
		   again (BUSY, bit 0: bit 6 only says AAI mode is on) */
		if (err || snor_wait_busy())
			goto fail;
		to += 2; buf += 2; len -= 2;
		if( timer_progress() ) {
			printf("\bWritten %ld%% [%lu] of [%lu] bytes      ", 100 * (plen - len) / plen, plen - len, plen);
			printf("\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b");
			fflush(stdout);
		}
	}
	if (aai) {
		snor_write_disable();	/* ends AAI mode */
		aai = 0;
		if (snor_wait_busy())
			goto fail;
	}
	if (len) {
		if (snor_program_byte(to, *buf))
			goto fail;
		len--;
	}
	snor_write_disable();
	if (!timer_quiet)
		printf("Written 100%% [%lu] of [%lu] bytes      \n", plen - len, plen);
	timer_end();
	return plen;

fail:
	if (aai)
		snor_write_disable();
	printf("\nWrite failed at 0x%06lx\n", to);
	timer_end();
	return plen - len;
}

static int all_ff(const unsigned char *p, unsigned long len)
{
	while (len--)
		if (*p++ != 0xff)
			return 0;
	return 1;
}

static int snor_write_die(unsigned char *buf, unsigned long to, unsigned long len)
{
	u32 page_offset, page_size;
	int rc = 0, retlen = 0;
	unsigned long plen = len;

	snor_dbg("%s: to:%x len:%x \n", __func__, to, len);

	/* sanity checks */
	if (len == 0)
		return 0;

	if (to + len > snor_die_size())
		return -1;

	timer_start();
	/* Wait until finished previous write command. */
	if (snor_wait_ready(2)) {
		return -1;
	}

	if (snor_is_sst25_aai())
		return snor_write_aai(buf, to, len);

	/* the protection is cleared once, before the first page: it stays
	   cleared, and checking it again for every page is three status reads */
	if (unprotect(0) < 0) {
		timer_end();
		return -1;
	}

	/* what page do we start with? */
	page_offset = to % FLASH_PAGESIZE;

	if (spi_chip_info->addr4b && snor_4byte_mode(1)) {
		snor_4byte_mode(0);
		timer_end();
		return -1;
	}

	/* write everything in PAGESIZE chunks */
	while (len > 0) {
		page_size = min(len, FLASH_PAGESIZE - page_offset);
		page_offset = 0;
		/* write the next page to flash */

		/* programming only clears bits: a page of all 0xFF changes nothing,
		   and no wait for the chip is needed for it */
		if (all_ff(buf, page_size)) {
			retlen += page_size;
			len -= page_size;
			to += page_size;
			buf += page_size;
			continue;
		}
		/* the page before is not written until the chip is ready */
		if (snor_wait_ready(3)) {
			retlen -= rc;
			break;
		}
		if (ms_stop)	/* Ctrl+C: the pages so far are written */
			break;

		snor_write_enable();

		SPI_CONTROLLER_Chip_Select_Low();
		/* Set up the opcode in the write buffer. */
		SPI_CONTROLLER_Write_One_Byte(OPCODE_PP);

		if (spi_chip_info->addr4b)
			SPI_CONTROLLER_Write_One_Byte((to >> 24) & 0xff);
		SPI_CONTROLLER_Write_One_Byte((to >> 16) & 0xff);
		SPI_CONTROLLER_Write_One_Byte((to >> 8) & 0xff);
		SPI_CONTROLLER_Write_One_Byte(to & 0xff);

		if(!SPI_CONTROLLER_Write_NByte(buf, page_size, SPI_CONTROLLER_SPEED_SINGLE))
			rc = page_size;
		else
			rc = 1;

		SPI_CONTROLLER_Chip_Select_High();

		snor_dbg("%s: to:%x page_size:%x ret:%x\n", __func__, to, page_size, rc);

		if( timer_progress() ) {
			printf("\bWritten %ld%% [%lu] of [%lu] bytes      ", 100 * (plen - len) / plen, plen - len, plen);
			printf("\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b");
			fflush(stdout);
		}

		if (rc > 0) {
			retlen += rc;
			if (rc < page_size) {
				printf("%s: rc:%x page_size:%x\n",
						__func__, rc, page_size);
				if (spi_chip_info->addr4b)
					snor_4byte_mode(0);
				snor_write_disable();
				timer_end();
				return retlen - rc;
			}
		}

		len -= page_size;
		to += page_size;
		buf += page_size;
	}

	if (len == 0 && snor_wait_ready(3))	/* the last page */
		retlen -= rc;

	/* a chip left in 4-byte mode would not boot: that fails the write */
	if (spi_chip_info->addr4b && snor_4byte_mode(0)) {
		printf("\nThe chip did not leave the 4-byte mode\n");
		snor_write_disable();
		timer_end();
		return -1;
	}

	snor_write_disable();

	if (retlen == (int)plen) {
		if (!timer_quiet)
			printf("Written 100%% [%lu] of [%lu] bytes      \n", plen, plen);
	} else
		printf("Written [%d] of [%lu] bytes\n", retlen, plen);
	timer_end();

	return retlen;
}

static int snor_select_die(int die)
{
	int err = 0;

	if (spi_chip_info->dies < 2 || die == snor_die)
		return 0;
	if (snor_wait_ready(1))
		return -1;
	err |= SPI_CONTROLLER_Chip_Select_Low();
	err |= SPI_CONTROLLER_Write_One_Byte(OPCODE_DIE_SELECT);
	err |= SPI_CONTROLLER_Write_One_Byte((u8)die);
	err |= SPI_CONTROLLER_Chip_Select_High();
	snor_die = err ? -1 : die;
	return err ? -1 : 0;
}

/* each die gets its part of the range; die 0 is selected again at the end,
   as after power-up. Returns the bytes done (read and write), or 0 / -1. */
enum { DIE_READ, DIE_WRITE, DIE_ERASE };

static int snor_on_dies(int op, unsigned char *buf, unsigned long addr, unsigned long len)
{
	const unsigned long dsize = snor_die_size();
	unsigned long done = 0;
	int ret = 0;

	if (spi_chip_info->dies < 2)
		return op == DIE_READ ? snor_read_die(buf, addr, len) :
		       op == DIE_WRITE ? snor_write_die(buf, addr, len) : snor_erase_die(addr, len);
	/* nothing to do, as on one die: an erase of nothing fails, a read or a write of it is 0 */
	if (!len)
		return op == DIE_ERASE ? -1 : 0;
	/* a range past the chip end (len may come from a negative number) */
	if (addr > dsize * spi_chip_info->dies || len > dsize * spi_chip_info->dies - addr)
		return -1;
	while (done < len) {
		const unsigned long a = (addr + done) % dsize;
		const unsigned long k = len - done < dsize - a ? len - done : dsize - a;

		if (ms_stop || snor_select_die((addr + done) / dsize) < 0) {
			ret = -1;
			break;
		}
		ret = op == DIE_READ ? snor_read_die(buf ? buf + done : NULL, a, k) :
		      op == DIE_WRITE ? snor_write_die(buf + done, a, k) : snor_erase_die(a, k);
		if (op == DIE_ERASE ? ret != 0 : ret != (int)k) {
			if (op != DIE_ERASE && ret > 0)
				done += ret;
			ret = -1;
			break;
		}
		done += k;
	}
	/* the chip must be on die 0 again, or what comes next goes to the other die */
	if (snor_select_die(0) < 0) {
		printf("\nDie 0 could not be selected again\n");
		ret = -1;
		if (op == DIE_WRITE)
			return -1;
	}
	if (op == DIE_ERASE)
		return ret < 0 ? -1 : 0;
	return ret < 0 && op == DIE_READ ? -1 : (int)done;
}

int snor_read(unsigned char *buf, unsigned long from, unsigned long len)
{
	return snor_on_dies(DIE_READ, buf, from, len);
}

int snor_write(unsigned char *buf, unsigned long to, unsigned long len)
{
	return snor_on_dies(DIE_WRITE, buf, to, len);
}

/* the smallest block an erase takes: 4 KB or 32 KB where the SFDP table has
   them, else the sector of the table */
unsigned long snor_erase_unit(void)
{
	return snor_op_4k ? 4096 : snor_op_32k ? 32768 : spi_chip_info->sector_size;
}

/* a range that does not start and end on such a block would be erased past
   its ends: refused */
int snor_erase(unsigned long offs, unsigned long len)
{
	unsigned long unit = snor_erase_unit();

	if (offs % unit || len % unit) {
		printf("Erase 0x%lX + 0x%lX: not on the erase blocks of 0x%lX bytes.\n", offs, len, unit);
		return -1;
	}
	return snor_on_dies(DIE_ERASE, NULL, offs, len);
}

/* -u and -uu: on every die */
static int snor_each_die(int (*fn)(void))
{
	int ret = 0;

	for (int d = 0; d < (spi_chip_info->dies > 1 ? spi_chip_info->dies : 1) && !ret; d++)
		ret = ms_stop || snor_select_die(d) < 0 ? -1 : fn();
	if (snor_select_die(0) < 0 && !ret)
		ret = -1;
	return ret;
}

static int unprotect_all(void) { return unprotect(1); }
int snor_unprotect(void) { return snor_each_die(unprotect_all); }
int snor_clear_qe(void) { return snor_each_die(clear_qe); }

/* the register, the bits and their value of snor_write_status(), for each
   die: each die keeps its own other bits */
static int ws_reg, ws_done;		/* ws_done: the dies that took it */
static u8 ws_mask, ws_val;

/* bits a write cannot set: WIP and WEL of register 1 are the state of the
   chip; LB1-LB3 of register 2 lock the security registers for good */
#define WS_STATE	0x03
#define WS_OTP		(SR2_LB1 | SR2_LB2 | SR2_LB3)

static int write_status(void)
{
	static const u8 rd[3] = { OPCODE_RDSR, OPCODE_RDSR2, OPCODE_RDSR3 };
	static const u8 wr[3] = { OPCODE_WRSR, OPCODE_WRSR2, OPCODE_WRSR3 };
	const u8 keep = ws_reg ? 0 : WS_STATE;		/* the bits the chip sets itself */
	u8 sr = 0, sr2 = 0xff, val;

	snor_unprotect_why[0] = 0;
	if (snor_is_sst26() || snor_is_sst25_aai() || (ws_reg && snor_is_macronix())) {
		snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
			 snor_is_sst26() ? "this chip keeps its protection in a block register, not in the status registers" :
			 snor_is_sst25_aai() ? "the bits of this chip (BP3, AAI, BPL) are not the ones shown; Clear protection clears them" :
					       "this chip has status register 1 only");
		return -3;
	}
	if (snor_read_sr(rd[ws_reg], &sr) < 0)
		return -1;
	if (ws_reg && sr == 0xff) {		/* no such register: MISO stays high */
		snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
			 "this chip has no status register %d (it reads 0xff)", ws_reg + 1);
		return -3;
	}
	val = (sr & ~ws_mask) | (ws_val & ws_mask);	/* this die's register, the bits asked changed */
	if (ws_reg == 1 && !snor_is_macronix() && (val & WS_OTP & ~sr)) {
		snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
			 "LB1-LB3 are one-time bits: once set, the security registers stay locked for good");
		return -3;
	}
	/* SRP0 and SRP1 both set: the one-time lock of the status registers on
	   Winbond and GigaDevice parts; a write that would make that pair is refused */
	if (ws_reg < 2 && !snor_is_macronix()) {
		u8 other = 0;

		if (snor_read_sr(ws_reg ? OPCODE_RDSR : OPCODE_RDSR2, &other) < 0)
			return -1;
		if (!ws_reg && other == 0xff)
			other = 0;			/* no status register 2: no SRP1 */
		u8 srp0 = ws_reg ? other & SR_SRWD : val & SR_SRWD;
		u8 srp1 = ws_reg ? val & SR2_SRP1 : other & SR2_SRP1;
		u8 was0 = ws_reg ? other & SR_SRWD : sr & SR_SRWD;
		u8 was1 = ws_reg ? sr & SR2_SRP1 : other & SR2_SRP1;

		if (srp0 && srp1 && !(was0 && was1)) {
			snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
				 "SRP0 and SRP1 together lock the status registers for good on many chips (one-time)");
			return -3;
		}
	}
	val = (val & ~keep) | (sr & keep);
	if (!ws_reg && !snor_is_macronix() && !snor_is_sst25_aai() && snor_read_sr(OPCODE_RDSR2, &sr2) < 0)
		return -1;
	if (snor_unprotect_write(wr[ws_reg], &val) || snor_read_sr(rd[ws_reg], &sr) < 0)
		return -1;
	if (ws_reg == 1 && ((sr ^ val) & ~keep)) {	/* no WRSR2 on this chip, perhaps */
		u8 sr1 = 0;

		if (snor_read_sr(OPCODE_RDSR, &sr1) < 0 || snor_write_sr12(sr1, val) || snor_read_sr(rd[1], &sr) < 0)
			return -1;
	}
	if (sr2 != 0xff) {
		/* a one-byte WRSR clears register 2 on some older chips: put it back */
		u8 now = 0;

		if (snor_read_sr(OPCODE_RDSR2, &now) < 0)
			return -1;
		if (now != sr2 && (snor_write_sr12(sr, sr2) || snor_read_sr(OPCODE_RDSR, &sr) < 0 ||
				   snor_read_sr(OPCODE_RDSR2, &now) < 0))
			return -1;
		if ((now ^ sr2) & ~SR2_SUS) {	/* SRP0 with WP# low, set by that write, may stop it */
			snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
				 "status register 1 is 0x%02x, but the write cleared register 2 (0x%02x, was 0x%02x) "
				 "and it could not be put back%s", sr, now, sr2,
				 sr & SR_SRWD ? ": SRP0 is set and the WP# pin is probably low" : "");
			printf("Status register: %s.\n", snor_unprotect_why);
			return -2;
		}
	}
	if ((sr ^ val) & ~keep) {
		/* why: a register lock first (SRP1 until a power cycle, SRP0 with
		   WP# low), then a QE fixed at the factory */
		u8 s1 = 0, s2 = 0;
		const char *why = "the chip does not take those bits (read-only or reserved)";
		int other = !snor_is_macronix() && !snor_is_sst25_aai();

		if (snor_read_sr(OPCODE_RDSR, &s1) < 0 || (other && snor_read_sr(OPCODE_RDSR2, &s2) < 0))
			return -1;
		if (other && s2 != 0xff && (s2 & SR2_SRP1))
			why = "SRP1 locks the registers until the chip is powered off and on";
		else if ((s1 & SR_SRWD) && !snor_is_sst25_aai())
			why = "SRP0 is set, so the WP# pin of the chip is probably low and locks the registers";
		else if (ws_reg == 1 && other && ((sr ^ val) & ~keep) == SR2_QE && (sr & SR2_QE))
			why = "QE stays 1: on some parts it is fixed at the factory";
		snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
			 "status register %d reads 0x%02x, not 0x%02x: %s", ws_reg + 1, sr, val, why);
		printf("Status register: %s.\n", snor_unprotect_why);
		return -2;
	}
	ws_done++;
	return 0;
}

int snor_write_status(int reg, unsigned char mask, unsigned char val)
{
	if (reg < 0 || reg > 2)
		return -3;
	ws_reg = reg;
	ws_mask = mask;
	ws_val = val;
	ws_done = 0;
	int ret = snor_each_die(write_status);

	/* no undo: tell which die stopped it, the ones before it have the bit;
	   a die that did not answer is told too, the dies differ either way */
	if (ret && ws_done >= (spi_chip_info->dies > 1 ? spi_chip_info->dies : 1)) {
		/* every die took it: only the select of die 0 after failed */
		snprintf(snor_unprotect_why, sizeof(snor_unprotect_why),
			 "written on every die, but die 1 could not be selected again: press Registers");
		ret = -2;
	}
	else if (ret && ws_done) {
		char why[sizeof(snor_unprotect_why)];

		snprintf(why, sizeof(why), "%s", snor_unprotect_why[0] ? snor_unprotect_why : "it did not answer");
		snprintf(snor_unprotect_why, sizeof(snor_unprotect_why), "die %d (dies 1-%d took the write): %.150s",
			 ws_done + 1, ws_done, why);
		ret = -2;
	}
	return ret;
}

void support_snor_list(void)
{
	int i;

	printf("SPI NOR Flash Support List:\n");
	for ( i = 0; i < (sizeof(chips_data)/sizeof(struct chip_info)); i++)
	{
		printf("%03d. %s\n", i + 1, chips_data[i].name);
	}
}
/* End of [spi_nor_flash.c] package */
