// The AirPlay remote's pairing and session, played against a device simulated from pyatv's side of each step: the
// device computes what pyatv's fake device (tests/fake_device/airplay.py) would, from the same secrets.

#include <string>
#include <utility>
#include <vector>

#include "../../src/core/airplay/hap.hpp"
#include "../../src/core/airplay/pairing.hpp"
#include "../../src/core/airplay/plist.hpp"
#include "../../src/core/airplay/session.hpp"
#include "airplay_support.hpp"
#include "../test.hpp"

using namespace ampify::airplay;
using ampify::test::airplay::H;
using ampify::test::airplay::Hex;

namespace {

// Bytes 01, 02, ... on every call: the SRP secret a is then the one of the srptools vector.
Bytes Counting(size_t size) {
    Bytes out;
    for (size_t i = 0; i < size; ++i) out.push_back(static_cast<char>(i + 1));
    return out;
}

struct FakeHost : SessionHost {
    std::vector<std::pair<Channel, Bytes>> sent;
    std::vector<std::pair<Channel, uint16_t>> opened;

    void Send(Channel channel, const Bytes& bytes) override { sent.emplace_back(channel, bytes); }
    void Open(Channel channel, uint16_t port) override { opened.emplace_back(channel, port); }

    Bytes Take(Channel channel) {
        Bytes out;
        std::vector<std::pair<Channel, Bytes>> rest;
        for (auto& item : sent) {
            if (item.first == channel) out += item.second;
            else rest.push_back(std::move(item));
        }
        sent = std::move(rest);
        return out;
    }
};

Bytes Reply(int code, const Bytes& body, std::string_view protocol = "HTTP/1.1") {
    return FormatResponse(protocol, code, code == 200 ? "OK" : "Error", {{"Content-Length", std::to_string(body.size())}}) + body;
}

HttpMessage Parse(Bytes bytes) {
    bool broken = false;
    std::optional<HttpMessage> message = TakeMessage(bytes, &broken);
    REQUIRE(message.has_value());
    return *message;
}

// The device's end of an encrypted channel: its output is our input.
struct DeviceChannel {
    HapCipher cipher;
    DeviceChannel(const Bytes& secret, std::string_view salt, std::string_view ourOutput, std::string_view ourInput)
        : cipher(Hkdf(salt, ourInput, secret), Hkdf(salt, ourOutput, secret)) {}

    Bytes Read(const Bytes& wire) {
        std::optional<Bytes> plain = cipher.Decrypt(wire);
        REQUIRE(plain.has_value());
        return *plain;
    }
};

std::string FirstMessageId(const Bytes& frameBytes) {
    Bytes buffer = frameBytes;
    bool broken = false;
    std::optional<DataFrame> frame = TakeDataFrame(buffer, &broken);
    REQUIRE(frame.has_value());
    std::vector<Bytes> messages = UnwrapMessages(frame->payload);
    REQUIRE(!messages.empty());
    std::string identifier;
    MrpState().Handle(messages[0], &identifier);
    return identifier;
}

}  // namespace

