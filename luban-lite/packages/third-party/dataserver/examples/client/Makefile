
TOP = ../..

PROG = client
SRC = client.c $(TOP)/src/d211adasweb.c

CFLAGS = -I$(TOP)/include -DOPENSSL_API_1_1 -DCRYPTO_LIB=\"libcrypto.so.1.1\" -DSSL_LIB=\"libssl.so.1.1\" $(COPT)
LIBS = -lpthread

include $(TOP)/resources/Makefile.in-os

ifeq ($(TARGET_OS),LINUX)
	LIBS += -ldl
endif

all: $(PROG)

$(PROG): $(D211ADASWEB_LIB) $(SRC)
	$(CC) -o $@ $(CFLAGS) $(LDFLAGS) $(SRC) $(D211ADASWEB_LIB) $(LIBS)

$(D211ADASWEB_LIB):
	$(MAKE) -C $(TOP) WITH_IPV6=1 clean lib
	cp $(TOP)/$(D211ADASWEB_LIB) .

clean:
	rm -f $(D211ADASWEB_LIB) $(PROG)

.PHONY: all clean

