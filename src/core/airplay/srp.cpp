#include "srp.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace ampify::airplay {

namespace {

// RFC 5054, appendix A: the 3072-bit group.
constexpr const char kPrimeHex[] =
    "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74020BBEA63B139B22514A08798E3404DD"
    "EF9519B3CD3A431B302B0A6DF25F14374FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED"
    "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE45B3DC2007CB8A163BF0598DA48361C55D39A69163FA8FD24CF5F"
    "83655D23DCA3AD961C62F356208552BB9ED529077096966D670C354E4ABC9804F1746C08CA18217C32905E462E36CE3B"
    "E39E772C180E86039B2783A2EC07A28FB5C55DF06F4C52C9DE2BCBF6955817183995497CEA956AE515D2261898FA0510"
    "15728E5A8AAAC42DAD33170D04507A33A85521ABDF1CBA64ECFB850458DBEF0A8AEA71575D060C7DB3970F85A6E1E4C7"
    "ABF5AE8CDB0933D71E8C94E04A25619DCEE3D2261AD2EE6BF12FFA06D98A0864D87602733EC86A64521F2B18177B200C"
    "BBE117577A615D6C770988C0BAD946E208E24FA074E5AB3143DB5BFCE0FD108E4B82D120A93AD2CAFFFFFFFFFFFFFFFF";
constexpr uint8_t kGenerator = 5;
constexpr size_t kPrimeBytes = 384;

using Limbs = std::vector<uint32_t>;  // little-endian 32-bit limbs

void Trim(Limbs& a) {
    while (!a.empty() && a.back() == 0) a.pop_back();
}

Limbs Padded(Limbs a, size_t size) {
    a.resize(size, 0);
    return a;
}

Limbs FromBytes(std::string_view bigEndian) {
    Limbs out((bigEndian.size() + 3) / 4, 0);
    for (size_t i = 0; i < bigEndian.size(); ++i) {
        uint32_t byte = static_cast<uint8_t>(bigEndian[bigEndian.size() - 1 - i]);
        out[i / 4] |= byte << (8 * (i % 4));
    }
    Trim(out);
    return out;
}

// Big-endian bytes, without leading zeros (one zero byte for 0) or padded to `width`.
Bytes ToBytes(const Limbs& a, size_t width = 0) {
    Bytes out;
    for (size_t i = a.size(); i-- > 0;) {
        for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<char>((a[i] >> shift) & 0xFF));
    }
    size_t start = out.find_first_not_of('\0');
    out = start == Bytes::npos ? Bytes(1, '\0') : out.substr(start);
    if (width > out.size()) out.insert(0, width - out.size(), '\0');
    return out;
}

int Compare(Limbs a, Limbs b) {
    Trim(a);
    Trim(b);
    if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
    for (size_t i = a.size(); i-- > 0;) {
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    }
    return 0;
}

Limbs Add(const Limbs& a, const Limbs& b) {
    Limbs out(std::max(a.size(), b.size()) + 1, 0);
    uint64_t carry = 0;
    for (size_t i = 0; i < out.size(); ++i) {
        uint64_t sum = carry + (i < a.size() ? a[i] : 0) + (i < b.size() ? b[i] : 0);
        out[i] = static_cast<uint32_t>(sum);
        carry = sum >> 32;
    }
    Trim(out);
    return out;
}

// a - b, for a >= b.
Limbs Sub(const Limbs& a, const Limbs& b) {
    Limbs out(a.size(), 0);
    int64_t borrow = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        int64_t diff = static_cast<int64_t>(a[i]) - (i < b.size() ? b[i] : 0) - borrow;
        borrow = diff < 0 ? 1 : 0;
        out[i] = static_cast<uint32_t>(diff + (borrow << 32));
    }
    Trim(out);
    return out;
}

Limbs Mul(const Limbs& a, const Limbs& b) {
    Limbs out(a.size() + b.size() + 1, 0);
    for (size_t i = 0; i < a.size(); ++i) {
        uint64_t carry = 0;
        for (size_t j = 0; j < b.size(); ++j) {
            uint64_t cell = out[i + j] + static_cast<uint64_t>(a[i]) * b[j] + carry;
            out[i + j] = static_cast<uint32_t>(cell);
            carry = cell >> 32;
        }
        out[i + b.size()] = static_cast<uint32_t>(carry);
    }
    Trim(out);
    return out;
}

// Montgomery arithmetic modulo the odd prime N. Not constant time: a is a one-use secret of a LAN pairing.
class Montgomery {
public:
    explicit Montgomery(Limbs modulus) : m_n(std::move(modulus)), m_size(m_n.size()) {
        uint32_t inverse = 1;
        for (int i = 0; i < 5; ++i) inverse *= 2 - m_n[0] * inverse;  // Newton: n * inverse = 1 mod 2^32
        m_n0 = ~inverse + 1;
        Limbs r(m_size, 0);
        r[0] = 1;
        for (size_t i = 0; i < 64 * m_size; ++i) r = Double(r);
        m_r2 = r;
    }

    Limbs ModMul(const Limbs& a, const Limbs& b) const { return Product(Product(Padded(a, m_size), m_r2), Padded(b, m_size)); }

