#include "discord_ipc.hpp"

#include <algorithm>
#include <chrono>
#include <vector>

namespace ampify::win {

namespace {

constexpr DWORD kAnswerTimeoutMs = 3000;

// One read or write on the pipe. A Discord that hangs reads nothing: once the pipe is full, a plain WriteFile would
// wait as long as it lives, and so would whoever waits for the worker.
class PipeCall {
public:
    PipeCall() { m_overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr); }
    ~PipeCall() {
        if (m_overlapped.hEvent) CloseHandle(m_overlapped.hEvent);
    }
    PipeCall(const PipeCall&) = delete;
    PipeCall& operator=(const PipeCall&) = delete;

    OVERLAPPED* Get() { return &m_overlapped; }

    // Whether what `started` tells of ended well within kAnswerTimeoutMs, with the bytes moved.
    bool End(HANDLE pipe, BOOL started, DWORD& moved) {
        if (!started && GetLastError() != ERROR_IO_PENDING) return false;
        if (WaitForSingleObject(m_overlapped.hEvent, kAnswerTimeoutMs) != WAIT_OBJECT_0) CancelIoEx(pipe, &m_overlapped);
        return GetOverlappedResult(pipe, &m_overlapped, &moved, TRUE) != 0;  // a cancelled call has to end too
    }

private:
    OVERLAPPED m_overlapped{};
};

}  // namespace

DiscordIpc::DiscordIpc(Journal& journal, std::wstring pipeBase, std::chrono::milliseconds minGap,
                       std::chrono::milliseconds lookEvery)
    : m_journal(journal), m_pipeBase(std::move(pipeBase)), m_minGap(minGap), m_lookEvery(lookEvery) {
    m_thread = std::thread([this] { Run(); });
}

DiscordIpc::~DiscordIpc() {
    {
        std::lock_guard<std::mutex> guard(m_mutex);
        m_stop = true;
    }
    m_wake.notify_all();
    if (m_thread.joinable()) m_thread.join();
}

void DiscordIpc::Set(const std::string& clientId, std::optional<discord::Activity> activity) {
    {
        std::lock_guard<std::mutex> guard(m_mutex);
        if (!clientId.empty()) m_clientId = clientId;
        m_activity = std::move(activity);
        m_dirty = true;
    }
    m_wake.notify_all();
}

int DiscordIpc::accepted() const {
    std::lock_guard<std::mutex> guard(m_mutex);
    return m_accepted;
}

void DiscordIpc::Run() {
    bool retry = false;
    while (true) {
        std::string clientId;
        std::optional<discord::Activity> activity;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            auto ready = [this] { return m_stop || m_dirty; };
            if (retry) {
                m_wake.wait_for(lock, m_lookEvery, ready);
            } else if (m_pipe != INVALID_HANDLE_VALUE && m_activity) {
                // A Discord that restarts knows nothing of the song: shown again without waiting for the next one.
                if (!m_wake.wait_for(lock, m_lookEvery, ready)) {
                    lock.unlock();
                    if (StillThere()) continue;
                    Disconnect();
                    lock.lock();
                }
            } else {
                m_wake.wait(lock, ready);
            }
            if (m_stop) break;
            // Too soon after the last update: wait, then take whatever is latest by then.
            if (m_lastSent && std::chrono::steady_clock::now() < *m_lastSent + m_minGap) {
                m_wake.wait_until(lock, *m_lastSent + m_minGap, [this] { return m_stop; });
                if (m_stop) break;
            }
            clientId = m_clientId;
            activity = m_activity;
            m_dirty = false;
        }
        retry = false;
        if (clientId.empty()) continue;

        if (m_pipe != INVALID_HANDLE_VALUE && m_connectedClient != clientId) Disconnect();
        if (m_pipe == INVALID_HANDLE_VALUE) {
            if (!activity) continue;  // nothing shown, nothing to clear
            if (!Connect(clientId)) {
                if (!m_warnedUnavailable) m_journal.Write(i18n::Text("discord.unavailable"));
                m_warnedUnavailable = true;
                retry = true;
                continue;
            }
            m_warnedUnavailable = false;
            m_journal.Write(i18n::Text("discord.connected"));
        }

        std::string nonce = std::to_string(++m_nonce);
        if (!Write(discord::Opcode::Frame, discord::SetActivityJson(GetCurrentProcessId(), activity, nonce))) {
            Disconnect();
            retry = activity.has_value();
            continue;
        }
        m_lastSent = std::chrono::steady_clock::now();
        // Discord answers each command with the same nonce. Other frames (events) are skipped.
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kAnswerTimeoutMs);
        while (std::chrono::steady_clock::now() < deadline) {
            std::optional<discord::Frame> frame = Read(kAnswerTimeoutMs);
            if (!frame) break;
            if (std::optional<std::string> error = discord::ErrorOf(*frame)) {
                m_journal.Write(i18n::Text("discord.error", {{"error", *error}}));
                if (frame->opcode == discord::Opcode::Close) Disconnect();
                break;
            }
            std::optional<Json> answer = Json::Parse(frame->json);
            const Json* answerNonce = answer ? answer->Find("nonce") : nullptr;
            if (answerNonce && answerNonce->AsString() && *answerNonce->AsString() == nonce) {
                std::lock_guard<std::mutex> guard(m_mutex);
                m_accepted++;
                break;
            }
        }
    }
    Disconnect();
}

