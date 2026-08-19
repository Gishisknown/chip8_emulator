CFLAGS=-std=c11 -Wall -Wextra -Werror
INCLUDES = C:/SDL/x86_64-w64-mingw32/include
LIBS = C:/SDL/x86_64-w64-mingw32/lib
all:
	gcc chip8.c -o chip8 $(CFLAGS) -I$(INCLUDES) -L$(LIBS) -lSDL3

debug:
	gcc chip8.c -o chip8 $(CFLAGS) -I$(INCLUDES) -L$(LIBS) -lSDL3 -DDEBUG