    Limbs ModExp(const Limbs& base, Limbs exponent) const {
        Trim(exponent);
        Limbs one(m_size, 0);
        one[0] = 1;
        Limbs x = Product(Padded(base, m_size), m_r2);
        Limbs acc = Product(one, m_r2);
        for (size_t i = exponent.size() * 32; i-- > 0;) {
            acc = Product(acc, acc);
            if ((exponent[i / 32] >> (i % 32)) & 1) acc = Product(acc, x);
        }
        Limbs out = Product(acc, one);
        Trim(out);
        return out;
    }

private:
    Limbs Double(const Limbs& a) const {
        Limbs out(m_size + 1, 0);
        uint32_t carry = 0;
        for (size_t i = 0; i < m_size; ++i) {
            out[i] = (a[i] << 1) | carry;
            carry = a[i] >> 31;
        }
        out[m_size] = carry;
        if (Compare(out, m_n) >= 0) out = Sub(out, m_n);
        return Padded(out, m_size);
    }

    // CIOS Montgomery product a * b / R mod N, for a and b of m_size limbs below N.
    Limbs Product(const Limbs& a, const Limbs& b) const {
        Limbs t(m_size + 2, 0);
        for (size_t i = 0; i < m_size; ++i) {
            uint64_t carry = 0;
            for (size_t j = 0; j < m_size; ++j) {
                uint64_t cell = t[j] + static_cast<uint64_t>(a[j]) * b[i] + carry;
                t[j] = static_cast<uint32_t>(cell);
                carry = cell >> 32;
            }
            uint64_t top = static_cast<uint64_t>(t[m_size]) + carry;
            t[m_size] = static_cast<uint32_t>(top);
            t[m_size + 1] = static_cast<uint32_t>(top >> 32);
            uint32_t m = t[0] * m_n0;
            carry = (t[0] + static_cast<uint64_t>(m) * m_n[0]) >> 32;
            for (size_t j = 1; j < m_size; ++j) {
                uint64_t cell = t[j] + static_cast<uint64_t>(m) * m_n[j] + carry;
                t[j - 1] = static_cast<uint32_t>(cell);
                carry = cell >> 32;
            }
            top = static_cast<uint64_t>(t[m_size]) + carry;
            t[m_size - 1] = static_cast<uint32_t>(top);
            t[m_size] = t[m_size + 1] + static_cast<uint32_t>(top >> 32);
            t[m_size + 1] = 0;
        }
        t.resize(m_size + 1);
        if (Compare(t, m_n) >= 0) t = Sub(t, m_n);
        return Padded(t, m_size);
    }

    Limbs m_n;
    size_t m_size;
    uint32_t m_n0 = 0;
    Limbs m_r2;
};

Bytes Unhex(std::string_view hex) {
    Bytes out;
    auto digit = [](char c) { return c <= '9' ? c - '0' : (c & ~0x20) - 'A' + 10; };
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back(static_cast<char>(digit(hex[i]) * 16 + digit(hex[i + 1])));
    return out;
}

// srptools hashes an int as its bytes without leading zeros, which H(I) and H(N) ^ H(g) go through.
Bytes Minimal(std::string_view bytes) { return ToBytes(FromBytes(bytes)); }

Bytes XorBytes(Bytes a, std::string_view b) {
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) a[i] = static_cast<char>(a[i] ^ b[i]);
    return a;
}

}  // namespace

std::optional<SrpProof> SrpClient(std::string_view secret, std::string_view user, std::string_view pin,
                                  std::string_view salt, std::string_view serverPublic) {
    const Bytes primeBytes = Unhex(kPrimeHex);
    const Limbs prime = FromBytes(primeBytes);
    const Limbs generator{kGenerator};
    const Limbs b = FromBytes(serverPublic);
    if (b.empty() || Compare(b, prime) >= 0 || secret.empty()) return std::nullopt;
    const Montgomery mont(prime);

    const Limbs a = FromBytes(secret);
    const Limbs aPublic = mont.ModExp(generator, a);
    const Bytes aBytes = ToBytes(aPublic);
    const Bytes bBytes = ToBytes(b);

    const Limbs k = FromBytes(Sha512(primeBytes + ToBytes(generator, kPrimeBytes)));
    const Limbs u = FromBytes(Sha512(ToBytes(aPublic, kPrimeBytes) + ToBytes(b, kPrimeBytes)));
    const Limbs x = FromBytes(Sha512(Bytes(salt) + Sha512(Bytes(user) + ":" + Bytes(pin))));

    const Limbs kv = mont.ModMul(k, mont.ModExp(generator, x));
    const Limbs base = Compare(b, kv) >= 0 ? Sub(b, kv) : Add(Sub(prime, kv), b);
    const Limbs exponent = Add(a, Mul(u, x));
    const Bytes premaster = ToBytes(mont.ModExp(base, exponent));

    SrpProof out;
    out.publicKey = aBytes;
    out.sessionKey = Sha512(premaster);
    const Bytes groupHash = Minimal(XorBytes(Sha512(primeBytes), Sha512(Bytes(1, static_cast<char>(kGenerator)))));
    out.proof = Sha512(groupHash + Minimal(Sha512(user)) + Bytes(salt) + aBytes + bBytes + out.sessionKey);
    out.serverProof = Sha512(aBytes + out.proof + out.sessionKey);
    return out;
}

}  // namespace ampify::airplay
