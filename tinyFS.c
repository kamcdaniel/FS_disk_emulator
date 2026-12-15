#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>

#include "tinyFS.h"
#include "libDisk.h"

static int mountedDisk = -1;
static int numBlocks = 0;

#define MAX_OPEN_FILES 16 // arbitrary limit for the maximum number of open files
#define DIRECTORY_OFFSET 19
#define PARENT_OFFSET 20

typedef struct {
    int in_use;
    int inodeBlock;
    int filePointer;
} FileDescriptorEntry;

FileDescriptorEntry fdTable[MAX_OPEN_FILES];

int validName(char *name) {
    int length;

    if (name == NULL)
        return 0;
    length = strlen(name);
    if (length < 1 || length > 10)
        return 0;
    for (int i = 0; i < length; i++)
        if (!((name[i] >= 'a' && name[i] <= 'z') ||
              (name[i] >= 'A' && name[i] <= 'Z') ||
              (name[i] >= '0' && name[i] <= '9')))
            return 0;
    return 1;
}

int isDirectory(unsigned char *block) {
    return block[DIRECTORY_OFFSET] == 1;
}

int parentOf(unsigned char *block) {
    return block[PARENT_OFFSET];
}

int findChild(int parentBlock, char *name, int directoryOnly) {
    unsigned char block[BLOCKSIZE];

    for (int i = 1; i < numBlocks; i++) {
        if (readBlock(mountedDisk, i, block) < 0)
            return -1;
        if (block[0] == 2 && block[1] == 0x44 &&
            parentOf(block) == parentBlock &&
            strcmp((char *)&block[4], name) == 0 &&
            (!directoryOnly || isDirectory(block)))
            return i;
    }
    return -1;
}

int findParent(char *path, char *name) {
    unsigned char superblock[BLOCKSIZE];
    char pathCopy[256];
    char *part;
    int parentBlock;

    if (readBlock(mountedDisk, 0, superblock) < 0)
        return -1;
    parentBlock = superblock[4];
    strncpy(pathCopy, path, sizeof(pathCopy) - 1);
    pathCopy[sizeof(pathCopy) - 1] = '\0';
    if (pathCopy[0] == '/')
        memmove(pathCopy, pathCopy + 1, strlen(pathCopy));

    part = strtok(pathCopy, "/");
    if (part == NULL)
        return -1;
    while (1) {
        char *next = strtok(NULL, "/");
        if (next == NULL) {
            strcpy(name, part);
            return parentBlock;
        }
        parentBlock = findChild(parentBlock, part, 1);
        if (parentBlock < 0)
            return -1;
        part = next;
    }
}

/* Makes a blank TinyFS file system of size nBytes on the unix file
specified by ‘filename’. This function should use the emulated disk library
to open the specified unix file, and upon success, format the file to be a
mountable disk. This includes initializing all data to 0x00, setting magic
numbers, initializing and writing the superblock and free blocks. Must
return a specified success/error code. */
int tfs_mkfs(char *filename, int nBytes) {
    // number of blocks
    int nBlocks = nBytes / BLOCKSIZE;

    // need at least a superblock and root inode (nBlocks >= 2)
    // also check valid filename and not more than 256 blocks (max size of disk)
    if (filename == NULL || nBlocks < 2 || nBlocks > 256)
        return -1;

    // open/create the disk
    int disk = openDisk(filename, nBytes);

    if (disk < 0)
        return -1;

    unsigned char block[BLOCKSIZE];

    // initialize every block
    for (int i = 0; i < nBlocks; i++) {
        // clear block contents
        memset(block, 0, BLOCKSIZE);

        // set the magic number at the second byte of every block
        block[1] = 0x44;

        if (i == 0) {
            // create the superblock
            block[0] = 1;

            // first free block (0 is superblock and 1 is root inode)
            if (nBlocks > 2) {
                block[2] = 2;
            }

            // root inode is located at block 1
            block[4] = 1;
        }

        else if (i == 1) {
            // root inode
            block[0] = 2;

            // store root directory name
            memcpy(&block[4], "root", 4);
            block[DIRECTORY_OFFSET] = 1;
            block[PARENT_OFFSET] = 0;
        }

        else {
            // free block
            block[0] = 4;

            // link to next free block
            if (i < nBlocks - 1)
                block[2] = i + 1;
            else
                block[2] = 0;
        }

        // write initialized block to disk + error check
        if (writeBlock(disk, i, block) < 0) {
            closeDisk(disk);
            return -1;
        }
    }

    // close disk
    if (closeDisk(disk) < 0)
        return -1;

    return 0;
}

