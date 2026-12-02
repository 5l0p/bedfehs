VERSION = 0.91
# use system flags.
CFLAGS += -I/usr/X11R6/include -I/usr/include/freetype2 
LDFLAGS += -L/usr/X11R6/lib -lX11 -lfontconfig -lXft 
CPPFLAGS += -DVERSION=\"${VERSION}\" -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=700L

# OpenBSD (uncomment)
#CFLAGS = -I/usr/X11R6/include -I/usr/X11R6/include/freetype2 ${CFLAGS}

all: bedfehs

bedfehs: *.c *.h
	cc -o $@ bedfehs.c ${CFLAGS} ${CPPFLAGS} ${LDFLAGS} 
