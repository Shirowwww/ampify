// The AirPlay remote's building blocks, against published vectors (RFC 8032, 7748, 8439), vectors made with the
// libraries pyatv runs on (srptools 1.0.1 for SRP, Python's hmac for HKDF-SHA512, plistlib for binary plists), and
// round trips of the codecs.

#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "../../src/core/airplay/crypto.hpp"
#include "../../src/core/airplay/device.hpp"
#include "../../src/core/airplay/hap.hpp"
#include "../../src/core/airplay/mrp.hpp"
#include "../../src/core/airplay/plist.hpp"
#include "../../src/core/airplay/rtsp.hpp"
#include "../../src/core/airplay/srp.hpp"
#include "../../src/core/base/json.hpp"
#include "airplay_support.hpp"
#include "../test.hpp"

using namespace ampify::airplay;
using ampify::test::airplay::H;
using ampify::test::airplay::Hex;

TEST_CASE(AirPlay_Ed25519MatchesRfc8032) {
    Bytes seed = H("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60");
    Bytes publicKey = Ed25519Public(seed);
    CHECK(Hex(publicKey) == "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
    Bytes signature = Ed25519Sign(seed, "");
    CHECK(Hex(signature) ==
          "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");
    CHECK(Ed25519Verify(publicKey, signature, ""));
    CHECK(!Ed25519Verify(publicKey, signature, "x"));
    CHECK(!Ed25519Verify(publicKey, "short", ""));
}

TEST_CASE(AirPlay_X25519MatchesRfc7748) {
    Bytes alice = H("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
    Bytes bob = H("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb");
    CHECK(Hex(X25519Public(alice)) == "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a");
    CHECK(Hex(X25519Public(bob)) == "de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f");
    CHECK(Hex(X25519Shared(alice, X25519Public(bob))) == "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
}

TEST_CASE(AirPlay_ChaChaPolyMatchesRfc8439) {
    Bytes key = H("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
    Bytes nonce = H("070000004041424344454647");
    Bytes aad = H("50515253c0c1c2c3c4c5c6c7");
    std::string plain = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
                        "sunscreen would be it.";
    Bytes sealed = Seal(key, nonce, aad, plain);
    REQUIRE(sealed.size() == plain.size() + 16);
    CHECK(Hex(sealed.substr(0, 16)) == "d31a8d34648e60db7b86afbc53ef7ec2");
    CHECK(Hex(sealed.substr(plain.size() - 2, 2)) == "6116");
    CHECK(Hex(sealed.substr(plain.size())) == "1ae10b594f09e26a7e902ecbd0600691");
    CHECK(Open(key, nonce, aad, sealed) == plain);
    sealed[3] ^= 1;
    CHECK(!Open(key, nonce, aad, sealed));
    CHECK(Hex(CounterNonce(0x0102)) == "000000000201000000000000");
    CHECK(Hex(LabelNonce("PS-Msg05")) == "0000000050532d4d73673035");
}

TEST_CASE(AirPlay_SrpMatchesSrptools) {
    const auto& v = ampify::test::airplay::Vector();
    std::optional<SrpProof> proof = SrpClient(v.a, "Pair-Setup", "3939", v.salt, v.b);
    REQUIRE(proof.has_value());
    CHECK(Hex(proof->publicKey) == Hex(v.expectedA));
    CHECK(Hex(proof->sessionKey) == Hex(v.k));
    CHECK(Hex(proof->proof) ==
          "3b7a96adb8d77cc6a3823b0f9e277933c4bea6d0a3a1f9eb1f38f4d17cd01778ced3d60e4f58e3c6ee630d02c68cb6d017f64c93fa3eaf4aeb60f20aafda81af");
    CHECK(Hex(proof->serverProof) ==
          "cf912186f429d48854e78f43f3ab8705f102717b594ae02aa4cd74f06bbf85e1ecfa3bbe9971dbc345afcdef323c7990e2d5d819f81f6e2f2a88cb159a5b0ee8");
    CHECK(!SrpClient(v.a, "Pair-Setup", "3939", v.salt, Bytes(1, '\0')));
    CHECK(!SrpClient(v.a, "Pair-Setup", "3939", v.salt, Bytes(384, '\xFF')));  // not below N
}

TEST_CASE(AirPlay_HkdfSha512MatchesPythonHmac) {
    CHECK(Hex(Hkdf("Control-Salt", "Control-Write-Encryption-Key", ampify::test::airplay::Vector().k)) ==
          "fd7380dd5af8e75ee53b77241df0e63b8de8e10f8ff02e8ccbad6a776ee32465");
}

TEST_CASE(AirPlay_Tlv8SplitsLongValuesAndRefusesBrokenOnes) {
    Bytes longValue(300, 'x');
    Bytes encoded = EncodeTlv({{tlv::kState, "\x01"}, {tlv::kPublicKey, longValue}});
    CHECK(encoded.size() == 3 + 2 + 255 + 2 + 45);
    CHECK(Hex(encoded.substr(0, 5)) == "060101" "03ff");
    auto decoded = DecodeTlv(encoded);
    REQUIRE(decoded.has_value());
    CHECK((*decoded)[tlv::kPublicKey] == longValue);
    CHECK((*decoded)[tlv::kState] == "\x01");
    CHECK(!DecodeTlv(H("0605aa")));
}

TEST_CASE(AirPlay_HapCipherFramesAndRejectsTampering) {
    Bytes a(32, 'a'), b(32, 'b');
    HapCipher client(a, b), device(b, a);
    std::string message(3000, 'm');
    for (size_t i = 0; i < message.size(); ++i) message[i] = static_cast<char>('a' + i % 26);
    Bytes wire = client.Encrypt(message);
    CHECK(wire.size() == message.size() + 3 * (2 + 16));
    CHECK(Hex(wire.substr(0, 2)) == "0004");
    std::string received;
    for (size_t at = 0; at < wire.size(); at += 700) {
        auto part = device.Decrypt(wire.substr(at, 700));
        REQUIRE(part.has_value());
        received += *part;
    }
    CHECK(received == message);
    Bytes again = client.Encrypt("hello");
    again[5] ^= 1;
    CHECK(!device.Decrypt(again));
}

TEST_CASE(AirPlay_PlistReadsPlistlibOutput) {
    auto setup = DecodePlist(H("62706c6973743030d3010203040506596576656e74506f7274546e616d655773747265616d7311c3516900530061006c006f006e002000e9007400e9a107d208090a0b5864617461506f7274547479706511c3521082080f191e26293c3e434c51540000000000000101000000000000000c00000000000000000000000000000056"));
    REQUIRE(setup.has_value());
    CHECK(setup->Find("eventPort")->integer == 50001);
    CHECK(setup->Find("name")->bytes == "Salon \xC3\xA9t\xC3\xA9");
    const Plist* streams = setup->Find("streams");
    REQUIRE(streams && streams->items.size() == 1);
    CHECK(streams->items[0].Find("dataPort")->integer == 50002);
    CHECK(streams->items[0].Find("type")->integer == 130);
    auto data = DecodePlist(H("62706c6973743030d1010256706172616d73d1030454646174614408041001080b12151a000000000000010100000000000000050000000000000000000000000000001f"));
    REQUIRE(data.has_value());
    CHECK(Hex(data->Find("params")->Find("data")->bytes) == "08041001");
    CHECK(!DecodePlist("bplist00"));
    CHECK(!DecodePlist("not a plist at all, just some text over thirty-two bytes"));
}

namespace {

// A binary plist of these objects (each its marker and what follows), offsets and references on one byte, object 0
// on top: what a device on the network could send.
Bytes MakeBplist(const std::vector<Bytes>& objects) {
    Bytes out = "bplist00";
    std::vector<size_t> offsets;
    for (const Bytes& object : objects) {
        offsets.push_back(out.size());
        out += object;
    }
    const size_t table = out.size();
    for (size_t offset : offsets) out.push_back(static_cast<char>(offset));
    Bytes trailer(32, '\0');
    trailer[6] = 1;  // offset size
    trailer[7] = 1;  // reference size
    trailer[15] = static_cast<char>(objects.size());
    trailer[31] = static_cast<char>(table);
    return out + trailer;
}

}  // namespace

TEST_CASE(AirPlay_PlistRefusesACountPastItsBytes) {
    const Bytes huge("\x13\x80\x00\x00\x00\x00\x00\x00\x01", 9);  // 2^63 + 1, which doubled wraps to 2
    CHECK(!DecodePlist(MakeBplist({Bytes("\x6F", 1) + huge + Bytes("\x00\x41", 2)})));  // UTF-16 text
    CHECK(!DecodePlist(MakeBplist({Bytes("\xDF", 1) + huge + Bytes("\x00\x00", 2)})));  // dictionary
    CHECK(DecodePlist(MakeBplist({Bytes("\x61\x00\x41", 3)}))->bytes == "A");          // the same, read right
}

TEST_CASE(AirPlay_PlistRefusesObjectsThatMultiplyThemselves) {
    // Each array holds the next one twice: 32 levels would read 2^31 integers.
    std::vector<Bytes> objects;
    for (int level = 1; level < 32; ++level) objects.push_back(Bytes("\xA2", 1) + Bytes(2, static_cast<char>(level)));
    objects.push_back(Bytes("\x10\x01", 2));
    CHECK(!DecodePlist(MakeBplist(objects)));
    objects.erase(objects.begin(), objects.begin() + 26);  // five levels, 32 integers: an ordinary plist
    for (int level = 0; level < 5; ++level) objects[level] = Bytes("\xA2", 1) + Bytes(2, static_cast<char>(level + 1));
    std::optional<Plist> small = DecodePlist(MakeBplist(objects));
    REQUIRE(small.has_value());
    CHECK(small->items.size() == 2);
}

TEST_CASE(AirPlay_PlistRoundTripsWhatTheSessionSends) {
    std::vector<Plist> many;
    for (int i = 0; i < 20; ++i) many.push_back(Plist::Int(i * 1000));
    Plist root = Plist::Dict({{"isRemoteControlOnly", Plist::Bool(true)},
                              {"seed", Plist::Int(0x7123456789ABCDEFLL)},
                              {"negative", Plist::Int(-2)},
                              {"name", Plist::String("Pi\xC3\xA8" "ce \xF0\x9F\x8E\xB5")},
                              {"key", Plist::Data(Bytes(40, '\x01'))},
                              {"real", Plist::Real(0.25)},
                              {"many", Plist::Array(many)}});
    auto back = DecodePlist(EncodePlist(root));
    REQUIRE(back.has_value());
    CHECK(back->Find("isRemoteControlOnly")->boolean);
    CHECK(back->Find("seed")->integer == 0x7123456789ABCDEFLL);
    CHECK(back->Find("negative")->integer == -2);
    CHECK(back->Find("name")->bytes == "Pi\xC3\xA8" "ce \xF0\x9F\x8E\xB5");
    CHECK(back->Find("key")->bytes == Bytes(40, '\x01'));
    CHECK(back->Find("real")->real == 0.25);
    CHECK(back->Find("many")->items.size() == 20 && back->Find("many")->items[19].integer == 19000);
}

TEST_CASE(AirPlay_RtspFormatsLikePyatvAndParsesInPieces) {
    Bytes request = FormatRequest("POST", "/feedback", "RTSP/1.0", "AirPlay/550.10", {{"CSeq", "3"}}, "");
    CHECK(request == "POST /feedback RTSP/1.0\r\nUser-Agent: AirPlay/550.10\r\nCSeq: 3\r\n\r\n");
    Bytes withBody = FormatRequest("POST", "/pair-setup", "HTTP/1.1", "", {{"X-Apple-HKP", "4"}}, "ab");
    CHECK(withBody == "POST /pair-setup HTTP/1.1\r\nContent-Length: 2\r\nX-Apple-HKP: 4\r\n\r\nab");

    Bytes buffer = "RTSP/1.0 200 OK\r\nCSeq: 1\r\ncontent-length: 3\r\n\r\nab";
    bool broken = false;
    CHECK(!TakeMessage(buffer, &broken) && !broken);
    buffer += "cRTSP/1.0 470 Connection Authorization Required\r\n\r\n";
    auto first = TakeMessage(buffer, &broken);
    REQUIRE(first.has_value());
    CHECK(first->Status() == 200 && first->body == "abc" && first->Header("CSEQ") == "1");
    auto second = TakeMessage(buffer, &broken);
    CHECK(second && second->Status() == 470 && buffer.empty());
    Bytes bad = "RTSP/1.0 200 OK\r\nContent-Length: x\r\n\r\n";
    CHECK(!TakeMessage(bad, &broken) && broken);
}

TEST_CASE(AirPlay_DataFramesCarryMrpMessages) {
    Bytes payload = WrapMessage("\x08\x0f");
    Bytes wire = EncodeDataFrame({"sync", "comm", 0x100000005ULL, payload});
    CHECK(Hex(wire.substr(0, 32)) == ampify::test::airplay::HexOf(32 + payload.size(), 4) +
                                         "73796e630000000000000000" "636f6d6d" "0000000100000005" "00000000");
    bool broken = false;
    Bytes buffer = wire.substr(0, 40);
    CHECK(!TakeDataFrame(buffer, &broken) && !broken);
    buffer += wire.substr(40) + EncodeDataFrame({"rply", "", 7, {}});
    auto frame = TakeDataFrame(buffer, &broken);
    REQUIRE(frame.has_value());
    CHECK(frame->type == "sync" && frame->command == "comm" && frame->seqno == 0x100000005ULL);
    auto messages = UnwrapMessages(frame->payload);
    CHECK(messages.size() == 1 && messages[0] == "\x08\x0f");
    auto reply = TakeDataFrame(buffer, &broken);
    CHECK(reply && reply->type == "rply" && reply->command.empty() && reply->seqno == 7 && buffer.empty());
    // A message without its length prefix, as ConfigureConnectionMessage comes.
    Bytes bare = EncodePlist(Plist::Dict({{"params", Plist::Dict({{"data", Plist::Data("\x08\x78")}})}}));
    CHECK(UnwrapMessages(bare) == std::vector<Bytes>{"\x08\x78"});
    Bytes huge = H("7fffffff") + Bytes(28, '\0');
    CHECK(!TakeDataFrame(huge, &broken) && broken);
}

TEST_CASE(AirPlay_MrpStateFollowsSetStateUpdatesAndVolume) {
    using namespace ampify::test::airplay;
    MrpState state;
    CHECK(state.Handle(DeviceInfoReply("id-1", "DEVICE-UID", "")) == MrpState::kDeviceInfo);
    CHECK(state.deviceUid() == "DEVICE-UID");
    CHECK(state.Handle(DeviceInfoReply("id-2", "DEVICE-UID", "CLUSTER")) == MrpState::kDeviceInfo);
    CHECK(state.deviceUid() == "CLUSTER");

    std::string identifier;
    CHECK(state.Handle(SetState("Song", "Artist", "Album", 200.0, 1), &identifier) == MrpState::kNowPlaying);
    CHECK(state.now().title == "Song" && state.now().artist == "Artist" && state.now().album == "Album");
    CHECK(state.now().durationSeconds == 200.0 && StateName(state.now()) == "playing");
    CHECK(state.Handle(UpdateTitle("item-1", "Renamed")) == MrpState::kNowPlaying);
    CHECK(state.now().title == "Renamed" && state.now().artist == "Artist");
    CHECK(state.Handle(VolumeChange(0.5f, "OTHER")) == MrpState::kNone);
    CHECK(state.Handle(VolumeChange(0.5f, "CLUSTER")) == MrpState::kVolume);
    CHECK(state.now().volume == 0.5);
    CHECK(NowPlayingJson(state.now(), 0) ==
          R"({"title":"Renamed","artist":"Artist","album":"Album","state":"playing","positionMs":10000,"durationMs":200000,"volume":50})");
    CHECK(state.Handle("\xff\xff") == MrpState::kNone);
}

TEST_CASE(AirPlay_ALiveStreamWithoutALengthStillGivesJson) {
    using namespace ampify::test::airplay;
    const double endless = std::numeric_limits<double>::infinity();
    MrpState state;
    state.Handle(SetState("Radio", "Artist", "Album", endless, 1));
    CHECK(NowPlayingJson(state.now(), 0) ==
          R"({"title":"Radio","artist":"Artist","album":"Album","state":"playing","positionMs":10000,"durationMs":0,"volume":null})");
    CHECK(state.Handle(VolumeChange(std::numeric_limits<float>::quiet_NaN(), "UID")) == MrpState::kNone);
    NowPlaying odd;
    odd.elapsedSeconds = endless;
    odd.volume = endless;
    CHECK(ampify::Json::Parse(NowPlayingJson(odd, 0)).has_value());
}

TEST_CASE(AirPlay_MrpMessagesHaveTheirTypeAndExtension) {
    Bytes command = mrp::SendCommand(mrp::kNextTrack, "ID", "UUID");
    CHECK(Hex(command.substr(0, 2)) == "0801");                   // type 1, SEND_COMMAND_MESSAGE
    CHECK(command.find(H("12024944")) != Bytes::npos);              // identifier "ID"
    CHECK(command.find(H("32020805")) != Bytes::npos);              // field 6: { command: 5 }
    Bytes volume = mrp::SetVolume("UID", 0.5f, "UUID");
    CHECK(Hex(volume.substr(0, 2)) == "0833");                     // type 51
    CHECK(volume.find(H("ba03" "0a" "0d0000003f" "1203554944")) != Bytes::npos);  // field 55: volume, device
    Bytes info = mrp::DeviceInfo("Ampify", "pairing", "ID", "UUID");
    CHECK(Hex(info.substr(0, 2)) == "080f");                       // type 15, extension 20 below
    CHECK(info.find("com.apple.TVRemote") != Bytes::npos && info.find(H("a201")) != Bytes::npos);
}

TEST_CASE(AirPlay_DevicesFromTheirServiceRecords) {
    CHECK(ParseFeatures("0x4A7FCFD5,0xB8174FDE") == 0xB8174FDE4A7FCFD5ULL);
    CHECK(ParseFeatures("0x5A7FFFF7") == 0x5A7FFFF7ULL);
    CHECK(!ParseFeatures("12"));
    CHECK(!ParseFeatures("0x123456789"));
    Device homepod = DeviceFromService("Kitchen", {{"deviceid", "AA:BB:CC:DD:EE:FF"}, {"model", "AudioAccessory5,1"},
                                                   {"features", "0x4A7FCA00,0xBC354BD0"}});
    CHECK(homepod.kind == Device::Kind::HomePod && homepod.id == "AA:BB:CC:DD:EE:FF" && CanControl(homepod) && !NeedsPin(homepod));
    Device oldTv = DeviceFromService("Den", {{"model", "AppleTV5,3"}, {"osvers", "12.4"}});
    CHECK(oldTv.id == "Den" && !CanControl(oldTv));
    Device tv = DeviceFromService("Living room", {{"model", "AppleTV11,1"}, {"osvers", "17.2"}});
    CHECK(CanControl(tv) && NeedsPin(tv));
    CHECK(!CanControl(DeviceFromService("Speaker", {{"model", "Sonos"}})));
    CHECK(DeviceJson(homepod, false) ==
          R"({"id":"AA:BB:CC:DD:EE:FF","name":"Kitchen","kind":"homepod","model":"AudioAccessory5,1","canControl":true,"needsPin":false,"paired":false})");
}
