#include "crypto.hpp"

#include <algorithm>

#include "monocypher.h"
#include "optional/monocypher-ed25519.h"

namespace ampify::airplay {

namespace {

constexpr size_t kTagSize = 16;
constexpr size_t kNonceSize = 12;

const uint8_t* U8(std::string_view text) { return reinterpret_cast<const uint8_t*>(text.data()); }
uint8_t* U8(Bytes& text) { return reinterpret_cast<uint8_t*>(text.data()); }

bool Sized(std::string_view value, size_t size) { return value.size() == size; }

}  // namespace

Bytes Sha512(std::string_view data) {
    Bytes out(64, '\0');
    crypto_sha512(U8(out), U8(data), data.size());
    return out;
}

Bytes Hkdf(std::string_view salt, std::string_view info, std::string_view ikm, size_t size) {
    Bytes out(size, '\0');
    crypto_sha512_hkdf(U8(out), size, U8(ikm), ikm.size(), U8(salt), salt.size(), U8(info), info.size());
    return out;
}

Bytes Ed25519Public(std::string_view seed) {
    if (!Sized(seed, 32)) return {};
    uint8_t secret[64];
    uint8_t copy[32];
    Bytes publicKey(32, '\0');
    std::copy(seed.begin(), seed.end(), copy);
    crypto_ed25519_key_pair(secret, U8(publicKey), copy);  // wipes `copy`
    crypto_wipe(secret, sizeof(secret));
    return publicKey;
}

Bytes Ed25519Sign(std::string_view seed, std::string_view message) {
    if (!Sized(seed, 32)) return {};
    uint8_t secret[64];
    uint8_t publicKey[32];
    uint8_t copy[32];
    std::copy(seed.begin(), seed.end(), copy);
    crypto_ed25519_key_pair(secret, publicKey, copy);
    Bytes signature(64, '\0');
    crypto_ed25519_sign(U8(signature), secret, U8(message), message.size());
    crypto_wipe(secret, sizeof(secret));
    return signature;
}

bool Ed25519Verify(std::string_view publicKey, std::string_view signature, std::string_view message) {
    if (!Sized(publicKey, 32) || !Sized(signature, 64)) return false;
    return crypto_ed25519_check(U8(signature), U8(publicKey), U8(message), message.size()) == 0;
}

Bytes X25519Public(std::string_view secret) {
    if (!Sized(secret, 32)) return {};
    Bytes out(32, '\0');
    crypto_x25519_public_key(U8(out), U8(secret));
    return out;
}

Bytes X25519Shared(std::string_view secret, std::string_view peerPublic) {
    if (!Sized(secret, 32) || !Sized(peerPublic, 32)) return {};
    Bytes out(32, '\0');
    crypto_x25519(U8(out), U8(secret), U8(peerPublic));
    return out;
}

Bytes Seal(std::string_view key, std::string_view nonce, std::string_view aad, std::string_view plain) {
    if (!Sized(key, 32) || !Sized(nonce, kNonceSize)) return {};
    Bytes out(plain.size() + kTagSize, '\0');
    crypto_aead_ctx ctx;
    crypto_aead_init_ietf(&ctx, U8(key), U8(nonce));
    crypto_aead_write(&ctx, U8(out), U8(out) + plain.size(), U8(aad), aad.size(), U8(plain), plain.size());
    crypto_wipe(&ctx, sizeof(ctx));
    return out;
}

std::optional<Bytes> Open(std::string_view key, std::string_view nonce, std::string_view aad, std::string_view sealed) {
    if (!Sized(key, 32) || !Sized(nonce, kNonceSize) || sealed.size() < kTagSize) return std::nullopt;
    const size_t size = sealed.size() - kTagSize;
    Bytes out(size, '\0');
    crypto_aead_ctx ctx;
    crypto_aead_init_ietf(&ctx, U8(key), U8(nonce));
    int mismatch = crypto_aead_read(&ctx, U8(out), U8(sealed) + size, U8(aad), aad.size(), U8(sealed), size);
    crypto_wipe(&ctx, sizeof(ctx));
    if (mismatch != 0) return std::nullopt;
    return out;
}

Bytes CounterNonce(uint64_t counter) {
    Bytes nonce(kNonceSize, '\0');
    for (int i = 0; i < 8; ++i) nonce[4 + i] = static_cast<char>((counter >> (8 * i)) & 0xFF);
    return nonce;
}

Bytes LabelNonce(std::string_view label) {
    Bytes nonce(kNonceSize, '\0');
    for (size_t i = 0; i < label.size() && i < 8; ++i) nonce[4 + i] = label[i];
    return nonce;
}

}  // namespace ampify::airplay
