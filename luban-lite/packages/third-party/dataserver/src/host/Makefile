CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -Wall -Wextra -Werror -pthread -I..
UPSTREAM := ../../Project2
CIVET_CFLAGS = $(filter-out -Werror,$(CFLAGS)) -w -I../../include

all: dataserver_c remoteClient

dataserver_c: ../dataserver.c ../dataserver.h ../dsstat.c ../dsstat.h ../netmon.h main_host.c ../d211adasweb.c
	$(CC) $(CIVET_CFLAGS) -c -o civet.o ../d211adasweb.c
	$(CC) $(CFLAGS) -DDATASERVER_HTTP -I../../include -o $@ ../dataserver.c ../dsstat.c main_host.c civet.o -ldl -lm

MISALIGN_FLAGS = -fsanitize=undefined -fno-sanitize-recover=alignment -fno-omit-frame-pointer

dataserver_c_misalign: ../dataserver.c ../dataserver.h ../dsstat.c ../dsstat.h ../netmon.h main_host.c ../d211adasweb.c
	$(CC) $(CIVET_CFLAGS) $(MISALIGN_FLAGS) -c -o civet_mis.o ../d211adasweb.c
	$(CC) $(CFLAGS) $(MISALIGN_FLAGS) -DHEAP4 -DDATASERVER_HTTP -I../../include -o $@ ../dataserver.c ../dsstat.c main_host.c civet_mis.o -ldl -lm -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc

test_format: ../dataserver.c ../dsstat.c ../dsstat.h ../netmon.h test_format.c
	$(CC) $(CFLAGS) -o $@ ../dataserver.c ../dsstat.c test_format.c

remoteClient:
	$(MAKE) -C $(UPSTREAM) client
	cp $(UPSTREAM)/remoteClient $@

# a sanitizer makes every stack frame several times larger, so the worker threads of these builds get
# 256 KB instead of 64 KB; the margin of the real 64 KB is checked on its own with gcc -fstack-usage
asan: CIVET_CFLAGS += -DUSE_STACK_SIZE=262144
asan: CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
asan: clean-server dataserver_c

tsan: CIVET_CFLAGS += -DUSE_STACK_SIZE=262144
tsan: CFLAGS += -fsanitize=thread
tsan: clean-server dataserver_c

clean-server:
	rm -f dataserver_c dataserver_c_misalign test_format civet.o civet_mis.o

clean: clean-server
	rm -f remoteClient
	$(MAKE) -C $(UPSTREAM) clean

.PHONY: all asan tsan clean clean-server
