/*
 * CDDL HEADER START
 *
 * The contents of this file are subject to the terms of the
 * Common Development and Distribution License, Version 1.0 only
 * (the "License").  You may not use this file except in compliance
 * with the License.
 *
 * You can obtain a copy of the license in the file COPYING
 * or http://www.opensource.org/licenses/CDDL-1.0.
 * See the License for the specific language governing permissions
 * and limitations under the License.
 *
 * When distributing Covered Code, include this CDDL HEADER in each
 * file and include the License file COPYING.
 * If applicable, add the following below this CDDL HEADER, with the
 * fields enclosed by brackets "[]" replaced with your own identifying
 * information: Portions Copyright [yyyy] [name of copyright owner]
 *
 * CDDL HEADER END
 */
/*
 * Copyright 2023 Saso Kiselkov. All rights reserved.
 */

#if IBM && !defined(_WIN32_WINNT)
#define _WIN32_WINNT 0x0602
#endif
#include <errno.h>
#include "fs.h"
#include "parser.h"
#if IBM
static WCHAR *
wide_path(const char *path, size_t extra)
{
	if (path == NULL) {
		errno = EINVAL;
		return (NULL);
	}
	int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path,
	    -1, NULL, 0);
	if (len <= 1) {
		errno = EINVAL;
		return (NULL);
	}
	WCHAR *wide = safe_calloc((size_t)len + extra, sizeof (*wide));
	if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1,
	    wide, len) != len) {
		free(wide);
		errno = EINVAL;
		return (NULL);
	}
	return (wide);
}
#endif
void
fix_pathsep(char *str)
{
	char *out = str;
	for (const char *p = str; *p != '\0'; p++) {
		char c = (*p == '/' || *p == '\\') ? DIRSEP : *p;
		if (c == DIRSEP && out != str && out[-1] == DIRSEP
#if IBM
		    && out != str + 1	/* preserve UNC prefix */
#endif
		    )
			continue;
		*out++ = c;
	}
	*out = '\0';
}

char *
mkpathname_v(const char *comp, va_list ap)
{
	size_t n = 0, len = 0;
	char *str;
	va_list ap2;

	ASSERT(ap != NULL);

	va_copy(ap2, ap);
	len = strlen(comp);
	for (const char *c = va_arg(ap2, const char *); c != NULL;
	    c = va_arg(ap2, const char *)) {
		size_t part = strlen(c);
		VERIFY(len < SIZE_MAX - 1 && part <= SIZE_MAX - len - 2);
		len += 1 + part;
	}
	va_end(ap2);

	str = safe_malloc(len + 1);
	n = strlen(comp);
	memcpy(str, comp, n);
	for (const char *c = va_arg(ap, const char *); c != NULL;
	    c = va_arg(ap, const char *)) {
		ASSERT(n < len);
		size_t part = strlen(c);
		str[n++] = DIRSEP;
		memcpy(&str[n], c, part);
		n += part;
		/* kill a trailing directory separator */
		if (str[n - 1] == DIRSEP) {
			str[n - 1] = 0;
			n--;
		}
	}
	str[n] = '\0';
	/* eliminate duplicate and flipped path separators */
	fix_pathsep(str);

	return (str);
}

char *
mkpathname(const char *comp, ...)
{
	char *res;
	va_list ap;

	va_start(ap, comp);
	res = mkpathname_v(comp, ap);
	va_end(ap);

	return (res);
}

bool_t
file_exists(const char *filename, bool_t *isdir)
{
#if	IBM
	if (isdir != NULL)
		*isdir = B_FALSE;
	WCHAR *filenameT = wide_path(filename, 0);
	if (filenameT == NULL)
		return (B_FALSE);
	DWORD attr = GetFileAttributesW(filenameT);
	if (attr == INVALID_FILE_ATTRIBUTES) {
		DWORD err = GetLastError();
		errno = (err == ERROR_FILE_NOT_FOUND ||
		    err == ERROR_PATH_NOT_FOUND) ? ENOENT : EACCES;
		free(filenameT);
		return (B_FALSE);
	}
	if (isdir != NULL)
		*isdir = !!(attr & FILE_ATTRIBUTE_DIRECTORY);
	free(filenameT);
	return (B_TRUE);
#else	/* !IBM */
	struct stat st;

	if (isdir != NULL)
		*isdir = B_FALSE;
	if (stat(filename, &st) < 0) {
		if (errno != ENOENT)
			logMsg("Error checking if file %s exists: %s",
			    filename, strerror(errno));
		return (B_FALSE);
	}
	if (isdir != NULL)
		*isdir = S_ISDIR(st.st_mode);
	return (B_TRUE);
#endif	/* !IBM */
}

