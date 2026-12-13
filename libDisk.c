#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>

#include "tinyFS.h"

/* This functions opens a regular UNIX file and designates the first nBytes
of it as space for the emulated disk. If nBytes is not exactly a multiple
of BLOCKSIZE then the disk size will be the closest multiple of BLOCKSIZE
that is lower than nByte (but greater than 0) If nBytes is less than
BLOCKSIZE failure should be returned. If nBytes > BLOCKSIZE and there is
already a file by the given filename, that file’s content may be
overwritten. If nBytes is 0, an existing disk is opened, and the content
must not be overwritten in this function. There is no requirement to
maintain integrity of any file content beyond nBytes. The return value is
negative on failure or a disk number on success. */
int openDisk(char *filename, int nBytes) {
    if (filename == NULL || nBytes < 0) {
        return -1;
    }

    int fd;
    if (nBytes > 0) {
        // closest multiple that is lower than nBytes (but greater than 0)
        nBytes = (nBytes / BLOCKSIZE) * BLOCKSIZE;
        if (nBytes < BLOCKSIZE) {
            return -1;
        }

        // create or overwrite disk file
        fd = open(filename, O_RDWR | O_CREAT | O_TRUNC, 0666);
        if (fd < 0) { // error handling
            return -1;
        } 

        // set disk size
        if (ftruncate(fd, nBytes) < 0) {
            close(fd);
            return -1;
        }
    } else {
        // open existing disk without overwriting
        fd = open(filename, O_RDWR);

        if (fd < 0) { // error handling
            return -1;
        }

        // check existing disk size
        int diskSize = lseek(fd, 0, SEEK_END);

        if (diskSize < BLOCKSIZE || diskSize % BLOCKSIZE != 0) {
            close(fd);
            return -1;
        }
    }
    return fd;
}

/* self explanatory */
int closeDisk(int disk) {
    // check if valid file descriptor 
    if (disk < 0)
        return -1;

    // close the UNIX file
    if (close(disk) < 0)
        return -1;

    return 0;
}

/* readBlock() reads an entire block of BLOCKSIZE bytes from the open disk
(identified by ‘disk’) and copies the result into a local buffer (must be
at least of BLOCKSIZE bytes). The bNum is a logical block number, which
must be translated into a byte offset within the disk. The translation from
logical to physical block is straightforward: bNum=0 is the very first byte
of the file. bNum=1 is BLOCKSIZE bytes into the disk, bNum=n is n*BLOCKSIZE
bytes into the disk. On success, it returns 0. -1 or smaller is returned if
disk is not available (hasn’t been opened) or any other failures. You must
define your own error code system. */
int readBlock(int disk, int bNum, void *block) {
    // check if valid disk file descriptor and block number
    if (disk < 0 || bNum < 0 || block == NULL)
        return -1;

    // calculate byte offset for the requested block
    int offset = (int)bNum * BLOCKSIZE;

    // move file pointer to the beginning of the requested block
    if (lseek(disk, offset, SEEK_SET) < 0)
        return -1;

    // read BLOCKSIZE bytes into the buffer
    ssize_t bytesRead = read(disk, block, BLOCKSIZE);

    // check that the entire block was read
    if (bytesRead != BLOCKSIZE)
        return -1;

    return 0;
}

/* writeBlock() takes disk number ‘disk’ and logical block number ‘bNum’
and writes the content of the buffer ‘block’ to that location. ‘block’ must
PA5.md 2026-11-24
1 / 6
be a buffer of BLOCKSIZE bytes long. Just as in readBlock(), writeBlock()
must translate the logical block bNum to the correct byte position in the
file. On success, it returns 0. -1 or smaller is returned if disk is not
available (i.e. hasn’t been opened) or any other failures. You must define
your own error code system. */
int writeBlock(int disk, int bNum, void *block) {
    // check if valid disk file descriptor and block number
    if (disk < 0 || bNum < 0 || block == NULL)
        return -1;

    // calculate byte offset of the requested block
    int offset = (int)bNum * BLOCKSIZE;

    // move file pointer to the beginning of the requested block
    if (lseek(disk, offset, SEEK_SET) < 0)
        return -1;

    // write exactly BLOCKSIZE bytes from the buffer
    ssize_t bytesWritten = write(disk, block, BLOCKSIZE);

    // check that the entire block was written
    if (bytesWritten != BLOCKSIZE)
        return -1;

    return 0;
}