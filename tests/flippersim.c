/* tests/flippersim.c — src/flipper.c (-P flipper) against a fake libusb that
   plays a Flipper Zero: the configuration of its USB serial port (CDC ACM),
   cdc_acm on it, and the microsnander app on its bulk endpoints, as the
   protocol (version 1) has it; or its CLI, or nothing. On the app's I2C bus a
   SigmaStar ISP bridge at 0x49 with a SPI NOR behind it, and a debug port at
   0x59 that answers no read until it is unlocked; nothing else answers.
   With it src/programmer.c (-P flipper, never auto), src/sigmastar.c (the
   attach, -q and the hint over it) and src/flashcmd_api.c (no chip search
   through it without the ISP).
   Then the same app behind a serial port of the system (-P flipper:<port>): a
   pty, with the app in a child process. */
#define _GNU_SOURCE		/* posix_openpt and the like */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "../src/flipper.c"
#include "../src/usb.c"
#include "../src/sigmastar.c"
#include "../src/programmer.c"
#include "../src/flashcmd_api.c"

static int fail;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fail = 1; }

/* ---- the I2C bus behind the app ---- */
static unsigned char pattern(unsigned int i) { return (unsigned char)(i * 13 + 7); }
static unsigned char spi[600];
static unsigned int nspi, clocked;
static int reading, ends, mstar, serdb, bad;
static int booted;		/* a board that runs its console: every write fails (as an Aqara G3) */
static int bridge_on;		/* MSTAR is refused: the bridge is on already */
static int max_i2c, i2c_writes;

/* one I2C transaction: 0, or -1 for a NACK */
static int bridge(int rd, unsigned char *b, unsigned int n)
{
	if (!rd) {
		if (booted) return -1;
		if (n == 5 && !memcmp(b, "MSTAR", 5)) { if (bridge_on) return -1; mstar++; return 0; }
		switch (b[0]) {
		case 0x10: if (reading) bad = 2; memcpy(spi + nspi, b + 1, n - 1); nspi += n - 1; return 0;
		/* a 0x11 again under the same CS costs a byte (#97) */
		case 0x11: if (n != 1) bad = 3; if (reading) clocked++; reading = 1; return 0;
		case 0x12: if (n != 1) bad = 4; ends++; nspi = clocked = 0; reading = 0; return 0;
		default: bad = 5; return -1;
		}
	}
	if (!reading) {
		memset(b, 0xff, n);
		return 0;
	}
	for (unsigned int i = 0; i < n; i++, clocked++)
		if (nspi == 1 && spi[0] == 0x9f)
			b[i] = clocked < 3 ? (unsigned char[]){ 0xef, 0x40, 0x18 }[clocked] : 0;
		else if (nspi == 4 && spi[0] == 0x03)
			b[i] = pattern(((spi[1] << 16) | (spi[2] << 8) | spi[3]) + clocked);
		else if (nspi > 1 && spi[0] == 0x5a)	/* not of a chip: the bytes after it come back */
			b[i] = spi[1 + clocked % (nspi - 1)];
		else
			b[i] = 0xff;
	return 0;
}

static int debug_port(int rd, unsigned char *b, unsigned int n)
{
	if (!rd) {
		if (booted) return -1;
		if (n == 5 && !memcmp(b, "SERDB", 5)) serdb = 1;
		return 0;
	}
	if (!serdb) return -1;
	memset(b, 0, n);			/* the register after the UART setup: clear */
	return 0;
}

static int i2c(unsigned char addr, int rd, unsigned char *b, unsigned int n)
{
	if ((int)n > max_i2c) max_i2c = n;
	if (!rd) i2c_writes++;
	return addr == 0x49 ? bridge(rd, b, n) : addr == 0x59 ? debug_port(rd, b, n) : -1;
}

/* ---- the Flipper on USB ---- */
enum { APP, CLI, SILENT } mode = APP;
static int version = 1, max_data = 64, isp_started, speed_code = 1;
static int requests, state_requests, speed_requests, bad_requests;
static int opened, opens, closes, dtr, wrapped_fd = -1, no_discovery;
static int acm_comm = 1, acm_data = 1;	/* cdc_acm holds the interfaces */
static int claimed[2];
static int pkt = 64;			/* the app sends its answers in packets of this */
static int slow;			/* ms: each piece of an answer to READ comes after it */
static int no_limit;			/* libusb was asked to wait for ever */
static int empty;			/* empty packets the Flipper has queued since its USB started */
static unsigned char inq[4096];		/* what the Flipper has to send */
static unsigned int nin;

