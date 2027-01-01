/*
 * CDDL HEADER START
 *
 * This file and its contents are supplied under the terms of the
 * Common Development and Distribution License ("CDDL"), version 1.0.
 * You may only use this file in accordance with the terms of version
 * 1.0 of the CDDL.
 *
 * A full copy of the text of the CDDL should have accompanied this
 * source.  A copy of the CDDL is also available via the Internet at
 * http://www.illumos.org/license/CDDL.
 *
 * CDDL HEADER END
 */
/*
 * Copyright 2023 Saso Kiselkov. All rights reserved.
 */

#include <ctype.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include "aircraft_file.h"
#include "avl.h"

/**
 * A single property entry of an ACF file.
 */
typedef struct {
	char		*name;	/**< Property name. */
	char		*value;	/**< Property value. */
	avl_node_t	node;
} acf_prop_t;

/**
 * This provides functionality to read and inspect the contents of an
 * .acf file of X-Plane. Use acf_file_read() to generate this structure
 * from an .acf file, and acf_file_free() to release it after use.
 */
struct acf_file {
	int		version;	/**< Version number of the file. */
	avl_tree_t	props;		/**< Tree of \ref acf_prop_t's. */
};

static int
acf_prop_compar(const void *a, const void *b)
{
	const acf_prop_t *pa = a, *pb = b;
	int x = strcmp(pa->name, pb->name);
	if (x < 0)
		return (-1);
	else if (x == 0)
		return (0);
	return (1);
}

/* Count bytes before treating the input as a C string, including on Windows. */
static int
read_acf_line(FILE *fp, char **line, size_t *cap)
{
	size_t len = 0, start = 0;
	int c;

	while ((c = fgetc(fp)) != EOF && c != '\n') {
		if (c == '\0' || len == 1024 * 1024)
			return (-1);
		if (len + 1 >= *cap) {
			*cap = *cap == 0 ? 256 : *cap * 2;
			*line = safe_realloc(*line, *cap);
		}
		(*line)[len++] = (char)c;
	}
	if (c == EOF && (ferror(fp) || len == 0))
		return (ferror(fp) ? -1 : 0);
	if (*cap == 0) {
		*cap = 256;
		*line = safe_malloc(*cap);
	}
	while (start < len && isspace((unsigned char)(*line)[start]))
		start++;
	while (len > start && isspace((unsigned char)(*line)[len - 1]))
		len--;
	if (start != 0)
		memmove(*line, *line + start, len - start);
	(*line)[len - start] = '\0';
	return (1);
}

static bool_t
read_version(const char *line, int *version)
{
	char *end;
	long value;

	errno = 0;
	value = strtol(line, &end, 10);
	if (!isdigit((unsigned char)line[0]) || errno == ERANGE ||
	    value <= 0 || value > INT_MAX || !isspace((unsigned char)*end))
		return (B_FALSE);
	while (isspace((unsigned char)*end))
		end++;
	if (strcmp(end, "Version") != 0)
		return (B_FALSE);
	*version = (int)value;
	return (B_TRUE);
}

