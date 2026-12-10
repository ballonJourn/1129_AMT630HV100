

#This makefile is used to test the other Makefiles


PROG = rest_server
SRC = rest.c cJSON/cJSON.c cJSON/cJSON_Utils.c

TOP = ../..
D211ADASWEB_LIB = libd211adasweb.a

CFLAGS = -I$(TOP)/include -IcJSON $(COPT) -DNO_FILES -DMG_EXPERIMENTAL_INTERFACES
LIBS = -lpthread

include $(TOP)/resources/Makefile.in-os

ifeq ($(TARGET_OS),LINUX)
	LIBS += -ldl
endif

all: $(PROG)

$(PROG): $(D211ADASWEB_LIB) $(SRC)
	$(CC) -o $@ $(CFLAGS) $(LDFLAGS) $(SRC) $(D211ADASWEB_LIB) $(LIBS)

$(D211ADASWEB_LIB):
	$(MAKE) -C $(TOP) WITH_IPV6=1 WITH_WEBSOCKET=1 COPT='-DNO_SSL -DMG_EXPERIMENTAL_INTERFACES' clean lib
	cp $(TOP)/$(D211ADASWEB_LIB) .

clean:
	rm -f $(D211ADASWEB_LIB) $(PROG)

.PHONY: all clean

