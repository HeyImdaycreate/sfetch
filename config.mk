VERSION = 1.0

PREFIX     = /usr/local
MANPREFIX  = $(PREFIX)/share/man

CC     = cc
CFLAGS = -std=c99 -Wall -Wextra -O3 -march=native -mtune=native \
         -flto -D_FILE_OFFSET_BITS=64
LDFLAGS = -flto
