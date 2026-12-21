#include "airplay_service.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windns.h>
#include <bcrypt.h>

#include <atomic>
#include <chrono>
#include <optional>
#include <thread>

#include "../../core/airplay/device.hpp"
#include "../../core/airplay/session.hpp"
#include "../../core/base/json.hpp"
#include "../../core/base/text_util.hpp"
#include "win_common.hpp"

namespace ampify::win {

using airplay::Bytes;
using airplay::Channel;

namespace {

constexpr wchar_t kServiceType[] = L"_airplay._tcp.local";
constexpr char kServiceSuffix[] = "._airplay._tcp";
constexpr int kConnectTimeoutMs = 3000;
constexpr long kPollMicroseconds = 200 * 1000;
constexpr double kPinWaitSeconds = 120;
constexpr size_t kReadChunk = 64 * 1024;

Bytes SecureRandom(size_t size) {
    Bytes out(size, '\0');
    NTSTATUS status = BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(out.data()), static_cast<ULONG>(size),
                                      BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    return status == 0 ? out : Bytes{};  // an empty secret makes the pairing fail, never run on zeros
}

double NowSeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

double UnixSeconds() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

SOCKET ConnectTo(const std::string& host, uint16_t port, std::string* error) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* list = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &list) != 0) {
        *error = "cannot find the device's address";
        return INVALID_SOCKET;
    }
    SOCKET found = INVALID_SOCKET;
    for (addrinfo* at = list; at && found == INVALID_SOCKET; at = at->ai_next) {
        SOCKET s = socket(at->ai_family, at->ai_socktype, at->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        u_long nonBlocking = 1;
        ioctlsocket(s, FIONBIO, &nonBlocking);
        connect(s, at->ai_addr, static_cast<int>(at->ai_addrlen));
        fd_set writable, failed;
        FD_ZERO(&writable);
        FD_ZERO(&failed);
        FD_SET(s, &writable);
        FD_SET(s, &failed);
        timeval timeout{kConnectTimeoutMs / 1000, 0};
        int socketError = 0;
        int size = sizeof(socketError);
        bool ok = select(0, nullptr, &writable, &failed, &timeout) == 1 && FD_ISSET(s, &writable) &&
                  getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&socketError), &size) == 0 && socketError == 0;
        nonBlocking = 0;
        ioctlsocket(s, FIONBIO, &nonBlocking);
        BOOL noDelay = TRUE;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));
        if (ok) found = s;
        else closesocket(s);
    }
    freeaddrinfo(list);
    if (found == INVALID_SOCKET) *error = "the device did not accept the connection";
    return found;
}

std::string LocalAddress(SOCKET s) {
    sockaddr_storage address{};
    int size = sizeof(address);
    char text[INET6_ADDRSTRLEN] = {};
    if (getsockname(s, reinterpret_cast<sockaddr*>(&address), &size) != 0) return "0.0.0.0";
    void* raw = address.ss_family == AF_INET6 ? static_cast<void*>(&reinterpret_cast<sockaddr_in6*>(&address)->sin6_addr)
                                              : static_cast<void*>(&reinterpret_cast<sockaddr_in*>(&address)->sin_addr);
    inet_ntop(address.ss_family, raw, text, sizeof(text));
    return text;
}

std::string EventJson(const char* type, const std::string& deviceId, std::initializer_list<std::pair<const char*, Json>> fields) {
    Json out(Json::Object{});
    out.Set("type", Json(type));
    out.Set("device", Json(deviceId));
    for (const auto& [key, value] : fields) out.Set(key, value);
    return out.Dump();
}

}  // namespace

// ---- Discovery: DNS-SD callbacks run on system threads and only fill this table.

struct AirPlayService::Discovery {
    std::mutex mutex;
    std::map<std::string, airplay::Device> devices;  // by id
    size_t version = 0;                               // grows on each change
    DNS_SERVICE_CANCEL cancel{};
};

