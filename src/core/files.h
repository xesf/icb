/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * files.h
 *
 * The games' files by names whose case may differ: hashed names are upper
 * case in the scripts and lower case on the disc, which only matters where
 * the file system tells the two apart (Linux, Android).
 */
#ifndef ICB_CORE_FILES_H
#define ICB_CORE_FILES_H

#include <stddef.h>
#include <stdio.h>

/* fopen for reading, "rb". */
FILE *file_open(const char *path);
/* The path as the disc has it; 0 if there is no such file or folder, or no
 * room for the name. */
int   file_find(const char *path, char *out, size_t size);

#endif