TEST_CASE(AirPlay_TransientSessionReachesMrpAndControls) {
    const auto& v = ampify::test::airplay::Vector();
    FakeHost host;
    Session session(std::nullopt, {"Ampify", "192.168.1.10", Counting}, host);
    session.Start();
    HttpMessage pinStart = Parse(host.Take(Channel::Control));
    CHECK(pinStart.firstLine == "POST /pair-pin-start HTTP/1.1" && pinStart.Header("X-Apple-HKP") == "4");

    session.Received(Channel::Control, Reply(200, ""));
    CHECK(Hex(Parse(host.Take(Channel::Control)).body) == "000100060101130110");  // method 0, state 1, transient
    session.Received(Channel::Control, Reply(200, EncodeTlv({{tlv::kState, "\x02"}, {tlv::kSalt, v.salt}, {tlv::kPublicKey, v.b}})));
    auto m3 = DecodeTlv(Parse(host.Take(Channel::Control)).body);
    REQUIRE(m3.has_value());
    CHECK((*m3)[tlv::kPublicKey] == v.expectedA);
    session.Received(Channel::Control, Reply(200, EncodeTlv({{tlv::kState, "\x04"}})));

    DeviceChannel control(v.k, "Control-Salt", "Control-Write-Encryption-Key", "Control-Read-Encryption-Key");
    HttpMessage setup = Parse(control.Read(host.Take(Channel::Control)));
    CHECK(setup.firstLine.rfind("SETUP rtsp://192.168.1.10/", 0) == 0 && setup.Header("CSeq") == "0");
    auto info = DecodePlist(setup.body);
    REQUIRE(info.has_value());
    CHECK(info->Find("isRemoteControlOnly")->boolean && info->Find("name")->bytes == "Ampify");
    session.Received(Channel::Control, control.cipher.Encrypt(Reply(200, EncodePlist(Plist::Dict({{"eventPort", Plist::Int(7001)}})), "RTSP/1.0")));
    REQUIRE(host.opened.size() == 1 && host.opened[0] == std::make_pair(Channel::Events, uint16_t{7001}));

    session.Opened(Channel::Events);
    CHECK(Parse(control.Read(host.Take(Channel::Control))).firstLine.rfind("RECORD ", 0) == 0);
    DeviceChannel events(v.k, "Events-Salt", "Events-Read-Encryption-Key", "Events-Write-Encryption-Key");
    session.Received(Channel::Events, events.cipher.Encrypt("POST /command RTSP/1.0\r\nCSeq: 9\r\n\r\n"));
    HttpMessage ack = Parse(events.Read(host.Take(Channel::Events)));
    CHECK(ack.Status() == 200 && ack.Header("CSeq") == "9");

    session.Received(Channel::Control, control.cipher.Encrypt(Reply(200, "", "RTSP/1.0")));
    auto streams = DecodePlist(Parse(control.Read(host.Take(Channel::Control))).body);
    REQUIRE(streams.has_value());
    const Plist& stream = streams->Find("streams")->items.at(0);
    CHECK(stream.Find("type")->integer == 130 && stream.Find("controlType")->integer == 2);
    std::string seed = std::to_string(stream.Find("seed")->integer);
    Plist dataPort = Plist::Dict({{"streams", Plist::Array({Plist::Dict({{"dataPort", Plist::Int(7002)}})})}});
    session.Received(Channel::Control, control.cipher.Encrypt(Reply(200, EncodePlist(dataPort), "RTSP/1.0")));
    REQUIRE(host.opened.size() == 2 && host.opened[1].second == 7002);

    session.Opened(Channel::Data);
    DeviceChannel data(v.k, "DataStream-Salt" + seed, "DataStream-Output-Encryption-Key", "DataStream-Input-Encryption-Key");
    std::string deviceInfoId = FirstMessageId(data.Read(host.Take(Channel::Data)));
    CHECK(!session.ready() && !deviceInfoId.empty());
    auto deviceSays = [&](const Bytes& message) {
        session.Received(Channel::Data, data.cipher.Encrypt(EncodeDataFrame({"sync", "comm", 42, WrapMessage(message)})));
    };
    deviceSays(ampify::test::airplay::DeviceInfoReply(deviceInfoId, "UID", ""));
    CHECK(session.ready());
    Bytes afterInfo = data.Read(host.Take(Channel::Data));
    bool broken = false;
    auto reply = TakeDataFrame(afterInfo, &broken);
    CHECK(reply && reply->type == "rply" && reply->seqno == 42);
    int followUps = 0;
    while (TakeDataFrame(afterInfo, &broken)) ++followUps;
    CHECK(followUps == 3);  // SET_CONNECTION_STATE, CLIENT_UPDATES_CONFIG, GET_KEYBOARD_SESSION

    CHECK(session.Command(mrp::kPause));
    CHECK(data.Read(host.Take(Channel::Data)).find(H("32020802")) != Bytes::npos);
    CHECK(session.SetVolume(0.3));
    host.Take(Channel::Data);
    session.TakeChanged();
    deviceSays(ampify::test::airplay::SetState("Song", "Artist", "Album", 180, 2));
    CHECK(session.TakeChanged() && !session.TakeChanged());
    CHECK(session.nowPlaying().title == "Song" && StateName(session.nowPlaying()) == "paused");

    session.Tick(100.0);
    CHECK(Parse(control.Read(host.Take(Channel::Control))).firstLine == "POST /feedback RTSP/1.0");
    session.Tick(101.0);
    CHECK(host.Take(Channel::Control).empty());
    session.Received(Channel::Control, control.cipher.Encrypt(Reply(200, "", "RTSP/1.0")));
    CHECK(!session.failed());
}