bool_t
create_directory(const char *dirname)
{
	ASSERT(dirname != NULL);
#if	IBM
	DWORD err;
	WCHAR *dirnameW = wide_path(dirname, 0);
	if (dirnameW == NULL)
		return (B_FALSE);
	err = CreateDirectoryW(dirnameW, NULL) ? ERROR_SUCCESS : GetLastError();
	free(dirnameW);
	if (err == ERROR_SUCCESS)
		return (B_TRUE);
	if (err != ERROR_ALREADY_EXISTS) {
		win_perror(err, "Error creating directory %s", dirname);
		return (B_FALSE);
	}
#else	/* !IBM */
	if (mkdir(dirname, 0777) == 0)
		return (B_TRUE);
	if (errno != EEXIST) {
		logMsg("Error creating directory %s: %s", dirname,
		    strerror(errno));
		return (B_FALSE);
	}
#endif	/* !IBM */
	bool_t isdir;
	return (file_exists(dirname, &isdir) && isdir);
}

bool_t
create_directory_recursive(const char *dirname)
{
	if (dirname == NULL || *dirname == '\0')
		return (B_FALSE);
	char *part = safe_strdup(dirname);
	char *start = part + 1;
	bool_t ok = B_FALSE;
#if IBM
	fix_pathsep(part);
	if (part[1] == ':' && part[2] == DIRSEP)
		start = part + 3;
	else if (part[0] == DIRSEP && part[1] == DIRSEP) {
		char *share = strchr(part + 2, DIRSEP);
		if (share == NULL || share == part + 2 || share[1] == '\0')
			goto done;
		start = strchr(share + 1, DIRSEP);
		if (start == NULL)
			start = part + strlen(part);
		else
			start++;
	}
#endif
	for (char *end = strchr(start, DIRSEP); end != NULL;
	    end = strchr(end + 1, DIRSEP)) {
		*end = '\0';
		if (!create_directory(part))
			goto done;
		*end = DIRSEP;
	}
	ok = create_directory(part);
done:
	free(part);
	return (ok);
}

bool_t
remove_file(const char *filename, bool_t notfound_ok)
{
#if	IBM
	WCHAR *filenameT = wide_path(filename, 0);
	DWORD error;

	if (filenameT == NULL)
		return (B_FALSE);
	if (!DeleteFileW(filenameT) && ((error = GetLastError()) !=
	    ERROR_FILE_NOT_FOUND || !notfound_ok)) {
		win_perror(error, "Cannot remove file %s", filename);
		free(filenameT);
		return (B_FALSE);
	}
	free(filenameT);
	return (B_TRUE);
#else	/* !IBM */
	if (unlink(filename) < 0 && (errno != ENOENT || !notfound_ok)) {
		logMsg("Cannot remove file %s: %s", filename, strerror(errno));
		return (B_FALSE);
	}
	return (B_TRUE);
#endif	/* !IBM */
}

#if IBM
void
win_perror(DWORD err, const char *fmt, ...)
{
	va_list ap;
	LPSTR win_msg = NULL;
	char *caller_msg;
	int len;

	va_start(ap, fmt);
	len = vsnprintf(NULL, 0, fmt, ap);
	va_end(ap);
	if (len < 0 || len == INT_MAX) {
		logMsg("Windows error %lu", (unsigned long)err);
		return;
	}
	caller_msg = safe_malloc(len + 1);
	va_start(ap, fmt);
	vsnprintf(caller_msg, len + 1, fmt, ap);
	va_end(ap);

	(void) FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER |
	    FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
	    NULL, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
	    (LPSTR)&win_msg, 0, NULL);
	if (win_msg != NULL) {
		strip_space(win_msg);
		logMsg("%s: %s", caller_msg, win_msg);
	} else {
		logMsg("%s: Windows error %lu", caller_msg, (unsigned long)err);
	}

	free(caller_msg);
	LocalFree(win_msg);
}

