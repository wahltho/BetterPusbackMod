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
 * Copyright 2018 Saso Kiselkov. All rights reserved.
 */

/*
 * This is a simple and fast Base64 encoder/decoder implementation. In
 * order to encode, call base64_encode. Conversely, to decode, use
 * base64_decode. Be sure to use the base64_[ENC|DEC]_SIZE macros to prepare
 * the buffers into which these functions write.
 */

#include <stdlib.h>
#include <assert.h>
#include <stdint.h>
#include <sys/types.h>

#include "base64.h"

/* Base64 encoding table */
static const uint8_t *base64_enc_table = (uint8_t *)
  "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static const uint8_t *base64_enc_table_mod = (uint8_t *)
  "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.~";

/* Immutable decoding avoids shared first-use state across threads. */
static uint8_t
decode_digit(uint8_t c, int mod)
{
  if (c >= 'A' && c <= 'Z')
    return c - 'A';
  if (c >= 'a' && c <= 'z')
    return c - 'a' + 26;
  if (c >= '0' && c <= '9')
    return c - '0' + 52;
  if (c == (mod ? '.' : '+'))
    return 62;
  if (c == (mod ? '~' : '/'))
    return 63;
  return 'x';
}

/**
 * Front-end to base64_encode2 with mod set to zero.
 */
size_t
lacf_base64_encode(const uint8_t *raw, size_t raw_size, uint8_t *encoded)
{
  return (lacf_base64_encode2(raw, raw_size, encoded, 0));
}

/**
 * Encodes a string of bytes into a Base64 encoding.
 *
 * @param raw The input buffer of raw bytes.
 * @param raw_size Number of bytes in `raw'.
 * @param encoded Buffer where the encoded Base64 bytes will be written.
 *      This buffer must contain at least BASE64_ENC_SIZE(raw_size)
 *      bytes.
 *
 * @return Number of bytes written to `encoded'. This is always equal
 *      to BASE64_ENC_SIZE(raw_size).
 */
size_t
lacf_base64_encode2(const uint8_t *raw, size_t raw_size, uint8_t *encoded,
    int mod)
{
  size_t i, j;
  if (raw_size > (PTRDIFF_MAX / 4) * 3 ||
      (raw_size != 0 && (raw == NULL || encoded == NULL)))
    return 0;
  const uint8_t *enc_table = mod ? base64_enc_table_mod : base64_enc_table;
  const char term_char = mod ? '-' : '=';

  /* first encode all available full 3-byte blocks */
  for (i = j = 0; i + 2 < raw_size; i+= 3, j += 4)
    {
      encoded[j] = enc_table[raw[i] >> 2];
      encoded[j + 1] = enc_table[((raw[i] & 3) << 4) | (raw[i + 1] >> 4)];
      encoded[j + 2] = enc_table[((raw[i + 1] & 0xf) << 2) | raw[i + 2] >> 6];
      encoded[j + 3] = enc_table[(raw[i + 2] & 0x3f)];
    }

  /* now handle the special cases for the last block */
  if (i + 1 < raw_size)
    {
      /* 2 bytes in the last block */
      encoded[j] = enc_table[raw[i] >> 2];
      encoded[j + 1] = enc_table[((raw[i] & 3) << 4) | (raw[i + 1] >> 4)];
      encoded[j + 2] = enc_table[(raw[i + 1] & 0xf) << 2];
      encoded[j + 3] = term_char;
      j += 4;
    }
  else if (i < raw_size)
    {
      /* 1 byte in the last */
      encoded[j] = enc_table[raw[i] >> 2];
      encoded[j + 1] = enc_table[(raw[i] & 3) << 4];
      encoded[j + 2] = term_char;
      encoded[j + 3] = term_char;
      j += 4;
    }
  /*
   * In case the last block contained 3 bytes, it has been already taken
   * care of in the main for loop above.
   */

  return j;
}

/**
 * Front-end to base64_decode2 with mod set to zero.
 */
ssize_t
lacf_base64_decode(const uint8_t *encoded, size_t encoded_size, uint8_t *raw)
{
  return (lacf_base64_decode2(encoded, encoded_size, raw, 0));
}

/**
 * Decodes a Base64 encoded string, previously encoded with base64_encode.
 *
 * @param encoded The encoded Base64 bytes.
 * @param encoded_size Number of bytes in `encoded'.
 * @param raw Output buffer to be filled with decoded bytes. This buffer
 *      must contain at least BASE64_DEC_SIZE(encoded_size) bytes.
 *
 * @return The number of actual message that were encoded in the Base64
 *      buffer, or -1 if the input was malformed.
 */
ssize_t
lacf_base64_decode2(const uint8_t *encoded, size_t encoded_size, uint8_t *raw,
    int mod)
{
  const char term_char = mod ? '-' : '=';

  size_t i, j;

  /* bad size */
  if (encoded_size & 3)
    return -1;

  /* nothing to decode */
  if (!encoded_size)
    return 0;

  if (encoded == NULL || raw == NULL || encoded_size > PTRDIFF_MAX)
    return -1;

  for (i = j = 0; i < encoded_size; i += 4)
    {
      uint8_t a = decode_digit(encoded[i], mod);
      uint8_t b = decode_digit(encoded[i + 1], mod);
      uint8_t c = decode_digit(encoded[i + 2], mod);
      uint8_t d = decode_digit(encoded[i + 3], mod);
      if (a == 'x' || b == 'x')
        return -1;
      if (c == 'x' || d == 'x')
        {
          if (i + 4 != encoded_size || encoded[i + 3] != term_char ||
              (c == 'x' && encoded[i + 2] != term_char))
            return -1;
        }
      raw[j++] = (a << 2) | (b >> 4);
      if (c != 'x')
        raw[j++] = (b << 4) | (c >> 2);
      if (d != 'x')
        raw[j++] = (c << 6) | d;
    }
  return j;
}

/* BPB P1-P5 support adaptations by wahltho (2026); see support/README.md. */
