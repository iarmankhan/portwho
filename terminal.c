#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

uint64_t pw_tty(void) {
    struct stat input, output;
    pid_t foreground = tcgetpgrp(STDIN_FILENO);
    if (foreground != getpgrp() && !(foreground < 0 && errno == ENOTTY)) return 0;
    return isatty(STDIN_FILENO) && isatty(STDOUT_FILENO)
        && !fstat(STDIN_FILENO, &input) && !fstat(STDOUT_FILENO, &output)
        && input.st_rdev == output.st_rdev;
}

uint64_t pw_width(void) {
    struct winsize size = {0};
    ioctl(STDOUT_FILENO, TIOCGWINSZ, &size);
    return size.ws_col ? size.ws_col : 80;
}

uint64_t pw_height(void) {
    struct winsize size = {0};
    ioctl(STDOUT_FILENO, TIOCGWINSZ, &size);
    return size.ws_row ? size.ws_row : 24;
}

static int read_byte(int ms) {
    struct pollfd fd = { .fd = STDIN_FILENO, .events = POLLIN };
    unsigned char ch;
    int n = poll(&fd, 1, ms);
    if (!n) return 0;
    if (n < 0 || !(fd.revents & POLLIN) || read(fd.fd, &ch, 1) != 1) return 3;
    return ch;
}

static int escape_key(void) {
    int prefix = read_byte(60);
    if (!prefix) return 27;
    if (prefix == '[' || prefix == 'O') {
        int key = read_byte(60);
        if (key == 'A') return 256;
        if (key == 'B') return 257;
        // Consume a bracketed paste before returning to the dashboard. A flush
        // alone can leave a later chunk queued as shortcuts or shell input.
        if (key == '2' && read_byte(60) == '0' && read_byte(60) == '0' && read_byte(60) == '~') {
            const char end[] = "\033[201~";
            size_t matched = 0;
            while (end[matched]) {
                int next = read_byte(150);
                if (next == 0 || next == 3) {
                    tcflush(STDIN_FILENO, TCIFLUSH);
                    break;
                }
                matched = next == end[matched] ? matched + 1 : (next == 27);
                sigset_t pending;
                if (sigpending(&pending) || sigismember(&pending, SIGTERM)
                    || sigismember(&pending, SIGINT) || sigismember(&pending, SIGHUP)) return 3;
            }
            return 258;
        }
    }
    return 0;
}

// Leave the terminal in its normal mode during scans and while opening a
// project. Defer external termination only until the input mode is restored.
uint64_t pw_key(uint64_t timeout) {
    struct termios saved;
    if (!pw_tty() || tcgetattr(STDIN_FILENO, &saved)) return 3;
    struct termios mode = saved;
    mode.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
    mode.c_cc[VMIN] = 1;
    mode.c_cc[VTIME] = 0;
    const int signals[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGTSTP, SIGTTOU};
    sigset_t mask, before, pending;
    sigemptyset(&mask);
    for (size_t i = 0; i < sizeof signals / sizeof *signals; ++i) sigaddset(&mask, signals[i]);
    if (sigprocmask(SIG_BLOCK, &mask, &before)) return 3;
    int key = 3;
    // Confirmations (timeout == 0) require a fresh key after the preview.
    if (!tcsetattr(STDIN_FILENO, timeout ? TCSANOW : TCSAFLUSH, &mode)) {
        (void)write(STDOUT_FILENO, "\033[?2004h", 8);
        for (;;) {
            int ms = timeout && timeout < 100 ? (int)timeout : 100;
            key = read_byte(ms);
            if (sigpending(&pending)) key = 3;
            else for (size_t i = 0; i < sizeof signals / sizeof *signals; ++i)
                if (sigismember(&pending, signals[i])) key = 3;
            if (key || (timeout && (timeout -= ms) == 0)) break;
        }
        if (key == 27) key = escape_key();
        (void)write(STDOUT_FILENO, "\033[?2004l", 8);
        while (tcsetattr(STDIN_FILENO, TCSANOW, &saved)) {
            if (errno != EINTR) { key = 3; break; }
        }
    }
    sigprocmask(SIG_SETMASK, &before, NULL);
    return key;
}
