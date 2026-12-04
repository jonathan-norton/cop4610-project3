# FAT32 File System Utility

A user-space shell utility written in C that mounts a FAT32 file system image and lets the user navigate, create, read, write, move, and delete files and directories directly on the image without corrupting it.

## Group Members
- **Jonathan Norton**: jmn24@fsu.edu
- **Don Damier**: dd23t@fsu.edu
- **Widens Filsaime**: wf24@fsu.edu

## Division of Labor

### Part 1: Mounting the Image
- **Responsibilities**: Open the image given on the command line, read the boot sector, and compute where the FATs and data region begin. Provide the shell prompt, the `info` command, and `exit`.
- **Assigned to**: Jonathan Norton

### Part 2: Navigation
- **Responsibilities**: Track the current working directory. `cd` moves into a directory or back with `..`, and `ls` lists every entry in the current directory, following its cluster chain.
- **Assigned to**: Jonathan Norton

### Part 3: Create
- **Responsibilities**: `creat` adds an empty file and `mkdir` adds a directory with its own `.` and `..` entries. Both find free clusters and grow a directory by one cluster when it is full.
- **Assigned to**: Jonathan Norton

### Part 4: Read
- **Responsibilities**: Maintain an open file table of up to 10 files. `open`, `close`, and `lsof` manage the table, `lseek` sets a file's offset, and `read` prints bytes starting at the offset.
- **Assigned to**: Jonathan Norton

### Part 5: Update
- **Responsibilities**: `write` writes a quoted string at the file's offset, allocating clusters and growing the file as needed. `mv` renames a file or directory, or moves it into another directory.
- **Assigned to**: Jonathan Norton

### Part 6: Delete
- **Responsibilities**: `rm` deletes a closed file and frees its clusters. `rmdir` deletes an empty directory and frees its clusters.
- **Assigned to**: Jonathan Norton

### Documentation (README)
- **Responsibilities**: Wrote this README: project description, file listing, build and run instructions, and design considerations.
- **Assigned to**: Widens Filsaime

### Testing and Review
- **Responsibilities**: Ran every command against a fresh copy of the image, including the error cases from the spec, and reviewed source comments.
- **Assigned to**: Don Damier

## File Listing
```
cop4610-project3/
│
├── src/
│   ├── main.c        # shell loop, prompt, command dispatch
│   ├── lexer.c       # reads and tokenizes input (starter code)
│   ├── fat32.c       # boot sector, FAT reads and writes, cluster math, allocating and freeing clusters
│   ├── dir.c         # walking directories, finding and adding entries, name formatting
│   ├── mount.c       # info
│   ├── nav.c         # cd, ls
│   ├── create.c      # mkdir, creat
│   ├── openfile.c    # open file table
│   ├── read.c        # open, close, lsof, lseek, read
│   ├── update.c      # write, mv
│   └── delete.c      # rm, rmdir
│
├── include/
│   ├── fat32.h       # boot sector and directory entry structs, FAT helpers
│   ├── dir.h         # directory helpers
│   ├── openfile.h    # open file table
│   ├── commands.h    # one function per shell command
│   └── lexer.h       # tokenizer (starter code)
│
├── README.md
└── Makefile
```

## How to Compile & Execute

### Requirements
- **Compiler**: `gcc`
- **Dependencies**: None beyond the standard C library

### Compilation
```bash
make
```
This builds the executable at `bin/filesys`. Object files go in `obj/`. `make clean` removes both.

### Execution
```bash
./bin/filesys [FAT32 IMAGE]
```
For example, `./bin/filesys fat32.img`. The program prints an error and exits if the image does not exist. Otherwise it shows a prompt such as `fat32.img/>` and accepts commands until `exit`.

## Bugs
None known.

## Extra Credit
None attempted.

## Considerations
- Both FAT copies are updated on every change so they never disagree.
- File and directory names are 1 to 8 characters with no extension. Names are stored in uppercase, so `hello` and `HELLO` refer to the same entry.
- Directories, including root, grow by one cluster when every entry slot is full.
- `write` reads the quoted string from the raw input line, so spaces inside the quotes are preserved.
- Deleted entries are marked `0xE5`, and their clusters are returned to the FAT as free.
- Long file name entries in the image are skipped when listing and searching.