bool DiscordIpc::Connect(const std::string& clientId) {
    for (int index = 0; index < 10; index++) {
        std::wstring name = m_pipeBase + std::to_wstring(index);
        HANDLE pipe = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OVERLAPPED, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) continue;
        m_pipe = pipe;
        m_reader = discord::FrameReader();
        if (Write(discord::Opcode::Handshake, discord::HandshakeJson(clientId))) {
            std::optional<discord::Frame> frame = Read(kAnswerTimeoutMs);
            if (frame && discord::IsReady(*frame)) {
                m_connectedClient = clientId;
                return true;
            }
            if (frame) {
                if (std::optional<std::string> error = discord::ErrorOf(*frame)) {
                    m_journal.Write(i18n::Text("discord.error", {{"error", *error}}));
                }
            }
        }
        Disconnect();
    }
    return false;
}

void DiscordIpc::Disconnect() {
    if (m_pipe != INVALID_HANDLE_VALUE) CloseHandle(m_pipe);
    m_pipe = INVALID_HANDLE_VALUE;
    m_connectedClient.clear();
}

bool DiscordIpc::StillThere() {
    while (Read(0)) {
    }
    return PeekNamedPipe(m_pipe, nullptr, 0, nullptr, nullptr, nullptr) != 0;
}

bool DiscordIpc::Write(discord::Opcode opcode, const std::string& json) {
    std::string bytes = discord::EncodeFrame(opcode, json);
    size_t sent = 0;
    while (sent < bytes.size()) {
        DWORD written = 0;
        PipeCall call;
        const BOOL started =
            WriteFile(m_pipe, bytes.data() + sent, static_cast<DWORD>(bytes.size() - sent), nullptr, call.Get());
        if (!call.End(m_pipe, started, written)) return false;
        sent += written;
    }
    return true;
}

std::optional<discord::Frame> DiscordIpc::Read(DWORD timeoutMs) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    std::vector<char> chunk(4096);
    while (true) {
        if (std::optional<discord::Frame> frame = m_reader.Next()) {
            if (frame->opcode == discord::Opcode::Ping) {
                if (!Write(discord::Opcode::Pong, frame->json)) return std::nullopt;
                continue;
            }
            return frame;
        }
        if (m_reader.failed()) return std::nullopt;
        // Polled, so that a silent Discord cannot hold the worker forever.
        DWORD available = 0;
        if (!PeekNamedPipe(m_pipe, nullptr, 0, nullptr, &available, nullptr)) return std::nullopt;
        if (available == 0) {
            if (std::chrono::steady_clock::now() >= deadline) return std::nullopt;
            Sleep(10);
            continue;
        }
        DWORD read = 0;
        DWORD want = std::min<DWORD>(available, static_cast<DWORD>(chunk.size()));
        PipeCall call;
        const BOOL started = ReadFile(m_pipe, chunk.data(), want, nullptr, call.Get());
        if (!call.End(m_pipe, started, read) || read == 0) return std::nullopt;
        m_reader.Feed(std::string_view(chunk.data(), read));
    }
}

}  // namespace ampify::win
