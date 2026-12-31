CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -Wpedantic -std=c11
CPPFLAGS ?= -D_POSIX_C_SOURCE=200809L

.PHONY: all clean

all: netwatch

netwatch: main.o timer.o
	$(CC) $(LDFLAGS) -o $@ $^

main.o: main.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

timer.o: timer.S
	$(CC) -c -o $@ $<

clean:
	$(RM) netwatch main.o timer.o
