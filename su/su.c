#define _GNU_SOURCE
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/select.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <errno.h>

#define SOCK_PATH "/data/local/tmp/.sud.sock"

static int relay(int s) {
    fd_set r; int max = s + 1; char buf[8192];
    for (;;) {
        FD_ZERO(&r); FD_SET(0, &r); FD_SET(s, &r);
        if (select(max, &r, NULL, NULL, NULL) < 0) {
            if (errno == EINTR) continue;
            return 1;
        }
        if (FD_ISSET(0, &r)) {
            int n = read(0, buf, sizeof(buf));
            if (n <= 0) break;
            int off=0; while (off<n) { int w=write(s, buf+off, n-off); if (w<=0) return 1; off+=w; }
        }
        if (FD_ISSET(s, &r)) {
            int n = read(s, buf, sizeof(buf));
            if (n <= 0) break;
            int off=0; while (off<n) { int w=write(1, buf+off, n-off); if (w<=0) return 1; off+=w; }
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s < 0) return 11;
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    strncpy(a.sun_path, SOCK_PATH, sizeof(a.sun_path)-1);
    if (connect(s, (struct sockaddr*)&a, sizeof(a)) < 0) {
        fprintf(stderr, "su: connect %s: %s\n", SOCK_PATH, strerror(errno));
        return 12;
    }
    if (argc >= 3 && strcmp(argv[1], "-c") == 0) {
        /* 一次性命令：把所有参数拼成一行发给远端 sh */
        char line[8192]; int len = 0;
        for (int i = 2; i < argc; i++) {
            int n = snprintf(line+len, sizeof(line)-len, "%s%s", (i>2?" ":""), argv[i]);
            if (n < 0 || len + n >= (int)sizeof(line)) return 13;
            len += n;
        }
        if (write(s, line, len) != len) return 14;
        write(s, "\nexit\n", 6);
    }
    return relay(s);
}