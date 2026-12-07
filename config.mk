VERSION = 1.0

PREFIX     = /usr/local
MANPREFIX  = $(PREFIX)/share/man

CC     = gcc
CFLAGS = -std=c99 -Wall -Wextra -O3 -march=native -mtune=native \
         -flto -D_FILE_OFFSET_BITS=64 -D_GNU_SOURCE
LDFLAGS = -flto

ifeq ($(DEBUG),1)
CFLAGS += -g -O0 -fsanitize=address,undefined
LDFLAGS += -fsanitize=address,undefined
endif