/* the configuration: a CDC ACM port, interface 0 control (notification 0x82),
   interface 1 data (bulk OUT 0x01, IN 0x81), as the Flipper's single CDC */
static const unsigned char config[] = {
	9, 2, 67, 0, 2, 1, 0, 0x80, 50,
	9, 4, 0, 0, 1, 0x02, 0x02, 0x01, 0,
	5, 0x24, 0x00, 0x10, 0x01,
	5, 0x24, 0x01, 0x00, 0x01,
	4, 0x24, 0x02, 0x02,
	5, 0x24, 0x06, 0x00, 0x01,
	7, 5, 0x82, 0x03, 8, 0, 0xff,
	9, 4, 1, 0, 2, 0x0a, 0x00, 0x00, 0,
	7, 5, 0x01, 0x02, 64, 0, 0,
	7, 5, 0x81, 0x02, 64, 0, 0,
};

static void put(const unsigned char *b, unsigned int n) { memcpy(inq + nin, b, n); nin += n; }
static void cli_text(const char *s) { put((const unsigned char *)s, strlen(s)); }

static void answer(unsigned char cmd, int st, const unsigned char *b, unsigned int n)
{
	unsigned char h[3] = { cmd | 0x80, st, n };

	put(h, 3);
	if (n) put(b, n);
}

/* a request of the host, as the app takes it */
static void app(const unsigned char *r, unsigned int len)
{
	unsigned char b[256];
	unsigned int n = r[1];

	requests++;
	if (len != n + 2) { bad_requests++; answer(r[0], 2, NULL, 0); return; }
	switch (r[0]) {
	case CMD_HELLO:
		memcpy(b, "I2CB", 4); b[4] = version; b[5] = max_data;
		answer(r[0], n ? 2 : 0, b, n ? 0 : 6);
		return;
	case CMD_SPEED:
		speed_requests++;
		if (n != 1 || r[2] > 3) { bad_requests++; answer(r[0], 2, NULL, 0); return; }
		if (r[2] == 3) { answer(r[0], 4, NULL, 0); return; }
		speed_code = r[2];
		answer(r[0], 0, NULL, 0);
		return;
	case CMD_WRITE:
		if (n < 2 || n > 65) { bad_requests++; answer(r[0], 2, NULL, 0); return; }
		memcpy(b, r + 3, n - 1);
		answer(r[0], i2c(r[2], 0, b, n - 1) ? 1 : 0, NULL, 0);
		return;
	case CMD_READ:
		if (n != 2 || r[3] > 64) { bad_requests++; answer(r[0], 2, NULL, 0); return; }
		if (!r[3]) {			/* the probe: one byte read and dropped */
			answer(r[0], i2c(r[2], 1, b, 1) ? 1 : 0, NULL, 0);
			return;
		}
		if (i2c(r[2], 1, b, r[3])) answer(r[0], 1, NULL, 0);
		else answer(r[0], 0, b, r[3]);
		return;
	case CMD_STATE:
		state_requests++;
		b[0] = isp_started;
		answer(r[0], 0, b, 1);
		return;
	default:
		bad_requests++;
		answer(r[0], 2, NULL, 0);
	}
}

struct libusb_device { uint16_t vid, pid; };
static struct libusb_device usbdevs[4] = { { 0x0483, 0x5740 } };
static int nusbdevs = 1;

