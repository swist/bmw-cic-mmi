/* The logs' size in the car: a log file that has grown past CPL_LOG_MAX becomes <name>.old, in place of the one before, and a
 * new one is begun. Both are collected by the install stick. Where a file is written by a thread of its own, that thread does
 * it: nobody else waits. Plain C with the file calls declared by whoever includes this (CPPlugin has no libc headers). */
#ifndef CPL_LOG_TURN_H
#define CPL_LOG_TURN_H

#ifndef CPL_LOG_MAX
#define CPL_LOG_MAX (4L * 1024 * 1024)   /* about half an hour of cicplay.log */
#endif

/* 1: path can be opened anew. Otherwise it stays, and grows. */
static int cpl_log_aside(const char *path)
{
    char old[128];
    unsigned n = 0, k = 0;
    while (path[n] && n < sizeof(old) - 5) {
        old[n] = path[n];
        n++;
    }
    if (path[n])
        return 0;
    for (; ".old"[k]; k++)
        old[n++] = ".old"[k];
    old[n] = 0;
    return rename(path, old) == 0 || access(path, 0) != 0;
}
#ifdef CPL_LOG_TURN_FD
#include <sys/stat.h>
/* For a file that stays open: fd goes on as the new file. 1 if it was turned. If path is another file by now (another
 * process turned it), that one stays, and fd only follows it. */
static int cpl_log_turn(int fd, const char *path)
{
    struct stat a, b;
    int f;
    if (lseek(fd, 0, SEEK_END) <= CPL_LOG_MAX)
        return 0;
    if (fstat(fd, &a) == 0 && stat(path, &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino && !cpl_log_aside(path))
        return 0;
    f = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (f < 0)
        return 0;                 /* goes on in the old one */
    dup2(f, fd);
    close(f);
    return 1;
}
#endif
#endif
