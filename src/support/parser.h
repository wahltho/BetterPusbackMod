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

#ifndef BP_SUPPORT_PARSER_H
#define BP_SUPPORT_PARSER_H
#include "base.h"
#ifdef __cplusplus
extern "C" {
#endif
UNUSED_ATTR static ssize_t
bp_support_getline(char **line_p, size_t *cap_p, void *fp)
{
	ASSERT(line_p != NULL);
	ASSERT(cap_p != NULL);
	ASSERT(fp != NULL);

	int c;
	size_t n = 0;
	if (*line_p == NULL)
		*cap_p = 0;
	while ((c = fgetc((FILE *)fp)) != EOF) {
		if (n + 1 >= *cap_p) {
			VERIFY(*cap_p <= PTRDIFF_MAX / 2);
			*cap_p = *cap_p == 0 ? 256 : *cap_p * 2;
			*line_p = (char *)safe_realloc(*line_p, *cap_p);
		}
		(*line_p)[n++] = (char)c;
		if (c == '\n')
			break;
	}
	if (n == 0)
		return (-1);
	(*line_p)[n] = '\0';
	return (n);
}

#if IBM && !defined(__cplusplus)
#define getline bp_support_getline
#endif
UNUSED_ATTR static void
strip_space(char *line)
{
	char	*p;
	size_t	len = strlen(line);

	/* strip leading whitespace */
	for (p = line; *p != 0 && isspace((unsigned char)*p); p++)
		;
	if (p != line) {
		memmove(line, p, (len + 1) - (p - line));
		len -= (p - line);
	}

	while (len > 0 && isspace((unsigned char)line[len - 1]))
		len--;
	line[len] = 0;
}

UNUSED_ATTR static ssize_t
parser_get_next_line_impl(void *fp, char **linep, size_t *linecap,
    unsigned *linenum, bool_t native_file)
{
	ASSERT(fp != NULL);
	ASSERT(linenum != NULL);

	for (;;) {
		ssize_t len;
#if APL || LIN
		if (native_file)
			len = getline(linep, linecap, (FILE *)fp);
		else
#else
		UNUSED(native_file);
#endif
			len = bp_support_getline(linep, linecap, fp);
		char *hash;
		if (len == -1)
			return (-1);
		(*linenum)++;
		if (memchr(*linep, 0, (size_t)len) != NULL)
			return (-2);
		hash = strchr(*linep, '#');
		if (hash != NULL)
		    *hash = '\0';
		strip_space(*linep);
		if (**linep == 0)
			continue;
		len = strlen(*linep);
		/* substitute spaces for tabs */
		for (ssize_t i = 0; i < len; i++) {
			if ((*linep)[i] == '\t')
				(*linep)[i] = ' ';
		}
		return (len);
	}
}

#define parser_get_next_line(fp, linep, linecap, linenum) \
	parser_get_next_line_impl(fp, linep, linecap, linenum, B_FALSE)
#define parser_get_next_file_line(fp, linep, linecap, linenum) \
	parser_get_next_line_impl(fp, linep, linecap, linenum, B_TRUE)
UNUSED_ATTR static char *
parser_get_next_quoted_str2(FILE *fp, int *linep)
{
	int c;
	char *str = (char *)safe_calloc(1, 1);
	size_t len = 0, cap = 0;

	for (;;) {
		do {
			c = fgetc(fp);
			if (c == '\n' && linep != NULL)
				(*linep)++;
		} while (isspace(c));
		if (c == EOF)
			break;
		if (c != '"') {
			ungetc(c, fp);
			break;
		}
		while ((c = fgetc(fp)) != EOF) {
			if (c == '"')
				break;
			if (c == '\\') {
				c = fgetc(fp);
				if (c == '"') {
					c = '"';
				} else if (c == 'n') {
					c = '\n';
				} else if (c == 'r') {
					c = '\r';
				} else if (c == 't') {
					c = '\t';
				} else if (c == '\r') {
					/* skip the next LF char as well */
					c = fgetc(fp);
					if (c != '\n' && c != EOF)
						ungetc(c, fp);
					if (linep != NULL)
						(*linep)++;
					continue;
				} else if (c == '\n') {
					/* skip LF char */
					if (linep != NULL)
						(*linep)++;
					continue;
				} else if (c >= '0' && c <= '7') {
					/* 1-3 letter octal codes */
					char num[4];
					unsigned val = 0;

					memset(num, 0, sizeof (num));
					num[0] = c;
					for (int i = 1; i < 3; i++) {
						c = fgetc(fp);
						if (c < '0' || c > '7') {
							ungetc(c, fp);
							break;
						}
						num[i] = c;
					}
					VERIFY(sscanf(num, "%o", &val) == 1);
					c = val;
				}
			}
			if (c <= 0 || c > UCHAR_MAX || cap > PTRDIFF_MAX / 2) {
				free(str);
				return (NULL);
			}
			if (len == cap) {
				cap = cap == 0 ? 128 : cap * 2;
				str = (char *)safe_realloc(str, cap + 1);
			}
			str[len++] = c;
		}
		if (c == EOF) {
			free(str);
			return (NULL);
		}
	}

	str[len] = 0;

	return (str);
}

#define parser_get_next_quoted_str(fp) parser_get_next_quoted_str2(fp, NULL)
#ifdef __cplusplus
}
#endif
#endif

/* BPB P1-P5 support adaptations by wahltho (2026); see support/README.md. */
