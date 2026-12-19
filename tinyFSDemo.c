#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tinyFS.h"

int fillBufferWithPhrase(char *phrase, char *buffer, int size) {
    int index = 0;
    int i;

    if (phrase == NULL || buffer == NULL || size <= 0 || size < (int)strlen(phrase))
        return -1;

    while (index < size) {
        for (i = 0; phrase[i] != '\0' && index + i < size; i++)
            buffer[index + i] = phrase[i];
        index += i;
    }
    buffer[size - 1] = '\0';
    return 0;
}

int main(void) {
    char readBuffer;
    char *afileContent;
    char *bfileContent;
    fileDescriptor aFD;
    fileDescriptor bFD;
    int afileSize = 200;
    int bfileSize = 1000;

    afileContent = malloc(afileSize);
    bfileContent = malloc(bfileSize);
    if (afileContent == NULL || bfileContent == NULL)
        return 1;

    fillBufferWithPhrase("hello world from (a) file ", afileContent, afileSize);
    fillBufferWithPhrase("(b) file content ", bfileContent, bfileSize);

    if (tfs_mount(DEFAULT_DISK_NAME) < 0) {
        if (tfs_mkfs(DEFAULT_DISK_NAME, DEFAULT_DISK_SIZE) < 0 ||
            tfs_mount(DEFAULT_DISK_NAME) < 0) {
            free(afileContent);
            free(bfileContent);
            return 1;
        }
    }

    aFD = tfs_openFile("afile");
    if (aFD < 0)
        return 1;

    if (tfs_readByte(aFD, &readBuffer) < 0) {
        if (tfs_writeFile(aFD, afileContent, afileSize) < 0)
            return 1;
        printf("Successfully written to afile\n");
    } else {
        printf("afile: %c", readBuffer);
        while (tfs_readByte(aFD, &readBuffer) == 0)
            printf("%c", readBuffer);
        printf("\n");
    }
    tfs_closeFile(aFD);

    aFD = tfs_openFile("afile");
    if (aFD >= 0) {
        tfs_deleteFile(aFD);
        printf("afile deleted\n");
    }

    bFD = tfs_openFile("bfile");
    if (bFD < 0 || tfs_writeFile(bFD, bfileContent, bfileSize) < 0)
        return 1;
    tfs_closeFile(bFD);

    bFD = tfs_openFile("bfile");
    if (bFD >= 0 && tfs_seek(bFD, 0) == 0)
        printf("PASS: seek moved to beginning of bfile\n");
    else
        printf("FAIL: seek failed\n");
    if (bFD >= 0 && tfs_rename(bFD, "cfile") == 0)
        printf("PASS: renamed bfile to cfile\n");
    else
        printf("FAIL: rename failed\n");
    if (bFD >= 0)
        tfs_closeFile(bFD);
    bFD = tfs_openFile("cfile");
    if (bFD >= 0) {
        printf("PASS: opened renamed cfile\n");
        tfs_closeFile(bFD);
    } else {
        printf("FAIL: could not open renamed cfile\n");
    }

    printf("Directory:\n");
    tfs_readdir();
    printf("Fragments before defrag:\n");
    tfs_displayFragments();
    if (tfs_defrag() == 0)
        printf("Defragmentation complete\n");
    printf("Fragments after defrag:\n");
    tfs_displayFragments();

    tfs_removeAll("/docs");
    if (tfs_createDir("/docs") == 0) {
        printf("PASS: created /docs\n");
        bFD = tfs_openFile("/docs/readme");
        if (bFD >= 0 && tfs_writeFile(bFD, "directory file", 15) == 0) {
            printf("PASS: wrote /docs/readme\n");
            tfs_closeFile(bFD);
        } else {
            printf("FAIL: could not write /docs/readme\n");
        }
        if (tfs_removeDir("/docs") < 0)
            printf("PASS: non-empty /docs was not removed\n");
        if (tfs_removeAll("/docs") == 0)
            printf("PASS: removed /docs recursively\n");
        else
            printf("FAIL: could not remove /docs recursively\n");
        if (tfs_openFile("/docs/readme") < 0)
            printf("PASS: /docs/readme no longer exists\n");
    } else {
        printf("FAIL: could not create /docs\n");
    }

    tfs_unmount();
    free(afileContent);
    free(bfileContent);
    printf("end of demo\n");
    return 0;
}