/* tfs_mount(char *diskname) “mounts” a TinyFS file system located within
‘diskname’. tfs_unmount(void) “unmounts” the currently mounted file system.
As part of the mount operation, tfs_mount should verify the file system is
the correct type. In TinyFS, only one file system may be mounted at a time.
Use tfs_unmount to cleanly unmount the currently mounted file system. Must
return a specified success/error code. */
int tfs_mount(char *filename) {
    // check if a disk is already mounted or filename is NULL
    if (mountedDisk != -1 || filename == NULL) {
        return -1; 
    }

    // mount the disk
    mountedDisk = openDisk(filename, 0);

    // error check
    if (mountedDisk < 0) {
        mountedDisk = -1;
        return -1;
    }

    numBlocks = lseek(mountedDisk, 0, SEEK_END) / BLOCKSIZE;

    // verify correct file system type by checking the magic number in the superblock
    unsigned char block[BLOCKSIZE];
    if (readBlock(mountedDisk, 0, block) < 0) {
        closeDisk(mountedDisk);
        mountedDisk = -1;
        numBlocks = 0;
        return -1;
    }

    if (block[0] != 1 || block[1] != 0x44) {
        // invalid TinyFS filesystem
        closeDisk(mountedDisk);
        mountedDisk = -1;
        numBlocks = 0;
        return -1;
    }

    return 0;
}

int tfs_unmount(void) {
    // check if a disk is mounted
    if (mountedDisk == -1) {
        return -1; 
    }

    // unmount the disk
    if (closeDisk(mountedDisk) < 0) {
        return -1;
    }

    // reset global mountedDisk variable
    mountedDisk = -1;
    numBlocks = 0;
    return 0;
}

// helper function for tfs_openFile creates a new file inode and returns its block number
int createFile(char *name, int parentBlock, int directory) {
    unsigned char superblock[BLOCKSIZE];
    unsigned char freeData[BLOCKSIZE];
    unsigned char inode[BLOCKSIZE];

    // read the superblock
    if (readBlock(mountedDisk, 0, superblock) < 0) {
        return -1;
    }

    // get the first available free block
    int freeBlock = superblock[2];

    // check if any free blocks are available
    if (freeBlock == 0) {
        return -1;
    }

    // read the free block
    if (readBlock(mountedDisk, freeBlock, freeData) < 0) {
        return -1;
    }

    // verify that this is actually a free block
    if (freeData[0] != 4 || freeData[1] != 0x44) {
        return -1;
    }

    // remove this block from the free-block list
    superblock[2] = freeData[2];
    if (writeBlock(mountedDisk, 0, superblock) < 0) {
        return -1;
    }

    // initialize the new inode
    memset(inode, 0, BLOCKSIZE);

    // set inode block type and magic number
    inode[0] = 2;
    inode[1] = 0x44;

    // no data blocks yet
    inode[2] = 0;

    // store filename, including null terminator
    memcpy(&inode[4], name, strlen(name) + 1);
    inode[DIRECTORY_OFFSET] = directory;
    inode[PARENT_OFFSET] = parentBlock;

    // initialize file size to 0
    uint32_t fileSize = 0;
    memcpy(&inode[15], &fileSize, sizeof(fileSize));

    // write the new inode to disk
    if (writeBlock(mountedDisk, freeBlock, inode) < 0) {
        // restore the block to the free list
        superblock[2] = freeBlock;
        writeBlock(mountedDisk, 0, superblock);
        return -1;
    }

    return freeBlock;
}