int libusb_init(libusb_context **c) { (void)c; return 0; }
void libusb_exit(libusb_context *c) { (void)c; }
const char *libusb_error_name(int e) { (void)e; return "LIBUSB_ERROR"; }
int libusb_set_option(libusb_context *c, enum libusb_option o, ...) { (void)c; if (o == LIBUSB_OPTION_NO_DEVICE_DISCOVERY) no_discovery = 1; return 0; }
ssize_t libusb_get_device_list(libusb_context *c, libusb_device ***l)
{
	static libusb_device *list[5];

	(void)c;
	for (int i = 0; i < nusbdevs; i++) list[i] = &usbdevs[i];
	list[nusbdevs] = NULL;
	*l = list;
	return nusbdevs;
}
void libusb_free_device_list(libusb_device **l, int u) { (void)l; (void)u; }
int libusb_get_device_descriptor(libusb_device *d, struct libusb_device_descriptor *x)
{ memset(x, 0, sizeof(*x)); x->idVendor = d->vid; x->idProduct = d->pid; return 0; }
static libusb_device_handle *handle(void) { opens++; opened = 1; return (libusb_device_handle *)1; }
libusb_device_handle *libusb_open_device_with_vid_pid(libusb_context *c, uint16_t v, uint16_t p)
{
	(void)c;
	for (int i = 0; i < nusbdevs; i++)
		if (usbdevs[i].vid == v && usbdevs[i].pid == p) return handle();
	return NULL;
}
int libusb_wrap_sys_device(libusb_context *c, intptr_t fd, libusb_device_handle **h) { (void)c; wrapped_fd = (int)fd; *h = handle(); return 0; }
void libusb_close(libusb_device_handle *h) { (void)h; opened = 0; closes++; }
/* cdc_acm holds both interfaces from the control one, and lets both go there */
int libusb_detach_kernel_driver(libusb_device_handle *h, int i)
{
	(void)h;
	if (i == 0 && acm_comm) { acm_comm = acm_data = 0; return 0; }
	if (i == 1 && acm_data) return LIBUSB_ERROR_BUSY;	/* it is cdc_acm's, from interface 0 */
	return LIBUSB_ERROR_NOT_FOUND;
}
int libusb_attach_kernel_driver(libusb_device_handle *h, int i)
{
	(void)h;
	if (claimed[0] || claimed[1]) return LIBUSB_ERROR_BUSY;
	if (i == 0) acm_comm = acm_data = 1;
	return 0;
}
int libusb_claim_interface(libusb_device_handle *h, int i)
{
	(void)h;
	if (i < 0 || i > 1 || (i == 0 ? acm_comm : acm_data)) return LIBUSB_ERROR_BUSY;
	claimed[i] = 1;
	return 0;
}
int libusb_release_interface(libusb_device_handle *h, int i) { (void)h; claimed[i] = 0; return 0; }

int libusb_control_transfer(libusb_device_handle *h, uint8_t rt, uint8_t req, uint16_t value, uint16_t index,
			    unsigned char *d, uint16_t len, unsigned int timeout)
{
	(void)h; (void)timeout;
	if (rt == 0x80 && req == 6 && value == 0x0200 && index == 0) {
		int n = len < sizeof(config) ? len : sizeof(config);

		memcpy(d, config, n);
		return n;
	}
	if (rt == 0x21 && req == 0x22 && index == 0) {
		if (!claimed[0]) return LIBUSB_ERROR_IO;
		dtr = value & 1;
		if (dtr && mode == CLI)		/* a terminal came: the CLI greets it */
			cli_text("\r\n              _.-------.._                    -,\r\n Welcome to Flipper Zero Command Line Interface!\r\n\r\n>: ");
		return 0;
	}
	return LIBUSB_ERROR_PIPE;
}

int libusb_bulk_transfer(libusb_device_handle *h, unsigned char ep, unsigned char *d, int len, int *done, unsigned int timeout)
{
	(void)h;
	*done = 0;
	if (!timeout) no_limit = 1;
	if (ep == 0x01) {
		if (!claimed[1]) return LIBUSB_ERROR_IO;
		if (mode == APP) app(d, len);
		else if (mode == CLI) cli_text("\r\n>: ");	/* what it makes of the bytes */
		if (empty) nin = 0;		/* the endpoint is taken: the answer is lost */
		*done = len;
		return 0;
	}
	if (ep != 0x81 || !claimed[1]) return LIBUSB_ERROR_IO;
	if (empty) { empty--; return 0; }
	if (!nin) return LIBUSB_ERROR_TIMEOUT;
	if (slow) {
		usleep((timeout < (unsigned int)slow ? timeout : (unsigned int)slow) * 1000);
		if (timeout < (unsigned int)slow) return LIBUSB_ERROR_TIMEOUT;
	}
	if (len < pkt && (int)nin > len) return LIBUSB_ERROR_OVERFLOW;	/* a packet past the buffer */
	unsigned int n = nin < (unsigned int)pkt ? nin : (unsigned int)pkt;
	memcpy(d, inq, n);
	memmove(inq, inq + n, nin - n);
	nin -= n;
	*done = n;
	return 0;
}