namespace {

std::string InstanceName(PCWSTR fullName) {
    std::string name = ToUtf8(fullName);
    return name.substr(0, name.find(kServiceSuffix));
}

void Forget(AirPlayService::Discovery& discovery, PCWSTR fullName) {
    const std::string name = InstanceName(fullName);
    std::lock_guard<std::mutex> guard(discovery.mutex);
    if (std::erase_if(discovery.devices, [&](const auto& entry) { return entry.second.name == name; }) > 0) {
        ++discovery.version;
    }
}

VOID WINAPI OnResolved(DWORD status, PVOID context, PDNS_SERVICE_INSTANCE instance) {
    auto* discovery = static_cast<AirPlayService::Discovery*>(context);
    if (status == ERROR_SUCCESS && instance && instance->pszInstanceName) {
        std::map<std::string, std::string> txt;
        for (DWORD i = 0; i < instance->dwPropertyCount; ++i) {
            txt[ToUtf8(instance->keys[i] ? instance->keys[i] : L"")] = ToUtf8(instance->values[i] ? instance->values[i] : L"");
        }
        airplay::Device device = airplay::DeviceFromService(InstanceName(instance->pszInstanceName), txt);
        device.port = instance->wPort;
        if (instance->ip4Address) {
            in_addr address{};
            address.s_addr = *instance->ip4Address;
            char text[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &address, text, sizeof(text));
            device.address = text;
        } else if (instance->pszHostName) {
            device.address = ToUtf8(instance->pszHostName);
        }
        std::lock_guard<std::mutex> guard(discovery->mutex);
        discovery->devices[device.id] = device;
        ++discovery->version;
    }
    if (instance) DnsServiceFreeInstance(instance);
}

VOID WINAPI OnBrowsed(DWORD status, PVOID context, PDNS_RECORD records) {
    if (status == ERROR_SUCCESS) {
        for (auto* record = reinterpret_cast<DNS_RECORDW*>(records); record; record = record->pNext) {
            if (record->wType != DNS_TYPE_PTR || !record->Data.PTR.pNameHost) continue;
            if (record->dwTtl == 0) {  // a goodbye: the device left the network
                Forget(*static_cast<AirPlayService::Discovery*>(context), record->Data.PTR.pNameHost);
                continue;
            }
            DNS_SERVICE_RESOLVE_REQUEST request{};
            request.Version = DNS_QUERY_REQUEST_VERSION1;
            request.QueryName = record->Data.PTR.pNameHost;
            request.pResolveCompletionCallback = OnResolved;
            request.pQueryContext = context;
            DNS_SERVICE_CANCEL cancel{};
            DnsServiceResolve(&request, &cancel);
        }
    }
    if (records) DnsRecordListFree(records, DnsFreeRecordList);
}

}  // namespace

// ---- Link: one worker thread, one Session (remote) or Pairer (Apple TV PIN), its sockets.

class AirPlayService::Link final : public airplay::SessionHost {
public:
    using Sink = std::function<void(Event)>;

    Link(std::string elementId, airplay::Device device, std::optional<airplay::Credentials> credentials, bool pairing,
         uint64_t serial, Sink sink)
        : m_elementId(std::move(elementId)), m_device(std::move(device)), m_credentials(std::move(credentials)),
          m_pairing(pairing), m_serial(serial), m_sink(std::move(sink)) {
        m_thread = std::thread([this] { Run(); });
    }

    ~Link() override {
        m_stop = true;
        if (m_thread.joinable()) m_thread.join();
    }

    void RequestStop() { m_stop = true; }
    uint64_t serial() const { return m_serial; }
    bool finished() const { return m_finished; }
    bool ready() const { return m_ready; }

    void Post(std::function<void()> task) {
        std::lock_guard<std::mutex> guard(m_tasksMutex);
        m_tasks.push_back(std::move(task));
    }
    void SubmitPin(const std::string& pin) {
        Post([this, pin] { if (m_pairer) m_pairer->SubmitPin(pin); });
    }
    void Command(airplay::mrp::Command command) {
        Post([this, command] { if (m_session) m_session->Command(command); });
    }
    void Volume(double percent) {
        Post([this, percent] { if (m_session) m_session->SetVolume(percent / 100.0); });
    }