/* Creates or Opens a file for reading and writing on the currently mounted
file system. Creates a dynamic resource table entry for the file, and
returns a file descriptor (integer) that can be used to reference this
entry while the filesystem is mounted. */
fileDescriptor tfs_openFile(char *name) {
    char baseName[16];
    int parentBlock;
    // check if a disk is currently mounted and the name is valid
    if (mountedDisk < 0 || name == NULL) {
        return -1;
    }
    parentBlock = findParent(name, baseName);
    if (parentBlock < 0 || !validName(baseName))
        return -1;

    // vallidate the filename length
    // find an available file descriptor in the table
    int fd = -1;
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        if (fdTable[i].in_use == 0) {
            fd = i;
            break;
        }
    }

    // no available file descriptors
    if (fd == -1) {
        return -1; 
    }

    unsigned char block[BLOCKSIZE];
    unsigned char superblock[BLOCKSIZE];

    // read the superblock
    if (readBlock(mountedDisk, 0, superblock) < 0) {
        return -1;
    }
    // get root inode's block number from superblock
    int rootBlock = superblock[4];

    // search the disk for an inode with the requested filename.
    int inodeBlock = -1;
    for (int i = 1; i < numBlocks; i++) {
        // skip the root inode block
        if (i == rootBlock) {
            continue;
        }
        // read the block from disk + error check
        if (readBlock(mountedDisk, i, block) < 0) {
            return -1;
        }
        // check if this block is an inode with block type and magic number
        if (block[0] == 2 && block[1] == 0x44) {
            // compare the filename stored in the inode with the requested name
            if (parentOf(block) == parentBlock &&
                !isDirectory(block) && strcmp((char *)&block[4], baseName) == 0) {
                inodeBlock = i;
                break;
            }
        }
    }

    if (inodeBlock == -1) { // file does not exitst
        inodeBlock = createFile(baseName, parentBlock, 0);
        if (inodeBlock < 0) {
            return -1;
        }
    }

    // create new file descriptor table entry
    fdTable[fd].in_use = 1;
    fdTable[fd].inodeBlock = inodeBlock;
    fdTable[fd].filePointer = 0;

    return fd;
}

/* Closes the file, de-allocates all system resources, and removes table entry */
int tfs_closeFile(fileDescriptor fd) {
    // check if valid file descriptor
    if (fd < 0 || fd >= MAX_OPEN_FILES) {
        return -1;
    }

    // check that the file descriptor is in use
    if (fdTable[fd].in_use == 0) {
        return -1; 
    }

    // reset the file descriptor table entry
    fdTable[fd].in_use = 0;
    fdTable[fd].inodeBlock = -1;
    fdTable[fd].filePointer = 0;

    return 0;
}

// helper function for tfs_writeFile() to free all data blocks associated with a file's inode
int freeDataBlocks(int inodeBlock) {
    unsigned char inode[BLOCKSIZE];
    unsigned char block[BLOCKSIZE];
    unsigned char superblock[BLOCKSIZE];

    // read inode + error check
    if (readBlock(mountedDisk, inodeBlock, inode) < 0) {
        return -1;
    }

    // get first data block from inode
    int currentBlock = inode[2];
    // read superblock + error check
    if (readBlock(mountedDisk, 0, superblock) < 0) {
        return -1;
    }

    while (currentBlock != 0) {
        if (readBlock(mountedDisk, currentBlock, block) < 0) {
            return -1;
        }

        // save next data block before modifying current block so don't lose link
        int nextBlock = block[2];

        // free current block
        memset(block, 0, BLOCKSIZE);
        block[0] = 4;
        block[1] = 0x44;

        // link block to the free-list head
        block[2] = superblock[2];

        // write updated free block
        if (writeBlock(mountedDisk, currentBlock, block) < 0) {
            return -1;
        }

        // update free-list head
        superblock[2] = currentBlock;

        currentBlock = nextBlock;
    }

    // save updated superblock
    if (writeBlock(mountedDisk, 0, superblock) < 0) {
        return -1;
    }

    // clear inode's data-block pointer
    inode[2] = 0;

    if (writeBlock(mountedDisk, inodeBlock, inode) < 0) {
        return -1;
    }

    return 0;
}

