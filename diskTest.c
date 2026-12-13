#include <stdio.h>
#include <string.h>
#include "libDisk.h"

int main(void) {

    // create a disk with 3 blocks (256 * 3 = 768 bytes)
    int disk = openDisk("testDisk", 768);

    if (disk < 0) {
        printf("ERROR: Could not create disk\n");
        return 1;
    }

    printf("Disk created successfully\n");

    unsigned char writeBuffer[BLOCKSIZE];
    unsigned char readBuffer[BLOCKSIZE];

    // fill buffer with a recognizable pattern
    for (int i = 0; i < BLOCKSIZE; i++) {
        writeBuffer[i] = i % 256;
    }

    // test writing to block 1
    if (writeBlock(disk, 1, writeBuffer) < 0) {
        printf("ERROR: writeBlock failed\n");
        closeDisk(disk);
        return 1;
    }

    printf("writeBlock successful\n");

    // clear read buffer
    memset(readBuffer, 0, BLOCKSIZE);

    // test reading block 1
    if (readBlock(disk, 1, readBuffer) < 0) {
        printf("ERROR: readBlock failed\n");
        closeDisk(disk);
        return 1;
    }

    printf("readBlock successful\n");

    // compare written and read data
    if (memcmp(writeBuffer, readBuffer, BLOCKSIZE) == 0) {
        printf("PASS: Written and read data match\n");
    } else {
        printf("FAIL: Data does not match\n");
    }

    // test invalid block number
    if (readBlock(disk, 3, readBuffer) < 0) {
        printf("PASS: Invalid block number rejected\n");
    } else {
        printf("FAIL: Invalid block number accepted\n");
    }

    // test closing disk
    if (closeDisk(disk) == 0) {
        printf("PASS: Disk closed successfully\n");
    } else {
        printf("FAIL: Disk close failed\n");
    }

    return 0;
}
