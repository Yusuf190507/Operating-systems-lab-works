CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -O2
LDLIBS = -lrt -pthread

all: server client

server: server.c common.h
	$(CC) $(CFLAGS) server.c -o $@ $(LDLIBS)

client: client.c common.h
	$(CC) $(CFLAGS) client.c -o $@ $(LDLIBS)

clean:
	rm -f server client
