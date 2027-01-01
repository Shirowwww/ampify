#include "ui_image_load.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <set>
#include <system_error>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.Threading.h>
#include <winrt/Windows.Web.Http.Filters.h>
#include <winrt/Windows.Web.Http.Headers.h>
#include <winrt/Windows.Web.Http.h>

#include "../../core/base/text_util.hpp"
#include "../../core/natives/image_source.hpp"
#include "../xaml/xaml_ending.hpp"

namespace ampify::win {

namespace {

namespace http = winrt::Windows::Web::Http;
namespace streams = winrt::Windows::Storage::Streams;
using winrt::Windows::Foundation::Uri;

// The limits of Ampify.http (src/win/system/win_host.cpp).
constexpr auto kDownloadTimeout = std::chrono::seconds(15);
constexpr std::uint64_t kMaxImageBytes = std::uint64_t{8} << 20;
constexpr int kMaxRedirects = 5;

// One for every image: it keeps its connections, and Windows its HTTP cache. Never destroyed (a static destructor would
// run after Windows' own shut down).
const http::HttpClient& Client() {
    struct Held {
        http::HttpClient client;
    };
    static const Held* held = [] {
        http::Filters::HttpBaseProtocolFilter filter;
        filter.AllowAutoRedirect(false);
        filter.AllowUI(false);  // no sign-in window for a picture
        filter.CookieUsageBehavior(http::Filters::HttpCookieUsageBehavior::NoCookies);
        http::HttpClient client(filter);
        client.DefaultRequestHeaders().UserAgent().TryParseAdd(L"Ampify/0.1");  // as Ampify.http; some sites refuse no name
        return new Held{client};
    }();
    return held->client;
}

// What `content` holds, or null past kMaxImageBytes: an answer may not say how long it is.
winrt::Windows::Foundation::IAsyncOperation<streams::IBuffer> ReadUpToLimit(http::IHttpContent content) {
    auto cancellation = co_await winrt::get_cancellation_token();
    cancellation.enable_propagation();
    constexpr std::uint32_t kPiece = 64 * 1024;
    const streams::IInputStream input = co_await content.ReadAsInputStreamAsync();
    const streams::DataWriter whole;
    while (whole.UnstoredBufferLength() <= kMaxImageBytes) {
        const streams::IBuffer piece = co_await input.ReadAsync(streams::Buffer(kPiece), kPiece, streams::InputStreamOptions::Partial);
        if (piece.Length() == 0) co_return whole.DetachBuffer();
        whole.WriteBuffer(piece);
    }
    co_return nullptr;
}

// The picture's file, or null. Off the interface thread. `refusal` says why when a redirect was not followed.
winrt::Windows::Foundation::IAsyncOperation<streams::IBuffer> Fetch(std::string address, std::shared_ptr<std::string> refusal) {
    auto cancellation = co_await winrt::get_cancellation_token();
    cancellation.enable_propagation();
    for (int hop = 0; hop <= kMaxRedirects; hop++) {
        const http::HttpResponseMessage answer = co_await Client().GetAsync(Uri(winrt::to_hstring(address)),
                                                                            http::HttpCompletionOption::ResponseHeadersRead);
        const auto location = answer.Headers().TryLookup(L"Location");
        ImageStep step = NextImageStep(address, static_cast<int>(answer.StatusCode()),
                                       location ? winrt::to_string(*location) : std::string());
        *refusal = std::move(step.refusal);
        if (!refusal->empty()) co_return nullptr;
        if (!step.address.empty()) {
            address = std::move(step.address);
            continue;
        }
        if (!answer.IsSuccessStatusCode()) co_return nullptr;
        const auto announced = answer.Content().Headers().ContentLength();
        if (announced && announced.Value() > kMaxImageBytes) co_return nullptr;
        co_return co_await ReadUpToLimit(answer.Content());
    }
    co_return nullptr;
}

// Once for each element and site: a list shows many pictures, and shows them again. Interface thread.
void TellRefusal(const std::string& elementId, const std::string& refusal, Journal& journal) {
    constexpr std::size_t kMostTold = 50;
    static auto* told = new std::set<std::string>();
    std::string line = "[" + elementId + "] ui: image not shown, " + refusal;
    if (told->size() < kMostTold && told->insert(line).second) journal.Write(line);
}

// Writes `file` under a name of its own in `folder`. Throws when it cannot.
std::filesystem::path Keep(const streams::IBuffer& file, const std::filesystem::path& folder) {
    static std::once_flag emptied;
    std::call_once(emptied, [&folder] {
        std::error_code failed;
        std::filesystem::remove_all(folder, failed);
    });
    static std::atomic<unsigned> count{0};
    std::filesystem::create_directories(folder);
    const std::filesystem::path path = folder / std::to_string(++count);
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.write(reinterpret_cast<const char*>(file.data()), file.Length());
    return path;
}

void Forget(const std::filesystem::path& file) noexcept {
    std::error_code failed;  // still being read: the next start empties the folder
    if (!file.empty()) std::filesystem::remove(file, failed);
}

winrt::fire_and_forget Download(std::string address, std::weak_ptr<RemotePicture> wanted, std::filesystem::path folder,
                                winrt::Microsoft::UI::Dispatching::DispatcherQueue queue, std::string elementId, Journal* journal) {
    auto refusal = std::make_shared<std::string>();
    std::filesystem::path path;
    try {
        co_await winrt::resume_background();  // what follows then never waits for a window that is closing
        auto fetching = Fetch(std::move(address), refusal);
        auto timeout = winrt::Windows::System::Threading::ThreadPoolTimer::CreateTimer(
            [fetching](auto&&) {
                try {
                    fetching.Cancel();
                } catch (...) {
                    // It ended meanwhile.
                }
            },
            kDownloadTimeout);
        const streams::IBuffer file = co_await fetching;
        timeout.Cancel();
        if (file) path = Keep(file, folder);
    } catch (...) {
        path.clear();  // offline, too slow or not an address: nothing drawn, as with any image that does not load
    }
    TryEnqueueUi(queue, [wanted, path, refusal, elementId, journal]() {
        if (!refusal->empty()) TellRefusal(elementId, *refusal, *journal);
        const WantedPicture picture = wanted.lock();
        if (!picture) return Forget(path);
        picture->file = path;
        if (!path.empty()) picture->bitmap.UriSource(Uri(winrt::to_hstring(FileAddress(PathToUtf8(path)))));
    });
}

}  // namespace

RemotePicture::~RemotePicture() { Forget(file); }

void RemoteImages::Load(const std::string& address, const WantedPicture& wanted, const std::string& elementId) const {
    Download(address, wanted, m_folder, winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread(), elementId,
             m_journal);
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