TEST_CASE(AirPlay_SessionFailsOnRefusalsAndSilence) {
    FakeHost host;
    Session refused(std::nullopt, {"Ampify", "10.0.0.2", Counting}, host);
    refused.Start();
    refused.Received(Channel::Control, Reply(403, ""));
    CHECK(refused.failed() && !refused.error().empty());

    Session silent(std::nullopt, {"Ampify", "10.0.0.2", Counting}, host);
    silent.Start();
    silent.Tick(10.0);
    silent.Tick(24.0);
    CHECK(!silent.failed());
    silent.Tick(25.5);
    CHECK(silent.failed());
    CHECK(!silent.Command(mrp::kPlay));
}

TEST_CASE(AirPlay_PinPairSetupGivesCredentials) {
    const auto& v = ampify::test::airplay::Vector();
    FakeHost host;
    Pairer pairer(Counting, host);
    pairer.Start();
    CHECK(Parse(host.Take(Channel::Control)).Header("X-Apple-HKP") == "3");
    pairer.Received(Reply(200, ""));
    CHECK(Hex(Parse(host.Take(Channel::Control)).body) == "000100060101");
    pairer.Received(Reply(200, EncodeTlv({{tlv::kState, "\x02"}, {tlv::kSalt, v.salt}, {tlv::kPublicKey, v.b}})));
    CHECK(pairer.waitingForPin() && host.sent.empty());
    CHECK(pairer.SubmitPin("3939"));
    CHECK((*DecodeTlv(Parse(host.Take(Channel::Control)).body))[tlv::kPublicKey] == v.expectedA);
    pairer.Received(Reply(200, EncodeTlv({{tlv::kState, "\x04"}})));

    // M5: the device opens it and checks our signature, then answers M6 with its own key.
    Bytes key = Hkdf("Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info", v.k);
    auto m5 = DecodeTlv(Parse(host.Take(Channel::Control)).body);
    REQUIRE(m5.has_value());
    auto opened = Open(key, LabelNonce("PS-Msg05"), "", (*m5)[tlv::kEncryptedData]);
    REQUIRE(opened.has_value());
    auto ours = *DecodeTlv(*opened);
    Bytes signKey = Hkdf("Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info", v.k);
    CHECK(Ed25519Verify(ours[tlv::kPublicKey], ours[tlv::kSignature], signKey + ours[tlv::kIdentifier] + ours[tlv::kPublicKey]));
    CHECK(ours[tlv::kIdentifier].size() == 36);
    Bytes deviceKey = Ed25519Public(Bytes(32, '\x44'));
    Bytes m6 = Seal(key, LabelNonce("PS-Msg06"), "", EncodeTlv({{tlv::kIdentifier, "ATV-ID"}, {tlv::kPublicKey, deviceKey}}));
    pairer.Received(Reply(200, EncodeTlv({{tlv::kState, "\x06"}, {tlv::kEncryptedData, m6}})));
    REQUIRE(pairer.done());
    CHECK(pairer.credentials().ltpk == deviceKey && pairer.credentials().atvId == "ATV-ID");
    CHECK(pairer.credentials().clientId == ours[tlv::kIdentifier]);
    auto stored = Credentials::FromText(pairer.credentials().ToText());
    REQUIRE(stored.has_value());
    CHECK(stored->ltsk == pairer.credentials().ltsk && stored->clientId == pairer.credentials().clientId);
    CHECK(!Credentials::FromText("aa:bb") && !Credentials::FromText("zz:00:00:00"));
}