/* Writes buffer ‘buffer’ of size ‘size’, which represents an entire file’s
content, to the file system. Previous content (if any) will be completely
lost. Sets the file pointer to 0 (the start of file) when done. Returns
success/error codes. */
int tfs_writeFile(fileDescriptor FD, char *buffer, int size) {
    // check if valid file descriptor and in use
    if (mountedDisk < 0 || FD < 0 || FD >= MAX_OPEN_FILES || fdTable[FD].in_use == 0) {
        return -1;
    }

    // check if buffer is valid and size > 0
    if (size < 0 || (size > 0 && buffer == NULL)) {
        return -1;
    }

    unsigned char inode[BLOCKSIZE];
    unsigned char superblock[BLOCKSIZE];

    int inodeBlock = fdTable[FD].inodeBlock;

    // read the file's inode
    if (readBlock(mountedDisk, inodeBlock, inode) < 0) {
        return -1;
    }

    // verify inode with block type and magic number
    if (inode[0] != 2 || inode[1] != 0x44) {
        return -1;
    }

    // use helper function to free the file's previous data blocks
    if (freeDataBlocks(inodeBlock) < 0) {
        return -1;
    }

    // calculate number of data blocks needed
    int numDataBlocks = (size + 251) / 252;

    // allocate an array to store the new block numbers
    unsigned char *dataBlocks = NULL;
    if (numDataBlocks > 0) {
        dataBlocks = malloc(numDataBlocks);

        if (dataBlocks == NULL) {
            return -1;
        }
    }

    // read the superblock
    if (readBlock(mountedDisk, 0, superblock) < 0) {
        free(dataBlocks);
        return -1;
    }

    // allocate the required free blocks
    for (int i = 0; i < numDataBlocks; i++) {
        int freeBlock = superblock[2];

        // no free blocks are available
        if (freeBlock == 0) {
            free(dataBlocks);
            return -1;
        }

        unsigned char freeData[BLOCKSIZE];

        if (readBlock(mountedDisk, freeBlock, freeData) < 0) {
            free(dataBlocks);
            return -1;
        }

        // verify actually a free block
        if (freeData[0] != 4 || freeData[1] != 0x44) {
            free(dataBlocks);
            return -1;
        }

        // save allocated block number
        dataBlocks[i] = freeBlock;

        // remove it from the free-block list
        superblock[2] = freeData[2];

        if (writeBlock(mountedDisk, 0, superblock) < 0) {
            free(dataBlocks);
            return -1;
        }
    }

    // write the contents into the allocated blocks
    int bytesWritten = 0;

    for (int i = 0; i < numDataBlocks; i++) {

        unsigned char dataBlock[BLOCKSIZE] = {0};

        dataBlock[0] = 3;
        dataBlock[1] = 0x44;

        // link to the next data block
        if (i < numDataBlocks - 1) {
            dataBlock[2] = dataBlocks[i + 1];
        }

        // determine # of bytes to write into this block (max 252 bytes)
        int bytesToWrite = size - bytesWritten;

        if (bytesToWrite > 252) {
            bytesToWrite = 252;
        }

        // copy buffer contents into data block
        memcpy(&dataBlock[4], buffer + bytesWritten, bytesToWrite);

        if (writeBlock(mountedDisk, dataBlocks[i], dataBlock) < 0) {
            free(dataBlocks);
            return -1;
        }

        bytesWritten += bytesToWrite;
    }

    // update the inode
    inode[2] = (numDataBlocks > 0) ? dataBlocks[0] : 0;

    uint32_t fileSize = (uint32_t)size;
    memcpy(&inode[15], &fileSize, sizeof(fileSize));

    if (writeBlock(mountedDisk, inodeBlock, inode) < 0) {
        free(dataBlocks);
        return -1;
    }

    // update the file pointer to the beginning
    fdTable[FD].filePointer = 0;

    free(dataBlocks);

    return 0;
}

int tfs_deleteFile(fileDescriptor FD) {
    unsigned char inode[BLOCKSIZE];
    unsigned char superblock[BLOCKSIZE];
    int inodeBlock;

    if (mountedDisk < 0 || FD < 0 || FD >= MAX_OPEN_FILES ||
        fdTable[FD].in_use == 0)
        return -1;

    inodeBlock = fdTable[FD].inodeBlock;
    if (readBlock(mountedDisk, inodeBlock, inode) < 0 ||
        inode[0] != 2 || inode[1] != 0x44 || isDirectory(inode))
        return -1;
    if (freeDataBlocks(inodeBlock) < 0 ||
        readBlock(mountedDisk, 0, superblock) < 0)
        return -1;

    memset(inode, 0, BLOCKSIZE);
    inode[0] = 4;
    inode[1] = 0x44;
    inode[2] = superblock[2];
    superblock[2] = inodeBlock;

    if (writeBlock(mountedDisk, inodeBlock, inode) < 0 ||
        writeBlock(mountedDisk, 0, superblock) < 0)
        return -1;

    fdTable[FD].in_use = 0;
    fdTable[FD].inodeBlock = -1;
    fdTable[FD].filePointer = 0;
    return 0;
}

