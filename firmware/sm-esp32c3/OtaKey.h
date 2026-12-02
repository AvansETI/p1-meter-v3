// Ed25519 public key of the release signature (see release-signing.pub).
//
// Derived from release-signing.pub: the PEM holds a 44-byte SPKI DER structure
// (12 bytes header 302a300506032b6570032100, then the key); the key is the last 32 bytes:
//   grep -v '^-----' release-signing.pub | base64 -d | tail -c 32 | xxd -i
// On key rotation (see README) update this array together with release-signing.pub.
#pragma once

#include <stdint.h>

static const uint8_t OTA_SIGNING_PUBLIC_KEY[32] = {
  0xb7, 0x5d, 0x9e, 0x73, 0x38, 0x9c, 0x64, 0x04, 0xa7, 0x02, 0x8f, 0xa1,
  0x05, 0xdd, 0xaf, 0xdc, 0xc4, 0x83, 0x42, 0x6b, 0x00, 0xbc, 0x24, 0x48,
  0xad, 0xdc, 0x41, 0x0a, 0xa4, 0xb0, 0x77, 0x27
};