TEST_CASE(AirPlay_PinPairSetupReportsAWrongPin) {
    const auto& v = ampify::test::airplay::Vector();
    FakeHost host;
    Pairer pairer(Counting, host);
    pairer.Start();
    pairer.Received(Reply(200, ""));
    pairer.Received(Reply(200, EncodeTlv({{tlv::kState, "\x02"}, {tlv::kSalt, v.salt}, {tlv::kPublicKey, v.b}})));
    pairer.SubmitPin("1234");
    pairer.Received(Reply(200, EncodeTlv({{tlv::kState, "\x04"}, {tlv::kError, "\x02"}})));
    CHECK(pairer.failed() && pairer.error() == "wrong PIN");
    CHECK(!pairer.SubmitPin("3939"));
}

TEST_CASE(AirPlay_PairVerifyChecksTheDeviceAndProvesUs) {
    Bytes deviceSeed(32, '\x11'), deviceSecret(32, '\x22'), ourSeed(32, '\x33');
    Credentials credentials{Ed25519Public(deviceSeed), ourSeed, "ATV-ID", "client-id"};
    PairVerify verify(credentials, Counting);
    auto m1 = DecodeTlv(verify.Begin().body);
    REQUIRE(m1.has_value());
    Bytes ourPublic = (*m1)[tlv::kPublicKey];
    Bytes devicePublic = X25519Public(deviceSecret);
    Bytes shared = X25519Shared(deviceSecret, ourPublic);
    Bytes key = Hkdf("Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info", shared);
    auto m2For = [&](const Bytes& identifier) {
        Bytes signature = Ed25519Sign(deviceSeed, devicePublic + identifier + ourPublic);
        Bytes sealed = Seal(key, LabelNonce("PV-Msg02"), "", EncodeTlv({{tlv::kIdentifier, identifier}, {tlv::kSignature, signature}}));
        return Parse(Reply(200, EncodeTlv({{tlv::kState, "\x02"}, {tlv::kPublicKey, devicePublic}, {tlv::kEncryptedData, sealed}})));
    };

    std::optional<PairingRequest> m3 = verify.Answer(m2For("ATV-ID"));
    REQUIRE(m3.has_value());
    auto proof = Open(key, LabelNonce("PV-Msg03"), "", (*DecodeTlv(m3->body))[tlv::kEncryptedData]);
    REQUIRE(proof.has_value());
    auto items = *DecodeTlv(*proof);
    CHECK(items[tlv::kIdentifier] == "client-id");
    CHECK(Ed25519Verify(Ed25519Public(ourSeed), items[tlv::kSignature], ourPublic + Bytes("client-id") + devicePublic));
    CHECK(!verify.Answer(Parse(Reply(200, EncodeTlv({{tlv::kState, "\x04"}})))));
    CHECK(verify.step() == PairVerify::Step::Done && verify.secret() == shared);

    PairVerify impostor(credentials, Counting);
    impostor.Begin();
    CHECK(!impostor.Answer(m2For("OTHER")) && impostor.step() == PairVerify::Step::Failed);
    PairVerify unpaired(credentials, Counting);
    unpaired.Begin();
    CHECK(!unpaired.Answer(Parse(Reply(470, ""))) && unpaired.error() == "the device asks to be paired first");
}
