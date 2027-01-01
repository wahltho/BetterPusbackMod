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
/* Portions Copyright 2017 Saso Kiselkov. All rights reserved. */

/* BPB-specific logger, based on the pinned CDDL reference log formatting. */
#include "base.h"
#include <stdio.h>
#include <time.h>
#define DATE_FMT "%Y-%m-%d %H:%M:%S"
#define PREFIX_FMT "%s %s[%s:%d]: ", timedate, log_prefix, filename, line
static logfunc_t log_func;
static char *log_prefix;

void
log_init(logfunc_t func, const char *prefix)
{
	/* Can't use VERIFY here, since it uses this logging interface. */
	if (func == NULL || prefix == NULL)
		abort();
	log_func = func;
	log_prefix = safe_strdup(prefix);
}


void
log_fini(void)
{
	free(log_prefix);
	log_prefix = NULL;
	log_func = NULL;
}




void
log_impl(const char *filename, int line, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	log_impl_v(filename, line, fmt, ap);
	va_end(ap);
}


void
log_impl_v(const char *filename, int line, const char *fmt, va_list ap)
{
	va_list ap_copy;
	char timedate[32];
	char *buf;
	int prefix_len, len;
	struct tm tm;
	time_t t;

	t = time(NULL);
#if IBM
	if (localtime_s(&tm, &t) != 0 ||
#else
	if (localtime_r(&t, &tm) == NULL ||
#endif
	    strftime(timedate, sizeof (timedate), DATE_FMT, &tm) == 0)
		strcpy(timedate, "0000-00-00 00:00:00");

	/* Can't use VERIFY here, since it uses this logging interface. */
	if (log_func == NULL || log_prefix == NULL)
		abort();

	prefix_len = snprintf(NULL, 0, PREFIX_FMT);
	va_copy(ap_copy, ap);
	len = vsnprintf(NULL, 0, fmt, ap_copy);
	va_end(ap_copy);

	if (prefix_len < 0 || len < 0)
		return;
	size_t total = (size_t)prefix_len + len;
	buf = (char *)malloc(total + 2);
	if (buf == NULL)
		return;
	if (snprintf(buf, (size_t)prefix_len + 1, PREFIX_FMT) == prefix_len &&
	    vsnprintf(&buf[prefix_len], (size_t)len + 1, fmt, ap) == len) {
		buf[total] = '\n';
		buf[total + 1] = '\0';
		log_func(buf);
	}

	free(buf);
}

/* BPB P1-P5 support adaptations by wahltho (2026); see support/README.md. */
