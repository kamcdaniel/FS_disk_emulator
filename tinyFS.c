#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>

static int mountedDisk = -1;
static int numBlocks = 0;

#define MAX_OPEN_FILES 16 // arbitrary limit for the maximum number of open files

typedef struct {
    int in_use;
    int inodeBlock;
    int filePointer;
} FileDescriptorEntry;

FileDescriptorEntry fdTable[MAX_OPEN_FILES];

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
int createFile(char *name) {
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
    // check if a disk is currently mounted and the name is valid
    if (mountedDisk < 0 || name == NULL) {
        return -1;
    }

    // vallidate the filename length
    int nameLength = strlen(name);
    if (nameLength < 1) {
        return -1;
    }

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
            if (strcmp((char *)&block[4], name) == 0) {
                inodeBlock = i;
                break;
            }
        }
    }

    if (inodeBlock == -1) { // file does not exitst
        inodeBlock = createFile(name);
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

/* deletes a file and marks its blocks as free on disk. */
int tfs_deleteFile(fileDescriptor FD);

/* reads one byte from the file and copies it to buffer, using the current
file pointer location and incrementing it by one upon success. If the file
pointer is already past the end of the file then tfs_readByte() should
return an error and not increment the file pointer. */
int tfs_readByte(fileDescriptor FD, char *buffer);

/* change the file pointer location to offset (absolute). Returns
success/error codes.*/
int tfs_seek(fileDescriptor FD, int offset);