int tfs_readByte(fileDescriptor FD, char *buffer) {
    unsigned char inode[BLOCKSIZE];
    unsigned char data[BLOCKSIZE];
    uint32_t fileSize;
    int currentBlock;
    int blockIndex;
    int byteIndex;

    if (mountedDisk < 0 || buffer == NULL || FD < 0 || FD >= MAX_OPEN_FILES ||
        fdTable[FD].in_use == 0)
        return -1;
    if (readBlock(mountedDisk, fdTable[FD].inodeBlock, inode) < 0)
        return -1;
    if (isDirectory(inode))
        return -1;

    memcpy(&fileSize, &inode[15], sizeof(fileSize));
    if ((uint32_t)fdTable[FD].filePointer >= fileSize)
        return -1;

    blockIndex = fdTable[FD].filePointer / 252;
    byteIndex = fdTable[FD].filePointer % 252;
    currentBlock = inode[2];
    for (int i = 0; i < blockIndex; i++) {
        if (readBlock(mountedDisk, currentBlock, data) < 0)
            return -1;
        currentBlock = data[2];
    }
    if (readBlock(mountedDisk, currentBlock, data) < 0)
        return -1;

    *buffer = data[4 + byteIndex];
    fdTable[FD].filePointer++;
    return 0;
}

int tfs_seek(fileDescriptor FD, int offset) {
    unsigned char inode[BLOCKSIZE];
    uint32_t fileSize;

    if (mountedDisk < 0 || FD < 0 || FD >= MAX_OPEN_FILES ||
        fdTable[FD].in_use == 0 || offset < 0)
        return -1;
    if (readBlock(mountedDisk, fdTable[FD].inodeBlock, inode) < 0)
        return -1;

    memcpy(&fileSize, &inode[15], sizeof(fileSize));
    if ((uint32_t)offset > fileSize)
        return -1;
    fdTable[FD].filePointer = offset;
    return 0;
}

int tfs_rename(fileDescriptor FD, char *newName) {
    unsigned char inode[BLOCKSIZE];
    unsigned char block[BLOCKSIZE];

    if (mountedDisk < 0 || FD < 0 || FD >= MAX_OPEN_FILES ||
        fdTable[FD].in_use == 0 || !validName(newName))
        return -1;
    if (readBlock(mountedDisk, fdTable[FD].inodeBlock, inode) < 0 ||
        isDirectory(inode))
        return -1;
    for (int i = 1; i < numBlocks; i++) {
        if (readBlock(mountedDisk, i, block) == 0 && block[0] == 2 &&
            block[1] == 0x44 && parentOf(block) == parentOf(inode) &&
            strcmp((char *)&block[4], newName) == 0 &&
            i != fdTable[FD].inodeBlock)
            return -1;
    }
    memset(&inode[4], 0, 11);
    memcpy(&inode[4], newName, strlen(newName));
    return writeBlock(mountedDisk, fdTable[FD].inodeBlock, inode);
}

int tfs_readdir(void) {
    unsigned char superblock[BLOCKSIZE];
    unsigned char block[BLOCKSIZE];
    int rootBlock;

    if (mountedDisk < 0 || readBlock(mountedDisk, 0, superblock) < 0)
        return -1;
    rootBlock = superblock[4];
    for (int i = 1; i < numBlocks; i++) {
        if (i != rootBlock && readBlock(mountedDisk, i, block) == 0 &&
            block[0] == 2 && block[1] == 0x44)
            printf("%s%s\n", isDirectory(block) ? "[dir] " : "",
                   (char *)&block[4]);
    }
    return 0;
}

int freeInode(int inodeBlock) {
    unsigned char inode[BLOCKSIZE];
    unsigned char freeBlock[BLOCKSIZE];
    unsigned char superblock[BLOCKSIZE];

    if (readBlock(mountedDisk, inodeBlock, inode) < 0)
        return -1;
    if (!isDirectory(inode) && freeDataBlocks(inodeBlock) < 0)
        return -1;
    if (readBlock(mountedDisk, 0, superblock) < 0)
        return -1;

    memset(freeBlock, 0, BLOCKSIZE);
    freeBlock[0] = 4;
    freeBlock[1] = 0x44;
    freeBlock[2] = superblock[2];
    superblock[2] = inodeBlock;
    if (writeBlock(mountedDisk, inodeBlock, freeBlock) < 0 ||
        writeBlock(mountedDisk, 0, superblock) < 0)
        return -1;
    return 0;
}

