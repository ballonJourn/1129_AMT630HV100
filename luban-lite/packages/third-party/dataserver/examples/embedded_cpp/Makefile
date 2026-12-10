# 
# Copyright (c) 2013 No Face Press, LLC
# License http://opensource.org/licenses/mit-license.php MIT License
#

#This makefile is used to test the other Makefiles


PROG = embedded_cpp
SRC = embedded_cpp.cpp

TOP = ../..
D211ADASWEB_LIB = libd211adasweb.a

CFLAGS = -I$(TOP)/include $(COPT)
LIBS = -lpthread

include $(TOP)/resources/Makefile.in-os

ifeq ($(TARGET_OS),LINUX) 
	LIBS += -ldl -lrt
endif
ifdef WITH_ZLIB
	LIBS += -lz
endif

all: $(PROG)

$(PROG): $(D211ADASWEB_LIB) $(SRC)
	$(CXX) -o $@ $(CFLAGS) $(LDFLAGS) $(SRC) $(D211ADASWEB_LIB) $(LIBS)

$(D211ADASWEB_LIB):
	$(MAKE) -C $(TOP) clean lib WITH_CPP=1
	cp $(TOP)/$(D211ADASWEB_LIB) .

clean:
	rm -f $(D211ADASWEB_LIB) $(PROG)

.PHONY: all clean
