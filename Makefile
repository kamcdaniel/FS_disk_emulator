CC = gcc
CFLAGS = -Wall -g

PROG = tinyFSDemo
OBJS = tinyFSDemo.o tinyFS.o libDisk.o

all: $(PROG) diskTest

$(PROG): $(OBJS)
	$(CC) $(CFLAGS) -o $(PROG) $(OBJS)

tinyFSDemo.o: tinyFSDemo.c tinyFS.h TinyFS_errno.h
	$(CC) $(CFLAGS) -c -o $@ $<

tinyFS.o: tinyFS.c tinyFS.h libDisk.h TinyFS_errno.h
	$(CC) $(CFLAGS) -c -o $@ $<

libDisk.o: libDisk.c libDisk.h tinyFS.h
	$(CC) $(CFLAGS) -c -o $@ $<

diskTest: diskTest.c libDisk.o
	$(CC) $(CFLAGS) -o $@ diskTest.c libDisk.o

clean:
	rm -f $(PROG) diskTest *.o
