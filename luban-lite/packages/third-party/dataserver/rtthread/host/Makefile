CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -Wall -Wextra -Werror -pthread -I..
UPSTREAM := ../../Project2

all: dataserver_c dataserver_http_c remoteClient

dataserver_c: ../dataserver.c ../dataserver.h ../dsstat.c ../dsstat.h ../netmon.h main_host.c
	$(CC) $(CFLAGS) -o $@ ../dataserver.c ../dsstat.c main_host.c

CIVET_CFLAGS := -std=gnu99 -O2 -pthread -w -I.. -I../../include -I../../src

civet.o: ../dataserver_civet.c ../../src/d211adasweb.c
	$(CC) $(CIVET_CFLAGS) -c -o $@ ../dataserver_civet.c

dataserver_http_c: ../dataserver_http.c ../dataserver_http.h main_http_host.c civet.o
	$(CC) $(CFLAGS) -I../../include -o $@ ../dataserver_http.c main_http_host.c civet.o -ldl -lm

test_format: ../dataserver.c ../dsstat.c ../dsstat.h ../netmon.h test_format.c
	$(CC) $(CFLAGS) -o $@ ../dataserver.c ../dsstat.c test_format.c

remoteClient:
	$(MAKE) -C $(UPSTREAM) client
	cp $(UPSTREAM)/remoteClient $@

asan: CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
asan: clean-server dataserver_c

tsan: CFLAGS += -fsanitize=thread
tsan: clean-server dataserver_c

clean-server:
	rm -f dataserver_c dataserver_http_c civet.o test_format

clean: clean-server
	rm -f remoteClient
	$(MAKE) -C $(UPSTREAM) clean

.PHONY: all asan tsan clean clean-server
