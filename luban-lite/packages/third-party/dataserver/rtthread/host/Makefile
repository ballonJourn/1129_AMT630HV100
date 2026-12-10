CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -Wall -Wextra -Werror -pthread -I..
UPSTREAM := ../../Project2
CIVET_CFLAGS = $(filter-out -Werror,$(CFLAGS)) -w -I../../include

all: dataserver_c remoteClient

dataserver_c: ../dataserver.c ../dataserver.h ../dsstat.c ../dsstat.h ../netmon.h main_host.c ../../src/d211adasweb.c
	$(CC) $(CIVET_CFLAGS) -c -o civet.o ../../src/d211adasweb.c
	$(CC) $(CFLAGS) -DDATASERVER_HTTP -I../../include -o $@ ../dataserver.c ../dsstat.c main_host.c civet.o -ldl -lm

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
	rm -f dataserver_c test_format civet.o

clean: clean-server
	rm -f remoteClient
	$(MAKE) -C $(UPSTREAM) clean

.PHONY: all asan tsan clean clean-server
