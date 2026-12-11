CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -Wall -Wextra -Werror -pthread -I..
UPSTREAM := ../../Project2
CIVET_CFLAGS = $(filter-out -Werror,$(CFLAGS)) -w -I../../include

all: dataserver_c remoteClient

dataserver_c: ../dataserver.c ../dataserver.h ../dsstat.c ../dsstat.h ../netmon.h main_host.c ../../src/d211adasweb.c
	$(CC) $(CIVET_CFLAGS) -c -o civet.o ../../src/d211adasweb.c
	$(CC) $(CFLAGS) -DDATASERVER_HTTP -I../../include -o $@ ../dataserver.c ../dsstat.c main_host.c civet.o -ldl -lm

MISALIGN_FLAGS = -fsanitize=undefined -fno-sanitize-recover=alignment -fno-omit-frame-pointer

dataserver_c_misalign: ../dataserver.c ../dataserver.h ../dsstat.c ../dsstat.h ../netmon.h main_host.c ../../src/d211adasweb.c
	$(CC) $(CIVET_CFLAGS) $(MISALIGN_FLAGS) -c -o civet_mis.o ../../src/d211adasweb.c
	$(CC) $(CFLAGS) $(MISALIGN_FLAGS) -DHEAP4 -DDATASERVER_HTTP -I../../include -o $@ ../dataserver.c ../dsstat.c main_host.c civet_mis.o -ldl -lm -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc

# Lua 5.4 (no io/os/package/debug library) and Duktape on the host, to test the script directory.
# The nommap variant reads server pages into memory, like the board does.
TP        := ../../src/third_party
LUA_FILES := $(addprefix $(TP)/lua-5.4.3/src/,$(addsuffix .c,lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio lauxlib lbaselib lcorolib ltablib lstrlib lmathlib lutf8lib ldblib linit))
DUK_FILE  := $(TP)/duktape-1.8.0/src/duktape.c
SCRIPT_INC  = -I$(TP) -I$(TP)/lua-5.4.3/src -I$(TP)/duktape-1.8.0/src
SCRIPT_DEFS = -DUSE_LUA -DUSE_DUKTAPE -DNO_DLOPEN -DUSE_STACK_SIZE=262144 -DLUAI_MAXCCALLS=100

define script_target
$(1): ../dataserver.c ../dataserver.h ../dsstat.c main_host.c ../../src/d211adasweb.c ../../src/mod_lua.inl ../../src/mod_duktape.inl $(LUA_FILES) $(DUK_FILE) $(TP)/d211adasweb_lua.h
	rm -rf $(1).d && mkdir -p $(1).d
	cd $(1).d && $(CC) $(CIVET_CFLAGS) $(SCRIPT_INC) -DLUAI_MAXCCALLS=100 -c $(addprefix ../,$(LUA_FILES)) ../$(DUK_FILE)
	$(CC) $(CIVET_CFLAGS) $(SCRIPT_DEFS) $(2) $(SCRIPT_INC) -c -o $(1).d/civet.o ../../src/d211adasweb.c
	$(CC) $(CFLAGS) -DDATASERVER_HTTP -I../../include -o $$@ ../dataserver.c ../dsstat.c main_host.c $(1).d/*.o -ldl -lm
endef
$(eval $(call script_target,dataserver_c_script,))
$(eval $(call script_target,dataserver_c_script_nommap,-DDS_LSP_NO_MMAP))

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
	rm -f dataserver_c dataserver_c_misalign dataserver_c_script dataserver_c_script_nommap test_format civet.o civet_mis.o
	rm -rf dataserver_c_script.d dataserver_c_script_nommap.d

clean: clean-server
	rm -f remoteClient
	$(MAKE) -C $(UPSTREAM) clean

.PHONY: all asan tsan clean clean-server