int removeChildren(int directoryBlock) {
    unsigned char block[BLOCKSIZE];
    int children[256];
    int count = 0;

    for (int i = 1; i < numBlocks; i++) {
        if (readBlock(mountedDisk, i, block) == 0 && block[0] == 2 &&
            block[1] == 0x44 && parentOf(block) == directoryBlock)
            children[count++] = i;
    }
    for (int i = 0; i < count; i++) {
        if (readBlock(mountedDisk, children[i], block) < 0)
            return -1;
        if (isDirectory(block) && removeChildren(children[i]) < 0)
            return -1;
        if (freeInode(children[i]) < 0)
            return -1;
    }
    return 0;
}

int tfs_createDir(char *dirName) {
    char baseName[16];
    int parentBlock;

    if (mountedDisk < 0 || dirName == NULL)
        return -1;
    parentBlock = findParent(dirName, baseName);
    if (parentBlock < 0 || !validName(baseName) ||
        findChild(parentBlock, baseName, 0) >= 0)
        return -1;
    return createFile(baseName, parentBlock, 1) < 0 ? -1 : 0;
}

int tfs_removeDir(char *dirName) {
    unsigned char block[BLOCKSIZE];
    char baseName[16];
    int parentBlock;
    int directoryBlock;

    if (mountedDisk < 0 || dirName == NULL)
        return -1;
    parentBlock = findParent(dirName, baseName);
    directoryBlock = findChild(parentBlock, baseName, 1);
    if (parentBlock < 0 || directoryBlock < 0 ||
        readBlock(mountedDisk, directoryBlock, block) < 0)
        return -1;
    for (int i = 1; i < numBlocks; i++) {
        if (readBlock(mountedDisk, i, block) == 0 && block[0] == 2 &&
            block[1] == 0x44 && parentOf(block) == directoryBlock)
            return -1;
    }
    return freeInode(directoryBlock);
}

int tfs_removeAll(char *dirName) {
    unsigned char block[BLOCKSIZE];
    char baseName[16];
    int parentBlock;
    int directoryBlock;

    if (mountedDisk < 0 || dirName == NULL)
        return -1;
    parentBlock = findParent(dirName, baseName);
    directoryBlock = findChild(parentBlock, baseName, 1);
    if (parentBlock < 0 || directoryBlock < 0 ||
        readBlock(mountedDisk, directoryBlock, block) < 0)
        return -1;
    if (removeChildren(directoryBlock) < 0)
        return -1;
    return freeInode(directoryBlock);
}

void tfs_displayFragments(void) {
    unsigned char block[BLOCKSIZE];

    if (mountedDisk < 0)
        return;
    for (int i = 0; i < numBlocks; i++) {
        if (readBlock(mountedDisk, i, block) < 0)
            return;
        printf("Block %d: %s\n", i,
               block[0] == 1 ? "superblock" :
               block[0] == 2 ? "inode" :
               block[0] == 3 ? "data" :
               block[0] == 4 ? "free" : "unknown");
    }
}

int tfs_defrag(void) {
    unsigned char disk[256][BLOCKSIZE];
    int blockMap[256];
    int nextBlock = 2;

    if (mountedDisk < 0)
        return -1;
    for (int i = 0; i < MAX_OPEN_FILES; i++)
        if (fdTable[i].in_use)
            return -1;
    for (int i = 0; i < numBlocks; i++) {
        blockMap[i] = -1;
        if (readBlock(mountedDisk, i, disk[i]) < 0)
            return -1;
    }
    for (int i = 2; i < numBlocks; i++) {
        if (disk[i][0] == 2 || disk[i][0] == 3) {
            blockMap[i] = nextBlock;
            if (nextBlock != i)
                memcpy(disk[nextBlock], disk[i], BLOCKSIZE);
            nextBlock++;
        }
    }
    for (int i = 2; i < nextBlock; i++) {
        if (disk[i][2] != 0)
            disk[i][2] = blockMap[disk[i][2]];
    }
    disk[0][2] = nextBlock < numBlocks ? nextBlock : 0;
    for (int i = nextBlock; i < numBlocks; i++) {
        memset(disk[i], 0, BLOCKSIZE);
        disk[i][0] = 4;
        disk[i][1] = 0x44;
        disk[i][2] = i + 1 < numBlocks ? i + 1 : 0;
    }
    for (int i = 0; i < numBlocks; i++)
        if (writeBlock(mountedDisk, i, disk[i]) < 0)
            return -1;
    return 0;
}