/* ---- the rest of what programmer.c and flashcmd_api.c take ---- */
static int ch341a_opened, chip_search;
int ch341a_spi_init(void) { ch341a_opened = 1; return 0; }
int ch341a_spi_shutdown(void) { ch341a_opened = 0; return 0; }
int ch341a_spi_send_command(unsigned int a, unsigned int b, const unsigned char *c, unsigned char *d) { (void)a; (void)b; (void)c; (void)d; return -1; }
int ch341a_cs(bool l) { (void)l; return -1; }
int ch341a_set_speed(const char *s) { (void)s; return -1; }
const char *ch341a_speed_list(void) { return ""; }
int ch341a_i2c_speed(unsigned int s) { (void)s; return -1; }
int ch341a_i2c_write(unsigned char a, const unsigned char *b, unsigned int l) { (void)a; (void)b; (void)l; return -1; }
int ch341a_i2c_read(unsigned char a, unsigned char *b, unsigned int l) { (void)a; (void)b; (void)l; return -1; }
int ch347_spi_init(void) { return -1; }
int ch347_spi_shutdown(void) { return 0; }
int ch347_spi_send_command(unsigned int a, unsigned int b, const unsigned char *c, unsigned char *d) { (void)a; (void)b; (void)c; (void)d; return -1; }
int ch347_cs(bool l) { (void)l; return -1; }
int ch347_set_speed(const char *s) { (void)s; return -1; }
const char *ch347_speed_list(void) { return ""; }
int ch347_i2c_speed(unsigned int s) { (void)s; return -1; }
int ch347_i2c_write(unsigned char a, const unsigned char *b, unsigned int l) { (void)a; (void)b; (void)l; return -1; }
int ch347_i2c_read(unsigned char a, unsigned char *b, unsigned int l) { (void)a; (void)b; (void)l; return -1; }
int ezp_init(void) { return -1; }
int ezp_shutdown(void) { return 0; }
long ezp_flash_init(struct flash_cmd *c) { (void)c; return -1; }
int snand_probe_lock = -1;
long snand_init(void) { chip_search++; return -1; }
long snor_init(void) { chip_search++; return -1; }
int snand_read(unsigned char *b, unsigned long f, unsigned long l) { (void)b; (void)f; (void)l; return -1; }
int snand_erase(unsigned long o, unsigned long l) { (void)o; (void)l; return -1; }
int snand_write(unsigned char *b, unsigned long t, unsigned long l) { (void)b; (void)t; (void)l; return -1; }
int snor_read(unsigned char *b, unsigned long f, unsigned long l) { (void)b; (void)f; (void)l; return -1; }
int snor_erase(unsigned long o, unsigned long l) { (void)o; (void)l; return -1; }
int snor_write(unsigned char *b, unsigned long t, unsigned long l) { (void)b; (void)t; (void)l; return -1; }
unsigned long snor_erase_unit(void) { return 4096; }
int snor_unprotect(void) { return -1; }
int snor_clear_qe(void) { return -1; }
void support_snand_list(void) {}
void support_snor_list(void) {}
int ms_voltage_warning(const char *p, const char *c, char *b, size_t n) { (void)p; (void)c; (void)b; (void)n; return 0; }

static int port_back(void) { return !opened && acm_comm && acm_data && !claimed[0] && !claimed[1] && !dtr; }

/* ---- the Flipper as a serial port of the system: a pty, the app behind it ---- */
static int ptm = -1, pts_keep = -1;	/* the app's end; the port held open, so that it stays between the runs */
static char pts[128];
static pid_t app_pid;

/* the child: what the host sends goes to the app a request at a time, however
   it comes, and the answers go back; the CLI answers anything with its prompt */
static void serve(void)
{
	unsigned char rx[1024];
	unsigned int nrx = 0;

	close(pts_keep);
	for (;;) {
		ssize_t n = read(ptm, rx + nrx, sizeof(rx) - nrx);

		if (n <= 0)
			_exit(0);
		nrx += n;
		if (mode == CLI)
			cli_text("\r\n>: ");
		for (unsigned int f; mode == APP && nrx >= 2 && nrx >= (f = 2u + rx[1]); nrx -= f) {
			app(rx, f);
			memmove(rx, rx + f, nrx - f);
		}
		if (mode != APP)
			nrx = 0;
		for (unsigned int off = 0; off < nin; off += n) {
			int piece = slow && inq[0] == (CMD_READ | 0x80);	/* a byte at a time */

			if (piece)
				usleep(slow * 1000);
			if ((n = write(ptm, inq + off, piece ? 1 : nin - off)) <= 0)
				_exit(1);
		}
		nin = 0;
	}
}