static acf_file_t *
acf_file_read_impl(const char *filename, bool_t for_outline)
{
	acf_file_t *acf;
	FILE *fp = fopen(filename, "rb");
	char *line = NULL;
	size_t cap = 0;
	size_t remaining = 64 * 1024 * 1024;
	size_t properties = 0;
	bool_t parsing_props = B_FALSE;
	bool_t warned = B_FALSE;

	if (fp == NULL) {
		logMsg("Error reading acf file %s: %s", filename,
		    strerror(errno));
		return (NULL);
	}
	acf = safe_calloc(1, sizeof (*acf));
	avl_create(&acf->props, acf_prop_compar, sizeof (acf_prop_t),
	    offsetof(acf_prop_t, node));

	for (int line_num = 1; ; line_num++) {
		char *name_end;
		acf_prop_t *prop;
		avl_index_t where;
		int result = read_acf_line(fp, &line, &cap);

		if (result <= 0) {
			logMsg("Error reading acf file %s:%d: %s.", filename,
			    line_num, result < 0 ? "invalid line or read error" :
			    "unexpected EOF before PROPERTIES_END");
			goto errout;
		}
		size_t bytes = strlen(line) + 1;
		if (bytes > remaining) {
			logMsg("Error reading acf file %s:%d: property limit exceeded.",
			    filename, line_num);
			goto errout;
		}
		remaining -= bytes;
		if ((line_num == 1 && strcmp(line, "I") != 0 &&
		    strcmp(line, "A") != 0) ||
		    (line_num == 2 && !read_version(line, &acf->version)) ||
		    (line_num == 3 && strcmp(line, "ACF") != 0)) {
			logMsg("Error reading acf file %s:%d: invalid header.",
			    filename, line_num);
			goto errout;
		}
		if (line_num <= 3 || line[0] == '\0')
			continue;
		if (!parsing_props && strcmp(line, "PROPERTIES_BEGIN") == 0) {
			parsing_props = B_TRUE;
			continue;
		}
		if (parsing_props && strcmp(line, "PROPERTIES_END") == 0)
			break;
		if (!parsing_props || strncmp(line, "P ", 2) != 0 ||
		    (name_end = strchr(&line[2], ' ')) == NULL ||
		    name_end == &line[2]) {
			logMsg("Error reading acf file %s:%d: bad parameter "
			    "line.", filename, line_num);
			goto errout;
		}
		prop = safe_calloc(1, sizeof (*prop));
		*name_end = '\0';
		prop->name = safe_strdup(&line[2]);
		prop->value = safe_strdup(&name_end[1]);
		if (avl_find(&acf->props, prop, &where) != NULL) {
			bool_t ignore = for_outline &&
			    strcmp(prop->name, "acf/_wing_damp_rat") == 0;
			if (!ignore)
				logMsg("Error reading acf file %s:%d duplicate "
				    "property \"%s\" found.", filename, line_num,
				    prop->name);
			else if (!warned) {
				logMsg("ACF outline %s:%d: ignoring duplicate "
				    "\"%s\"; keeping first value.", filename,
				    line_num, prop->name);
				warned = B_TRUE;
			}
			free(prop->name);
			free(prop->value);
			free(prop);
			if (ignore)
				continue;
			goto errout;
		}
		if (properties >= 500000) {
			logMsg("Error reading acf file %s:%d: too many properties.",
			    filename, line_num);
			free(prop->name);
			free(prop->value);
			free(prop);
			goto errout;
		}
		avl_insert(&acf->props, prop, where);
		properties++;
	}

	free(line);
	fclose(fp);
	return (acf);
errout:
	acf_file_free(acf);
	free(line);
	fclose(fp);
	return (NULL);
}

acf_file_t *
acf_file_read(const char *filename)
{
	return (acf_file_read_impl(filename, B_FALSE));
}

acf_file_t *
acf_file_read_for_outline(const char *filename)
{
	return (acf_file_read_impl(filename, B_TRUE));
}

/**
 * Frees the structured returned by acf_file_read().
 */
void
acf_file_free(acf_file_t *acf)
{
	acf_prop_t *prop;
	void *cookie = NULL;

	while ((prop = avl_destroy_nodes(&acf->props, &cookie)) != NULL) {
		free(prop->name);
		free(prop->value);
		free(prop);
	}
	avl_destroy(&acf->props);
	free(acf);
}

/**
 * Locates a property in a parsed .acf file and returns its contents.
 *
 * @param acf The parsed acf file structure.
 * @param prop_path A nul-terminated string containing the full path
 *	of the property in the acf file.
 *
 * @return A pointer to a nul-terminated string containing the value
 *	of the property if found, or NULL if the property doesn't
 *	exist in the acf file.
 */
const char *
acf_prop_find(const acf_file_t *acf, const char *prop_path)
{
	const acf_prop_t srch = { .name = (char *)prop_path };
	acf_prop_t *prop = avl_find(&acf->props, &srch, NULL);

	if (prop == NULL)
		return (NULL);
	return (prop->value);
}

/**
 * Returns the version number of an ACF file read by acf_file_read().
 */
int
acf_file_get_version(const acf_file_t *acf)
{
	ASSERT(acf != NULL);
	return (acf->version);
}

/* BPB P1-P5 support adaptations by wahltho (2026); see support/README.md. */