    void Send(Channel channel, const Bytes& bytes) override {
        SOCKET s = m_sockets[static_cast<int>(channel)];
        for (size_t at = 0; at < bytes.size();) {
            int sent = s == INVALID_SOCKET ? -1 : send(s, bytes.data() + at, static_cast<int>(bytes.size() - at), 0);
            if (sent <= 0) return Fail("the connection to the device broke");
            at += static_cast<size_t>(sent);
        }
    }
    void Open(Channel channel, uint16_t port) override { m_opens.emplace_back(channel, port); }

private:
    void Run() {
        WSADATA data;
        bool winsock = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        std::string error = winsock ? "" : "Winsock not available";
        SOCKET control = winsock ? ConnectTo(m_device.address, m_device.port, &error) : INVALID_SOCKET;
        if (control == INVALID_SOCKET) {
            Emit(m_pairing ? "pairing" : "connection", m_pairing ? "step" : "state", "failed", error);
        } else {
            m_sockets[static_cast<int>(Channel::Control)] = control;
            Begin(LocalAddress(control));
            while (!m_stop && Step()) {
            }
        }
        for (SOCKET& s : m_sockets) {
            if (s != INVALID_SOCKET) closesocket(s);
            s = INVALID_SOCKET;
        }
        if (winsock) WSACleanup();
        m_ready = false;
        m_finished = true;
    }

    void Begin(const std::string& localIp) {
        m_startedAt = NowSeconds();
        if (m_pairing) {
            m_pairer = std::make_unique<airplay::Pairer>(SecureRandom, *this);
            m_pairer->Start();
            return;
        }
        m_session = std::make_unique<airplay::Session>(m_credentials, airplay::SessionIdentity{"Ampify", localIp, SecureRandom}, *this);
        m_session->Start();
    }

    // One turn of the loop: read, open what the session asked, run the posted tasks, report. False once over.
    bool Step() {
        Poll();
        auto opens = std::move(m_opens);
        m_opens.clear();
        for (const auto& [channel, port] : opens) {
            std::string error;
            SOCKET s = ConnectTo(m_device.address, port, &error);
            if (s == INVALID_SOCKET) {
                Fail(error);
                break;
            }
            m_sockets[static_cast<int>(channel)] = s;
            m_session->Opened(channel);
        }
        std::vector<std::function<void()>> tasks;
        {
            std::lock_guard<std::mutex> guard(m_tasksMutex);
            tasks.swap(m_tasks);
        }
        for (auto& task : tasks) task();
        return m_pairing ? ReportPairing() : ReportSession();
    }

    void Poll() {
        fd_set readable;
        FD_ZERO(&readable);
        for (SOCKET s : m_sockets) {
            if (s != INVALID_SOCKET) FD_SET(s, &readable);
        }
        timeval timeout{0, kPollMicroseconds};
        if (select(0, &readable, nullptr, nullptr, &timeout) <= 0) return;
        char buffer[kReadChunk];
        for (int i = 0; i < 3; ++i) {
            SOCKET s = m_sockets[i];
            if (s == INVALID_SOCKET || !FD_ISSET(s, &readable)) continue;
            int size = recv(s, buffer, sizeof(buffer), 0);
            if (size <= 0) return Fail("the device closed the connection");
            std::string_view bytes(buffer, static_cast<size_t>(size));
            if (m_pairer) m_pairer->Received(bytes);
            else m_session->Received(static_cast<Channel>(i), bytes);
        }
    }

    void Fail(const std::string& error) {
        if (m_session) m_session->Fail(error);
        else if (m_error.empty()) m_error = error;
    }

    bool ReportSession() {
        if (m_session->failed()) {
            Emit("connection", "state", "failed", m_session->error());
            return false;
        }
        m_session->Tick(NowSeconds());
        if (m_session->ready() && !m_ready) {
            m_ready = true;
            Emit("connection", "state", "connected", "");
        }
        if (m_session->TakeChanged()) {
            std::string now = airplay::NowPlayingJson(m_session->nowPlaying(), UnixSeconds());
            Event event{m_elementId, EventJson("nowPlaying", m_device.id, {{"nowPlaying", *Json::Parse(now)}}), m_device.id};
            event.nowPlaying = now;
            m_sink(std::move(event));
        }
        return true;
    }

    bool ReportPairing() {
        if (m_pairer->failed() || !m_error.empty() || NowSeconds() - m_startedAt > kPinWaitSeconds) {
            std::string error = !m_error.empty() ? m_error : m_pairer->failed() ? m_pairer->error() : "no PIN came in time";
            Emit("pairing", "step", "failed", error);
            return false;
        }
        if (m_pairer->waitingForPin() && !m_pinAsked) {
            m_pinAsked = true;
            Emit("pairing", "step", "pin", "");
        }
        if (!m_pairer->done()) return true;
        Event event{m_elementId, EventJson("pairing", m_device.id, {{"step", Json("done")}}), m_device.id};
        event.credentials = m_pairer->credentials().ToText();
        m_sink(std::move(event));
        return false;
    }

