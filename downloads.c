#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static void download(const char *output, const char *url,
                     const char *timeout, int has_timeout)
{
    if (has_timeout) {
        execlp("curl", "curl", "-m", timeout, "-o", output, "-s", url,
               (char *)NULL);
    } else {
        execlp("curl", "curl", "-o", output, "-s", url, (char *)NULL);
    }

    /* exec only returns if it fails. Do not run the parent's loop. */
    perror("execlp");
    _exit(1);
}

static int reap_one(void)
{
    pid_t pid;

    do {
        pid = wait(NULL);
    } while (pid == -1 && errno == EINTR);

    if (pid == -1) {
        perror("wait");
        return 0;
    }
    return 1;
}

int main(int argc, char *argv[])
{
    FILE *input;
    char *end;
    long limit;
    char line[4096];
    char output[4096], url[4096], timeout[4096];
    int active = 0;
    int line_number = 0;
    int result = EXIT_SUCCESS;

    if (argc != 3) {
        fprintf(stderr, "Usage: %s request_file max_processes\n", argv[0]);
        return EXIT_FAILURE;
    }

    errno = 0;
    limit = strtol(argv[2], &end, 10);
    if (errno == ERANGE || end == argv[2] || *end != '\0' ||
        limit < 1 || limit > INT_MAX) {
        fprintf(stderr, "max_processes must be a positive integer\n");
        return EXIT_FAILURE;
    }

    input = fopen(argv[1], "r");
    if (input == NULL) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }

    while (fgets(line, sizeof line, input) != NULL) {
        int fields;
        pid_t pid;

        line_number++;
        fields = sscanf(line, "%4095s %4095s %4095s", output, url, timeout);
        if (fields < 2) {
            fprintf(stderr, "Invalid request on line #%d\n", line_number);
            result = EXIT_FAILURE;
            continue;
        }

        /* If full, wait for whichever child finishes first. */
        if (active == limit) {
            if (!reap_one()) {
                result = EXIT_FAILURE;
                break;
            }
            active--;
        }

        pid = fork();
        if (pid == -1) {
            perror("fork");
            result = EXIT_FAILURE;
            break;
        }
        if (pid == 0) {
            /* Close the child's descriptor without touching stdio's buffer. */
            close(fileno(input));
            download(output, url, timeout, fields == 3);
        }

        active++;
        printf("process %ld processing line #%d\n", (long)pid, line_number);
        fflush(stdout);
    }

    if (ferror(input)) {
        perror(argv[1]);
        result = EXIT_FAILURE;
    }
    fclose(input);

    /* At EOF, there can still be children running. */
    while (active > 0) {
        if (!reap_one()) {
            result = EXIT_FAILURE;
            break;
        }
        active--;
    }

    return result;
}
