#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <pid>\n", argv[0]); return 1; }
    pid_t pid = atoi(argv[1]);
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/mem", pid);
    int fd = open(path, O_RDONLY);
    if (fd < 0) { perror("open mem"); return 2; }

    setvbuf(stdout, nullptr, _IONBF, 0);
    char line[256];
    while (fgets(line, sizeof(line), stdin)) {
        if (line[0] == 'Q') break;
        if (line[0] != 'R') continue;
        unsigned long long addr = 0; size_t size = 0;
        if (sscanf(line + 1, "%llx %zu", &addr, &size) != 2) { printf("ERR\n"); continue; }
        if (size > 4096) size = 4096;
        unsigned char buf[4096];
        ssize_t n = pread(fd, buf, size, (off_t)addr);
        if (n < 0) { printf("ERR\n"); continue; }
        printf("OK %zd\n", n);
        fwrite(buf, 1, (size_t)n, stdout);
        fflush(stdout);
    }
    close(fd);
    return 0;
}