/* a new port, as a terminal leaves one (line editing, CR to NL, signal bytes),
   only without the echo: that would hand the host's bytes back to the child */
static int serial_start(void)
{
	struct termios t;

	if ((ptm = posix_openpt(O_RDWR | O_NOCTTY)) < 0 || grantpt(ptm) || unlockpt(ptm))
		return -1;
	snprintf(pts, sizeof(pts), "%s", ptsname(ptm));
	if ((pts_keep = open(pts, O_RDWR | O_NOCTTY)) < 0 || tcgetattr(pts_keep, &t))
		return -1;
	t.c_iflag |= ICRNL | IXON;
	t.c_oflag |= OPOST | ONLCR;
	t.c_lflag |= ICANON | ISIG;
	t.c_lflag &= ~(ECHO | ECHOE | ECHOK | ECHONL);
	if (tcsetattr(pts_keep, TCSANOW, &t))
		return -1;
	fflush(stdout);
	if ((app_pid = fork()) < 0)
		return -1;
	if (!app_pid)
		serve();
	return 0;
}

static void serial_stop(void)
{
	kill(app_pid, SIGKILL);
	waitpid(app_pid, NULL, 0);
	close(ptm);
	close(pts_keep);
	ptm = pts_keep = -1;
}

static int port_raw(void)
{
	struct termios t;

	return !tcgetattr(pts_keep, &t) && !(t.c_lflag & (ICANON | ISIG | ECHO)) && !(t.c_iflag & (ICRNL | IXON)) && !(t.c_oflag & OPOST);
}

/* whether another program can open the port now; root may always */
static int port_free(void)
{
	int fd = open(pts, O_RDWR | O_NOCTTY | O_NONBLOCK);

	if (fd >= 0)
		close(fd);
	return fd >= 0;
}

/* A READ of 4 bytes whose answer comes a byte every 300 ms, 2.1 s in all: no
   piece is late, the answer is. Given up after the 1 s, not a second a piece. */
static int slow_answer_given_up(void)
{
	unsigned char b[4];
	long long t = now_ms();
	int ret = flipper_i2c_read(0x49, b, 4);

	t = now_ms() - t;
	return ret < 0 && t >= 900 && t < 1900;
}