    void Emit(const char* type, const char* key, const char* value, const std::string& error) {
        std::initializer_list<std::pair<const char*, Json>> fields = {{key, Json(value)}, {"error", Json(error)}};
        m_sink(Event{m_elementId, EventJson(type, m_device.id, fields), m_device.id});
    }

    std::string m_elementId;
    airplay::Device m_device;
    std::optional<airplay::Credentials> m_credentials;
    bool m_pairing;
    uint64_t m_serial;
    Sink m_sink;  // stamps each event with m_serial
    std::thread m_thread;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_finished{false};
    std::atomic<bool> m_ready{false};
    std::mutex m_tasksMutex;
    std::vector<std::function<void()>> m_tasks;
    SOCKET m_sockets[3] = {INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET};
    std::vector<std::pair<Channel, uint16_t>> m_opens;
    std::unique_ptr<airplay::Session> m_session;
    std::unique_ptr<airplay::Pairer> m_pairer;
    std::string m_error;
    double m_startedAt = 0;
    bool m_pinAsked = false;
};

// ---- The service, on the JavaScript thread.

AirPlayService::AirPlayService(std::filesystem::path pairingsFile) : m_pairingsFile(std::move(pairingsFile)) {}

AirPlayService::~AirPlayService() {
    m_links.clear();
    m_pairings.clear();
    m_closing.clear();
    if (m_discovery) DnsServiceBrowseCancel(&m_discovery->cancel);
}

std::string AirPlayService::AirPlayScan(const std::string& elementId) {
    m_scanners.insert(elementId);
    if (!m_discovery) {
        // shortcut: never freed, a DNS-SD callback may still be on its way after the cancel; one per process.
        m_discovery = new Discovery();
        DNS_SERVICE_BROWSE_REQUEST request{};
        request.Version = DNS_QUERY_REQUEST_VERSION1;
        request.QueryName = kServiceType;
        request.pBrowseCallback = OnBrowsed;
        request.pQueryContext = m_discovery;
        DnsServiceBrowse(&request, &m_discovery->cancel);
    }
    return DevicesJson();
}

std::map<std::string, std::string> AirPlayService::Pairings() const {
    std::map<std::string, std::string> out;
    std::optional<std::string> text = ReadWholeFile(m_pairingsFile);
    std::optional<Json> root = text ? Json::Parse(*text) : std::nullopt;
    const Json::Object* object = root ? root->AsObject() : nullptr;
    for (const auto& [id, value] : object ? *object : Json::Object{}) {
        if (const std::string* credentials = value.AsString()) out[id] = *credentials;
    }
    return out;
}

void AirPlayService::StoreCredentials(const std::string& deviceId, const std::string& text) {
    Json root(Json::Object{});
    for (const auto& [id, credentials] : Pairings()) root.Set(id, Json(credentials));
    root.Set(deviceId, Json(text));
    WriteFileAtomically(m_pairingsFile, root.Dump());
}

std::optional<airplay::Device> AirPlayService::FindDevice(const std::string& deviceId) {
    if (!m_discovery) return std::nullopt;
    std::lock_guard<std::mutex> guard(m_discovery->mutex);
    auto found = m_discovery->devices.find(deviceId);
    if (found == m_discovery->devices.end()) return std::nullopt;
    return found->second;
}

std::string AirPlayService::DevicesJson() {
    std::map<std::string, std::string> pairings = Pairings();
    std::string out = "[";
    if (m_discovery) {
        std::lock_guard<std::mutex> guard(m_discovery->mutex);
        for (const auto& [id, device] : m_discovery->devices) {
            if (out.size() > 1) out += ",";
            out += airplay::DeviceJson(device, pairings.count(id) > 0);
        }
    }
    return out + "]";
}

std::function<void(AirPlayService::Event)> AirPlayService::MakeSink(uint64_t link) {
    m_liveLinks.insert(link);
    return [mutex = m_eventsMutex, events = m_events, link](Event event) {
        event.link = link;
        std::lock_guard<std::mutex> guard(*mutex);
        events->push_back(std::move(event));
    };
}