DIR *
opendir(const char *path)
{
	WCHAR *pathT = wide_path(path, 2);
	if (pathT == NULL)
		return (NULL);
	DIR *dirp = safe_calloc(1, sizeof (*dirp));
	size_t len = wcslen(pathT);
	if (pathT[len - 1] != '\\' && pathT[len - 1] != '/')
		pathT[len++] = '\\';
	pathT[len] = '*';
	dirp->handle = FindFirstFileW(pathT, &dirp->find_data);
	if (dirp->handle == INVALID_HANDLE_VALUE) {
		win_perror(GetLastError(), "Cannot open directory %s", path);
		free(dirp);
		free(pathT);
		return (NULL);
	}
	dirp->first = B_TRUE;
	free(pathT);
	return (dirp);
}

struct dirent *
readdir(DIR *dirp)
{
	for (;;) {
		if (!dirp->first &&
		    !FindNextFileW(dirp->handle, &dirp->find_data))
			return (NULL);
		dirp->first = B_FALSE;
		if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
		    dirp->find_data.cFileName, -1, dirp->de.d_name,
		    sizeof (dirp->de.d_name), NULL, NULL))
			return (&dirp->de);
		logMsg("Skipping directory entry with invalid UTF-16 name");
	}
}

void
closedir(DIR *dirp)
{
	FindClose(dirp->handle);
	free(dirp);
}

int
stat(const char *pathname, struct stat *buf)
{
	WIN32_FILE_ATTRIBUTE_DATA attrs;
	WCHAR *pathnameT = wide_path(pathname, 0);
	ULARGE_INTEGER	ftime;
	if (pathnameT == NULL)
		return (-1);
	if (!GetFileAttributesExW(pathnameT, GetFileExInfoStandard, &attrs)) {
		DWORD err = GetLastError();
		free(pathnameT);
		errno = (err == ERROR_FILE_NOT_FOUND ||
		    err == ERROR_PATH_NOT_FOUND) ? ENOENT : EACCES;
		return (-1);
	}
	/* Match POSIX stat: an updated WED target invalidates its routes. */
	if (attrs.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
		HANDLE target = CreateFileW(pathnameT, FILE_READ_ATTRIBUTES,
		    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		    NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
		BY_HANDLE_FILE_INFORMATION info;
		if (target == INVALID_HANDLE_VALUE ||
		    !GetFileInformationByHandle(target, &info)) {
			DWORD err = GetLastError();
			if (target != INVALID_HANDLE_VALUE)
				CloseHandle(target);
			free(pathnameT);
			errno = (err == ERROR_FILE_NOT_FOUND ||
			    err == ERROR_PATH_NOT_FOUND) ? ENOENT : EACCES;
			return (-1);
		}
		CloseHandle(target);
		attrs.dwFileAttributes = info.dwFileAttributes;
		attrs.nFileSizeHigh = info.nFileSizeHigh;
		attrs.nFileSizeLow = info.nFileSizeLow;
		attrs.ftLastAccessTime = info.ftLastAccessTime;
		attrs.ftLastWriteTime = info.ftLastWriteTime;
	}
	free(pathnameT);
	memset(buf, 0, sizeof (*buf));
	ftime.LowPart = attrs.nFileSizeLow;
	ftime.HighPart = attrs.nFileSizeHigh;
	buf->st_size = (attrs.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ?
	    0 : ftime.QuadPart;

	ftime.LowPart = attrs.ftLastAccessTime.dwLowDateTime;
	ftime.HighPart = attrs.ftLastAccessTime.dwHighDateTime;
	buf->st_atime = ftime.QuadPart / 10000000ull - 11644473600ull;

	ftime.LowPart = attrs.ftLastWriteTime.dwLowDateTime;
	ftime.HighPart = attrs.ftLastWriteTime.dwHighDateTime;
	buf->st_mtime = ftime.QuadPart / 10000000ull - 11644473600ull;

	return (0);
}

#endif

/* BPB P1-P5 support adaptations by wahltho (2026); see support/README.md. */