static void serial_checks(void)
{
	static char name[300];
	int other;
	const struct programmer *isp;
	unsigned char id[3], out[257], in[512];
	int before = opens, same = 1;

	alarm(60);			/* a port that hangs fails the test, it does not hold it */
	nusbdevs = 0;			/* no Flipper on USB: the port is all there is */

	/* -P flipper:<port> */
	check(programmer_select("flipper:") < 0, "-P flipper: with no port: not a name");
	check(!programmer_select("flipper") && !flipper_serial(), "-P flipper: the USB device, no serial port");
	mode = APP;
	if (serial_start()) { check(0, "a pty for the serial port"); return; }
	snprintf(name, sizeof(name), "flipper:%s", pts);
	check(!programmer_select(name) && flipper_serial() && programmer_chosen() && !strcmp(programmer_chosen()->key, "flipper"),
	      "-P flipper:<port>: the Flipper Zero, by its serial port");
	if (write(ptm, (const unsigned char[]){ 0x84, 0x00, 0x01, 0x00 }, 4) != 4) fail = 1;	/* an answer to a run that was stopped */
	check(!programmer_init(NULL) && programmer && !strcmp(programmer->key, "flipper") && opens == before,
	      "programmer_init: opened with no Flipper on USB, libusb not asked");
	check(port_raw(), "  the port takes bytes as they are: no line editing, no CR to NL, no signal bytes");
	check(geteuid() == 0 || !port_free(), "  no other program opens it meanwhile");
	check(flock(pts_keep, LOCK_EX | LOCK_NB) && errno == EWOULDBLOCK, "  nor locks it");
	check(!flipper_i2c_speed(2) && flipper_i2c_speed(3) < 0, "SPEED over it: 400K taken, 750K refused");
	check(!flipper_i2c_read(0x49, NULL, 0) && flipper_i2c_read(0x22, NULL, 0) < 0, "the probe: 0x49 answers, 0x22 does not");
	isp = sigmastar_attach(programmer);
	check(isp && !isp->cs(true) && !isp->send(1, 3, (const unsigned char[]){ 0x9f }, id) && !isp->cs(false) &&
	      id[0] == 0xef && id[1] == 0x40 && id[2] == 0x18, "the SigmaStar ISP over it: READ ID ef 40 18");
	if (isp) {
		isp->cs(true);
		check(!isp->send(4, sizeof(in), (const unsigned char[]){ 0x03, 0x00, 0x12, 0x34 }, in) && !isp->cs(false), "READ of 512 bytes");
		for (unsigned int i = 0; i < sizeof(in); i++) same &= in[i] == pattern(0x1234 + i);
		check(same, "  the data comes back in order");
		out[0] = 0x5a;
		for (unsigned int i = 0; i < 256; i++) out[1 + i] = (unsigned char)(255 - i);
		memset(in, 0, sizeof(in));
		isp->cs(true);
		check(!isp->send(sizeof(out), 256, out, in) && !isp->cs(false) && !memcmp(in, out + 1, 256),
		      "every byte value goes out and comes back as it is (0x03, 0x0a, 0x0d, 0x11, 0x13...)");
	}
	check(!programmer_shutdown() && !port_raw() && port_free(), "programmer_shutdown: the port as it was, free again");

	/* another program has the port open and locked, by flock() or by TIOCEXCL */
	other = open(pts, O_RDWR | O_NOCTTY | O_NONBLOCK);
	check(other >= 0 && !flock(other, LOCK_EX | LOCK_NB) && programmer_init(NULL) == -3 && tty < 0 && !port_raw() && port_free(),
	      "a port that another program locked with flock: refused, left as it was");
	flock(other, LOCK_UN);
	check(!ioctl(other, TIOCEXCL) && (geteuid() == 0 || (programmer_init(NULL) == -3 && tty < 0)) && !port_raw(),
	      "  with TIOCEXCL: refused");
	ioctl(other, TIOCNXCL);
	close(other);

	/* the app goes (the Flipper unplugged): an error at once, no wait */
	check(!programmer_init(NULL), "opened again");
	kill(app_pid, SIGKILL);
	waitpid(app_pid, NULL, 0);
	close(ptm);
	check(flipper_i2c_read(0x49, NULL, 0) < 0 && flipper_i2c_write(0x49, out, 1) < 0, "the port is gone: the requests fail");
	programmer_shutdown();
	close(pts_keep);

	/* the CLI on the port, or nothing that answers */
	mode = CLI;
	if (serial_start()) { check(0, "a pty for the CLI"); return; }
	snprintf(name, sizeof(name), "flipper:%s", pts);
	programmer_select(name);
	check(programmer_init(NULL) == -3 && !programmer && port_free() && !port_raw(), "the CLI answers, not the app: refused, the port as it was");
	serial_stop();
	mode = SILENT;
	if (serial_start()) { check(0, "a pty that says nothing"); return; }
	snprintf(name, sizeof(name), "flipper:%s", pts);
	programmer_select(name);
	check(programmer_init(NULL) == -3 && port_free(), "no answer at all: refused");
	serial_stop();
	mode = APP;

	slow = 300;
	if (serial_start()) { check(0, "a pty that answers slowly"); return; }
	snprintf(name, sizeof(name), "flipper:%s", pts);
	programmer_select(name);
	check(!programmer_init(NULL) && slow_answer_given_up(), "an answer that comes in late pieces: given up after 1 s in all");
	programmer_shutdown();
	serial_stop();
	slow = 0;

	/* not a serial port, or no such file */
	programmer_select("flipper:/dev/null");
	check(programmer_init(NULL) == -3 && tty < 0, "-P flipper:/dev/null: not a serial port");
	programmer_select("flipper:/nonexistent/port");
	check(programmer_init(NULL) == -3 && tty < 0, "a port that is not there: refused");

	programmer_select("flipper");
	nusbdevs = 1;
	alarm(0);
}

