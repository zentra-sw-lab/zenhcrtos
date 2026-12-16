#ifndef _SYS_TERMIOS_H_
#define _SYS_TERMIOS_H_

#include <stdint.h>
#include <errno.h>
#include <sys/types.h>
#include <generated/br2_autoconf.h>

#ifdef CONFIG_VFS_SUPPORT_TERMIOS

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned int tcflag_t;
typedef unsigned int speed_t;
typedef unsigned char cc_t;

#ifndef NCCS
#define NCCS 32
#endif

struct termios {
  tcflag_t c_iflag;
  tcflag_t c_oflag;
  tcflag_t c_cflag;
  tcflag_t c_lflag;
  cc_t c_line;
  cc_t c_cc[NCCS];
  speed_t c_ispeed;
  speed_t c_ospeed;
};

/* Speed settings */
#define B0        0
#define B50       50
#define B75       75
#define B110      110
#define B134      134
#define B150      150
#define B200      200
#define B300      300
#define B600      600
#define B1200     1200
#define B1800     1800
#define B2400     2400
#define B4800     4800
#define B9600     9600
#define B19200    19200
#define B38400    38400
#define B57600    57600
#define B115200   115200
#define B230400   230400
#define B460800   460800
#define B921600   921600
#define B1000000  1000000
#define B1500000  1500000
#define B2000000  2000000
#define B3000000  3000000
#define B4000000  4000000

/* Character size */
#define CS5   0x00000000
#define CS6   0x00000100
#define CS7   0x00000200
#define CS8   0x00000300
#define CSIZE 0x00000300

/* Control modes - c_cflag */
#define CSTOPB   0x00000400
#define CREAD    0x00000080
#define CLOCAL   0x00000800
#define PARENB   0x00001000
#define PARODD   0x00002000
#define HUPCL    0x00000400

/* Input modes - c_iflag */
#define IGNBRK   0x00000001
#define BRKINT   0x00000002
#define IGNPAR   0x00000004
#define PARMRK   0x00000008
#define INPCK    0x00000010
#define ISTRIP   0x00000020
#define INLCR    0x00000040
#define IGNCR    0x00000080
#define ICRNL    0x00000100
#define IXON     0x00000200
#define IXOFF    0x00000400

/* Output modes - c_oflag */
#define OPOST    0x00000001
#define ONLCR    0x00000002
#define OCRNL    0x00000008
#define ONOCR    0x00000010
#define ONLRET   0x00000020

/* Local modes - c_lflag */
#define ECHO     0x00000008
#define ECHONL   0x00000040
#define ICANON   0x00000002
#define ISIG     0x00000001
#define IEXTEN   0x00000400
#define NOFLSH   0x00000080
#define TOSTOP   0x00000100

/* BSD/Linux extension - hardware flow control */
#if defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || defined(__HCRTOS__)
#define CRTSCTS  0x80000000
#endif

/* tcsetattr actions */
#define TCSANOW   0
#define TCSADRAIN 1
#define TCSAFLUSH 2

/* tcflush queue selector */
#define TCIFLUSH  0
#define TCOFLUSH  1
#define TCIOFLUSH 2

/* Function declarations */
int tcgetattr(int fd, struct termios *termios_p);
int tcsetattr(int fd, int optional_actions, const struct termios *termios_p);
int tcflush(int fd, int queue_selector);
int cfsetospeed(struct termios *termios_p, speed_t speed);
int cfsetispeed(struct termios *termios_p, speed_t speed);
speed_t cfgetospeed(const struct termios *termios_p);
speed_t cfgetispeed(const struct termios *termios_p);
int tcsendbreak(int fd, int duration);

/* BSD/Linux extensions */
#if defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || defined(__HCRTOS__)
int cfsetspeed(struct termios *termios_p, speed_t speed);
void cfmakeraw(struct termios *termios_p);
#endif

#ifdef __cplusplus
}
#endif

#endif

#endif /* _SYS_TERMIOS_H_ */
