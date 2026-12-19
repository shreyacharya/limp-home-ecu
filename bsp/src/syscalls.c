/**
 * @file syscalls.c
 * @brief Minimal newlib system calls: there is no file system, and logging goes through bsp_log.
 */
#include <errno.h>
#include <sys/stat.h>

int _close(int fd)                       { (void)fd; errno = EBADF; return -1; }
int _lseek(int fd, int offset, int from) { (void)fd; (void)offset; (void)from; errno = ESPIPE; return -1; }
int _read(int fd, char *buf, int len)    { (void)fd; (void)buf; (void)len; errno = EBADF; return -1; }
int _write(int fd, const char *buf, int len) { (void)fd; (void)buf; return len; }
int _fstat(int fd, struct stat *st)      { (void)fd; st->st_mode = S_IFCHR; return 0; }
int _isatty(int fd)                      { (void)fd; return 1; }