void AirPlayService::Close(std::map<std::string, std::unique_ptr<Link>>& links, const std::string& elementId) {
    auto found = links.find(elementId);
    if (found == links.end()) return;
    found->second->RequestStop();
    m_liveLinks.erase(found->second->serial());
    m_closing.push_back(std::move(found->second));  // joined in Pump once its thread is over
    links.erase(found);
}

bool AirPlayService::AirPlayPair(const std::string& elementId, const std::string& deviceId, const std::string& pin) {
    if (!pin.empty()) {
        auto found = m_pairings.find(elementId);
        if (found == m_pairings.end() || found->second->finished()) return false;
        found->second->SubmitPin(pin);
        return true;
    }
    std::optional<airplay::Device> device = FindDevice(deviceId);
    if (!device || !airplay::NeedsPin(*device)) return false;
    Close(m_pairings, elementId);
    const uint64_t link = ++m_lastLink;
    m_pairings[elementId] = std::make_unique<Link>(elementId, *device, std::nullopt, true, link, MakeSink(link));
    return true;
}

bool AirPlayService::AirPlayConnect(const std::string& elementId, const std::string& deviceId) {
    std::optional<airplay::Device> device = FindDevice(deviceId);
    if (!device || !airplay::CanControl(*device)) return false;
    std::optional<airplay::Credentials> credentials;
    if (airplay::NeedsPin(*device)) {
        std::map<std::string, std::string> pairings = Pairings();
        auto found = pairings.find(deviceId);
        credentials = found == pairings.end() ? std::nullopt : airplay::Credentials::FromText(found->second);
        if (!credentials) return false;  // pair first
    }
    Close(m_links, elementId);
    m_nowPlaying.erase(elementId);
    const uint64_t link = ++m_lastLink;
    m_links[elementId] = std::make_unique<Link>(elementId, *device, credentials, false, link, MakeSink(link));
    return true;
}

void AirPlayService::AirPlayDisconnect(const std::string& elementId) {
    Close(m_links, elementId);
    Close(m_pairings, elementId);
    m_nowPlaying.erase(elementId);
}

void AirPlayService::AirPlayStop(const std::string& elementId) {
    AirPlayDisconnect(elementId);
    m_scanners.erase(elementId);
}

bool AirPlayService::AirPlayCommand(const std::string& elementId, const std::string& command, double value) {
    auto found = m_links.find(elementId);
    if (found == m_links.end() || !found->second->ready()) return false;
    Link& link = *found->second;
    if (command == "volume") link.Volume(value);
    else if (command == "play") link.Command(airplay::mrp::kPlay);
    else if (command == "pause") link.Command(airplay::mrp::kPause);
    else if (command == "playPause") link.Command(airplay::mrp::kTogglePlayPause);
    else if (command == "next") link.Command(airplay::mrp::kNextTrack);
    else if (command == "previous") link.Command(airplay::mrp::kPreviousTrack);
    else return false;
    return true;
}

std::string AirPlayService::AirPlayNowPlaying(const std::string& elementId) {
    auto found = m_nowPlaying.find(elementId);
    return found == m_nowPlaying.end() ? "null" : found->second;
}

void AirPlayService::Pump(const Emit& emit) {
    std::erase_if(m_closing, [](const std::unique_ptr<Link>& link) { return link->finished(); });
    if (m_discovery && !m_scanners.empty()) {
        size_t version = 0;
        {
            std::lock_guard<std::mutex> guard(m_discovery->mutex);
            version = m_discovery->version;
        }
        if (version != m_devicesSeen) {
            m_devicesSeen = version;
            std::string devices = DevicesJson();
            for (const std::string& id : m_scanners) {
                emit("{\"to\":" + Json::Quote(id) + ",\"type\":\"devices\",\"devices\":" + devices + "}");
            }
        }
    }
    std::vector<Event> events;
    {
        std::lock_guard<std::mutex> guard(*m_eventsMutex);
        events.swap(*m_events);
    }
    for (Event& event : events) {
        if (!event.credentials.empty()) StoreCredentials(event.deviceId, event.credentials);  // a pairing made holds
        if (!m_liveLinks.count(event.link)) continue;  // sent before its link was closed: about a device left
        if (!event.nowPlaying.empty()) m_nowPlaying[event.elementId] = event.nowPlaying;
        emit("{\"to\":" + Json::Quote(event.elementId) + "," + event.json.substr(1));
    }
}

}  // namespace ampify::win