int main(void)
{
	const struct programmer *isp;
	struct flash_cmd fc;
	unsigned char id[3], buf[200], wr[300];
	int before, same = 1;

	/* -P flipper: an I2C master only */
	check(!programmer_select("flipper") && programmer_chosen() && !strcmp(programmer_chosen()->name, "Flipper Zero") &&
	      !programmer_chosen()->send && !programmer_chosen()->cs && !programmer_chosen()->flash_init &&
	      programmer_chosen()->i2c_max == 64 && programmer_chosen()->isp_hint, "-P flipper: an I2C master only, 64 bytes a transaction");
	check(strstr(programmer_names(), "flipper") != NULL, "  programmer_names() lists it");

	/* opened: cdc_acm lets the port go, the data interface claimed, DTR on, HELLO */
	put((const unsigned char[]){ 0x84, 0x00, 0x01, 0x00 }, 4);	/* an answer to a run that was stopped */
	check(!programmer_init(NULL) && programmer && !strcmp(programmer->key, "flipper") && opened &&
	      claimed[1] && !acm_comm && !acm_data, "programmer_init: cdc_acm let go, the data interface claimed");
	check(claimed[0] && dtr, "  the control interface claimed, DTR on");
	check(ep_in == 0x81 && ep_out == 0x01 && in_size == 64 && comm == 0 && data == 1, "  the bulk endpoints found in the configuration");
	check(requests == 1 && !nin, "  HELLO, the stale bytes from before dropped");

	/* SPEED: 20K, 100K, 400K; 750K refused by the app */
	check(!flipper_i2c_speed(0) && speed_code == 0 && !flipper_i2c_speed(2) && speed_code == 2 && !flipper_i2c_speed(1) && speed_code == 1,
	      "SPEED: 20K, 400K, 100K");
	check(flipper_i2c_speed(3) < 0 && speed_code == 1, "  750K: refused (status 4)");

	/* WRITE, READ, NACK, the probe */
	check(!flipper_i2c_write(0x59, (const unsigned char *)"\x34", 1), "WRITE: status 0 is 0");
	check(flipper_i2c_write(0x22, (const unsigned char *)"\x00", 1) < 0 && flipper_i2c_read(0x22, buf, 2) < 0, "  nothing at 0x22: the NACK is -1");
	check(!flipper_i2c_read(0x49, NULL, 0) && flipper_i2c_read(0x22, NULL, 0) < 0 && flipper_i2c_read(0x59, NULL, 0) < 0,
	      "READ of 0 bytes, the probe: 0x49 answers, 0x22 and the locked 0x59 do not");
	check(!flipper_i2c_read(0x49, buf, 3) && buf[0] == 0xff && buf[2] == 0xff, "READ of 3 bytes");
	before = requests;
	memset(wr, 0, sizeof(wr));
	check(flipper_i2c_write(0x49, wr, 65) < 0 && flipper_i2c_read(0x49, buf, 65) < 0 && flipper_i2c_write(0x49, wr, 0) < 0 &&
	      requests == before, "past 64 bytes, or a write of none: refused, nothing sent");
	check(!bad_requests, "  the app never got a bad request");

	/* an answer in many small packets */
	pkt = 7;
	check(!flipper_i2c_read(0x49, buf, 64), "a READ of 64 bytes answered in packets of 7");
	pkt = 1;
	slow = 300;
	check(slow_answer_given_up() && !no_limit, "an answer that comes in late pieces: given up after 1 s in all");
	pkt = 64;
	slow = nin = 0;

	/* -q over it: the clock, then 128 probes */
	before = requests;
	speed_requests = 0;
	check(!i2c_scan(programmer) && requests == before + 129 && speed_requests == 1, "-q: the clock set, every address probed");

	/* the SigmaStar ISP over it */
	isp = sigmastar_attach(programmer);
	check(isp && isp->send && isp->cs && isp->on_board && serdb && mstar == 1, "attach: the debug port unlocked, MSTAR, send and cs go to the bridge");
	check(!isp->cs(true) && !isp->send(1, 3, (const unsigned char[]){ 0x9f }, id) && !isp->cs(false) &&
	      id[0] == 0xef && id[1] == 0x40 && id[2] == 0x18 && ends == 1, "READ ID through the bridge: ef 40 18");
	isp->cs(true);
	check(!isp->send(1, 1, (const unsigned char[]){ 0x9f }, id) && !isp->send(0, 1, NULL, id + 1) && !isp->send(0, 1, NULL, id + 2) &&
	      !isp->cs(false) && id[0] == 0xef && id[1] == 0x40 && id[2] == 0x18, "  a byte a call, as the SPI NAND driver: no byte lost to a second 0x11");
	isp->cs(true);
	check(!isp->send(4, sizeof(buf), (const unsigned char[]){ 0x03, 0x00, 0x12, 0x34 }, buf) && !isp->cs(false), "READ of 200 bytes");
	for (unsigned int i = 0; i < sizeof(buf); i++) same &= buf[i] == pattern(0x1234 + i);
	check(same && !bad, "  the data comes back in order");
	for (unsigned int i = 0; i < sizeof(wr); i++) wr[i] = (unsigned char)i;
	max_i2c = i2c_writes = 0;
	isp->cs(true);
	check(!isp->send(260, 0, wr, NULL) && nspi == 260 && !memcmp(spi, wr, 260), "a write of 260 bytes goes out whole");
	check(max_i2c == 64 && i2c_writes == 5 && !bad && !bad_requests, "  in transactions of 64 bytes (0x10 and 63), five of them");
	isp->cs(false);

	/* no SPI of its own: no chip search through it; through the bridge there is one */
	programmer = programmer_chosen();
	chip_search = 0;
	check(flash_cmd_init(&fc) < 0 && !chip_search, "flash_cmd_init without -m sigmastar: refused, the drivers never called");
	programmer = isp;
	check(flash_cmd_init(&fc) < 0 && chip_search == 2, "  through the bridge: the SPI NAND and SPI NOR search runs");
	programmer = programmer_chosen();

	/* 750K through -S: the attach stops */
	sigmastar_set_speed("750K");
	check(!sigmastar_attach(programmer), "-m sigmastar -S 750K: the attach stops at the clock");
	sigmastar_set_speed("100K");

	/* the bridge does not answer, or takes nothing: the hint, by STATE */
	booted = 1;
	state_requests = 0;
	check(!sigmastar_attach(programmer) && state_requests == 1, "a board that runs its console (every write fails): no bridge, STATE asked for the hint");
	booted = 0;
	bridge_on = 1;
	before = ends;
	check(sigmastar_attach(programmer) && ends == before + 1 && state_requests == 1,
	      "a bridge the app started at power-on: MSTAR refused, 0x12, and on (no hint)");
	bridge_on = 0;

	before = closes;
	check(!programmer_shutdown() && closes == before + 1 && port_back(), "programmer_shutdown: DTR off, released, cdc_acm has the port back");

	/* the CLI of the Flipper, nothing, another version, too short a transaction */
	mode = CLI;
	check(programmer_init(NULL) == -3 && !programmer && port_back(), "the CLI answers, not the app: refused, the port given back");
	mode = SILENT;
	check(programmer_init(NULL) == -3 && port_back(), "no answer at all: refused");
	mode = APP;
	version = 2;
	check(programmer_init(NULL) == -3 && port_back(), "protocol version 2: refused");
	version = 1;
	max_data = 32;
	check(programmer_init(NULL) == -3 && port_back(), "an app that takes 32 bytes a transaction: refused");
	max_data = 64;

	/* the first run since the app started: two empty packets wait */
	empty = 2;
	check(!programmer_init(NULL), "empty packets before HELLO: all read, the answer comes");
	programmer_shutdown();
	empty = 0;

	/* the hint when the app did start the bridge at power-on */
	isp_started = 1;
	check(!programmer_init(NULL), "opened again");
	state_requests = 0;
	booted = 1;
	check(!sigmastar_attach(programmer) && state_requests == 1, "the hint after a start at power-on: STATE asked");
	booted = 0;
	programmer_shutdown();

	/* auto never takes it */
	programmer_select("auto");
	before = opens;
	check(programmer_init(NULL) == -1 && opens == before, "auto, only a Flipper on USB: none found, the Flipper not opened");
	usbdevs[1].vid = 0x1a86; usbdevs[1].pid = 0x5512; nusbdevs = 2;
	check(!programmer_init(NULL) && programmer && !strcmp(programmer->key, "ch341a") && ch341a_opened && opens == before,
	      "auto, a Flipper and a CH341A: the CH341A, not \"several\"");
	programmer_shutdown();
	nusbdevs = 1;
	programmer_select("flipper");
	usbdevs[1].vid = 0x0483; usbdevs[1].pid = 0x5740; nusbdevs = 2;
	check(programmer_init(NULL) == -2 && opens == before, "-P flipper with two devices of 0483:5740: refused, none opened");
	nusbdevs = 0;
	check(programmer_init(NULL) == -1, "-P flipper with none: not found");
	nusbdevs = 1;

	/* Android: the device the USB manager opened, by its file descriptor */
	ms_usb_fd = 42; ms_usb_vid = 0x0483; ms_usb_pid = 0x5740;
	check(!programmer_init(NULL) && wrapped_fd == 42 && no_discovery, "Android: from its file descriptor");
	programmer_shutdown();
	ms_usb_fd = -1;

	serial_checks();

	if (!fail) printf("all flippersim checks passed\n");
	return fail;
}
