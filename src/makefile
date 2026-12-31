CC  = gcc
# -flto causes link errors
#CFLAGS = -std=c89 -Os -s -fomit-frame-pointer -flto -fno-ident -fno-asynchronous-unwind-tables
CFLAGS = -std=c89 -Os -s -fomit-frame-pointer       -fno-ident -fno-asynchronous-unwind-tables

ifeq ($(OS), Windows_NT)
    LDFLAGS = -s
    EXE     = me.exe

    #check to see if cygwin
    ifeq ($(findstring .exe,$(SHELL)),)
        LDFLAGS = -s
        EXE     = me
    endif
else
    UNAME_S := $(shell uname -s)
    ifeq ($(UNAME_S), Linux)
        LDFLAGS = -s
        EXE     = me
    endif
endif

OBJ =         \
	ansi.o    \
	basic.o   \
	buffer.o  \
	display.o \
	file.o    \
	fileio.o  \
	indent.o  \
	line.o    \
	main.o    \
	ntterm.o  \
	random.o  \
	region.o  \
	search.o  \
	syntax.o  \
	spawn.o   \
	utf8.o    \
	watch.o   \
	window.o  \
	word.o

all: $(EXE)

PREFIX  ?= /usr/local
BINDIR   = $(PREFIX)/bin
MANDIR   = $(PREFIX)/share/man/man1

install: $(EXE)
	install -d $(BINDIR) $(MANDIR)
	@if [ -e "$(BINDIR)/em" ] || [ -L "$(BINDIR)/em" ]; then \
		echo "Replacing existing $(BINDIR)/em"; \
		rm -f "$(BINDIR)/em"; \
	fi
	install -m 0755 $(EXE) $(BINDIR)/me
	install -m 0755 $(EXE) $(BINDIR)/em
	install -m 0644 em.1 $(MANDIR)/em.1
	ln -sf em.1 $(MANDIR)/me.1

uninstall:
	rm -f $(BINDIR)/me $(BINDIR)/em $(MANDIR)/em.1 $(MANDIR)/me.1

.PHONY: all clean install uninstall

$(EXE): $(OBJ)
	$(CC) -o $(EXE) $(OBJ) $(LDFLAGS)

ansi.o:     ansi.c     ed.h
basic.o:    basic.c    ed.h
buffer.o:   buffer.c   ed.h
display.o:  display.c  ed.h
file.o:     file.c     ed.h
fileio.o:   fileio.c   ed.h
indent.o:   indent.c   ed.h
line.o:     line.c     ed.h
main.o:     main.c     ed.h
ntterm.o:   ntterm.c   ed.h
random.o:   random.c   ed.h
region.o:   region.c   ed.h
search.o:   search.c   ed.h
syntax.o:   syntax.c   ed.h syntax.h
spawn.o:    spawn.c    ed.h
utf8.o:     utf8.c     ed.h
watch.o:    watch.c    ed.h
window.o:   window.c   ed.h
word.o:     word.c     ed.h

clean:
	rm -f $(OBJ) me
