#include <errno.h>
#include <getopt.h>
#include <netdb.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

extern int monitor_now_ns(uint64_t *now);
extern uint64_t monitor_deadline_ns(uint64_t started_ns,
                                    unsigned int timeout_ms);
extern uint64_t monitor_elapsed_ns(uint64_t started_ns, uint64_t finished_ns);
extern int monitor_try_connect(const struct sockaddr *address,
                               socklen_t address_length, int socket_type,
                               uint64_t deadline_ns);

struct endpoint {
    const char *host;
    const char *port;
};

static void usage(const char *program)
{
    fprintf(stderr,
            "Usage: %s [-i interval-seconds] [-t timeout-ms] "
            "[-c checks] HOST PORT [HOST PORT ...]\n",
            program);
}

static unsigned long parse_option(const char *text, unsigned long minimum,
                                  unsigned long maximum, const char *name)
{
    char *end = NULL;
    errno = 0;
    unsigned long value = strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        value < minimum || value > maximum) {
        fprintf(stderr, "Invalid %s: %s\n", name, text);
        exit(EXIT_FAILURE);
    }
    return value;
}

static int probe(const struct endpoint *endpoint, unsigned int timeout_ms,
                 uint64_t *latency_ns, char *reason, size_t reason_size)
{
    struct addrinfo hints = {
        .ai_family = AF_UNSPEC,
        .ai_socktype = SOCK_STREAM,
        .ai_protocol = IPPROTO_TCP,
    };
    struct addrinfo *addresses = NULL;
    int lookup = getaddrinfo(endpoint->host, endpoint->port, &hints, &addresses);
    if (lookup != 0) {
        snprintf(reason, reason_size, "%s", gai_strerror(lookup));
        return 0;
    }

    uint64_t started_ns;
    if (monitor_now_ns(&started_ns) != 0) {
        int saved_errno = errno;
        freeaddrinfo(addresses);
        errno = saved_errno;
        return -2;
    }
    uint64_t deadline_ns = monitor_deadline_ns(started_ns, timeout_ms);
    int outcome = 0;
    int last_error = 0;
    bool timed_out = false;

    for (struct addrinfo *address = addresses; address != NULL;
         address = address->ai_next) {
        int connected = monitor_try_connect(
            address->ai_addr, address->ai_addrlen,
            address->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, deadline_ns);
        if (connected == -2) {
            int saved_errno = errno;
            freeaddrinfo(addresses);
            errno = saved_errno;
            return -2;
        }
        if (connected == 1) {
            outcome = 1;
        } else if (connected == -1) {
            timed_out = true;
        } else {
            last_error = errno;
        }

        if (outcome != 0 || timed_out) {
            break;
        }
    }

    freeaddrinfo(addresses);
    uint64_t finished_ns;
    if (monitor_now_ns(&finished_ns) != 0) {
        return -2;
    }
    *latency_ns = monitor_elapsed_ns(started_ns, finished_ns);
    if (outcome != 0) {
        return 1;
    }
    if (timed_out) {
        snprintf(reason, reason_size, "connection timed out");
    } else if (last_error != 0) {
        snprintf(reason, reason_size, "%s", strerror(last_error));
    } else {
        snprintf(reason, reason_size, "no usable address");
    }
    return 0;
}

int main(int argc, char **argv)
{
    unsigned long interval_seconds = 5;
    unsigned long timeout_ms = 2000;
    unsigned long checks = 0;
    int option;

    while ((option = getopt(argc, argv, "i:t:c:h")) != -1) {
        switch (option) {
        case 'i':
            interval_seconds = parse_option(optarg, 1, 86400, "interval");
            break;
        case 't':
            timeout_ms = parse_option(optarg, 1, 60000, "timeout");
            break;
        case 'c':
            checks = parse_option(optarg, 1, 1000000, "check count");
            break;
        case 'h':
            usage(argv[0]);
            return EXIT_SUCCESS;
        default:
            usage(argv[0]);
            return EXIT_FAILURE;
        }
    }

    int remaining = argc - optind;
    if (remaining < 2 || remaining % 2 != 0) {
        usage(argv[0]);
        return EXIT_FAILURE;
    }

    size_t endpoint_count = (size_t)remaining / 2;
    struct endpoint *endpoints = calloc(endpoint_count, sizeof(*endpoints));
    if (endpoints == NULL) {
        perror("calloc");
        return EXIT_FAILURE;
    }
    for (size_t i = 0; i < endpoint_count; ++i) {
        endpoints[i].host = argv[optind + (int)(i * 2)];
        endpoints[i].port = argv[optind + (int)(i * 2) + 1];
        (void)parse_option(endpoints[i].port, 1, 65535, "port");
    }

    unsigned long check_number = 0;
    while (checks == 0 || check_number < checks) {
        ++check_number;
        for (size_t i = 0; i < endpoint_count; ++i) {
            uint64_t latency_ns = 0;
            char reason[128] = "";
            int result = probe(&endpoints[i], (unsigned int)timeout_ms,
                               &latency_ns, reason, sizeof(reason));
            if (result == -2) {
                perror("clock_gettime");
                free(endpoints);
                return EXIT_FAILURE;
            }
            if (result == 1) {
                printf("check %lu %s:%s UP %.2f ms\n", check_number,
                       endpoints[i].host, endpoints[i].port,
                       (double)latency_ns / 1000000.0);
            } else {
                printf("check %lu %s:%s DOWN (%s)\n", check_number,
                       endpoints[i].host, endpoints[i].port, reason);
            }
            fflush(stdout);
        }

        if (checks != 0 && check_number >= checks) {
            break;
        }
        struct timespec delay = {
            .tv_sec = (time_t)interval_seconds,
            .tv_nsec = 0,
        };
        while (nanosleep(&delay, &delay) != 0) {
            if (errno != EINTR) {
                perror("nanosleep");
                free(endpoints);
                return EXIT_FAILURE;
            }
        }
    }

    free(endpoints);
    return EXIT_SUCCESS;
}
