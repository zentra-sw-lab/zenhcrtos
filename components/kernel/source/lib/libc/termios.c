#include <sys/termios.h>
#include <errno.h>

int tcgetattr(int fd, struct termios *termios_p) {
  (void)fd;
  (void)termios_p;
  errno = ENOSYS;
  return -1;
}

int tcsetattr(int fd, int optional_actions, const struct termios *termios_p) {
  (void)fd;
  (void)optional_actions;
  (void)termios_p;
  errno = ENOSYS;
  return -1;
}

int tcflush(int fd, int queue_selector) {
  (void)fd;
  (void)queue_selector;
  errno = ENOSYS;
  return -1;
}

int cfsetospeed(struct termios *termios_p, speed_t speed) {
  if (!termios_p) {
    errno = EINVAL;
    return -1;
  }
  termios_p->c_ospeed = speed;
  return 0;
}

int cfsetispeed(struct termios *termios_p, speed_t speed) {
  if (!termios_p) {
    errno = EINVAL;
    return -1;
  }
  termios_p->c_ispeed = speed;
  return 0;
}

void cfmakeraw(struct termios *termios_p) {
  if (!termios_p) {
    return;
  }
  termios_p->c_iflag = 0;
  termios_p->c_oflag = 0;
  termios_p->c_lflag = 0;
}

speed_t cfgetispeed(const struct termios *p)
{
  return p ? p->c_ispeed : B0;
}

speed_t cfgetospeed(const struct termios *p)
{
    return p ? p->c_ospeed : B0;
}
