#pragma once

// The primitives AirPlay pairing needs (HAP: SHA-512, HKDF-SHA512, Ed25519, X25519, ChaCha20-Poly1305), over the
// vendored Monocypher (vendor/monocypher). Byte strings travel as std::string, as the rest of src/core/airplay does.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace ampify::airplay {

using Bytes = std::string;

// Fills `size` bytes with secure random bytes. The host gives it (BCryptGenRandom on Windows); tests a fixed one.
using RandomSource = std::function<Bytes(size_t size)>;

Bytes Sha512(std::string_view data);

// HKDF-SHA512 (RFC 5869) of `ikm` with the text salt and info HAP uses, 32 bytes unless told otherwise.
Bytes Hkdf(std::string_view salt, std::string_view info, std::string_view ikm, size_t size = 32);

// Ed25519 (RFC 8032) from a 32-byte seed, the private key form pyatv stores.
Bytes Ed25519Public(std::string_view seed);
Bytes Ed25519Sign(std::string_view seed, std::string_view message);
bool Ed25519Verify(std::string_view publicKey, std::string_view signature, std::string_view message);

// X25519 (RFC 7748).
Bytes X25519Public(std::string_view secret);
Bytes X25519Shared(std::string_view secret, std::string_view peerPublic);

// ChaCha20-Poly1305 IETF (RFC 8439): cipher text followed by its 16-byte tag. Open gives nothing on a bad tag.
Bytes Seal(std::string_view key, std::string_view nonce, std::string_view aad, std::string_view plain);
std::optional<Bytes> Open(std::string_view key, std::string_view nonce, std::string_view aad, std::string_view sealed);

// HAP nonces: 4 zero bytes then a little-endian counter, or then an 8-character label such as "PS-Msg05".
Bytes CounterNonce(uint64_t counter);
Bytes LabelNonce(std::string_view label);

}  // namespace ampify::airplay
