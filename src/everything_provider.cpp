#include "everything_provider.hpp"

#include <windows.h>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <sstream>
#include <stdexcept>

namespace dock {
namespace {
// Unicode Query2 wire format from voidtools' Everything SDK (everything_ipc.h).
constexpr DWORD copyDataQuery2W = 18;
constexpr WPARAM isDatabaseLoaded = 401;
constexpr DWORD requestName = 0x00000001;
constexpr DWORD requestPath = 0x00000002;
constexpr DWORD matchPath = 0x00000004;
constexpr DWORD sortNameAscending = 1;
constexpr UINT replyMessage = WM_APP + 61;
constexpr DWORD folderFlag = 0x00000001;
constexpr std::size_t resultLimit = 50;
constexpr wchar_t ipcClass[] = L"WinDock.EverythingReply";
#pragma pack(push, 1)
struct Query2 { DWORD replyWindow, replyMessageId, searchFlags, offset, maxResults, requestFlags, sortType; };
struct Item2 { DWORD flags, dataOffset; };
struct List2 { DWORD totalItems, numItems, offset, requestFlags, sortType; };
#pragma pack(pop)
struct Reply { std::vector<std::byte> bytes; HWND sender = nullptr; bool failed = false; };

HWND FindEverything() {
    // 1.5 alpha/beta uses the named 1.5a instance by default.
    for (const auto* name : {L"EVERYTHING_TASKBAR_NOTIFICATION", L"EVERYTHING_TASKBAR_NOTIFICATION_(1.5a)"})
        if (const auto window = FindWindowW(name, nullptr)) return window;
    return nullptr;
}

LRESULT CALLBACK ReplyProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* reply = reinterpret_cast<Reply*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        reply = static_cast<Reply*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reply));
    }
    if (message == WM_COPYDATA && reply && reinterpret_cast<HWND>(wparam) == reply->sender) {
        const auto* copy = reinterpret_cast<const COPYDATASTRUCT*>(lparam);
        if (copy && copy->dwData == replyMessage && copy->lpData && copy->cbData <= 8 * 1024 * 1024) {
            try {
                const auto* first = static_cast<const std::byte*>(copy->lpData);
                reply->bytes.assign(first, first + copy->cbData);
            } catch (...) { reply->failed = true; }
        }
        return TRUE;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

bool RegisterReplyClass() {
    static std::once_flag once; static bool registered = false;
    std::call_once(once, [] {
        WNDCLASSW type{}; type.lpfnWndProc = ReplyProc; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = ipcClass;
        registered = RegisterClassW(&type) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    });
    return registered;
}

bool ParseReply(const Reply& reply, std::vector<FileSearchResult>& output, std::size_t limit) {
    if (reply.bytes.size() < sizeof(List2)) return false;
    const auto* list = reinterpret_cast<const List2*>(reply.bytes.data());
    const std::size_t itemsBytes = static_cast<std::size_t>(list->numItems) * sizeof(Item2);
    if (sizeof(List2) + itemsBytes > reply.bytes.size() || list->numItems > limit || list->requestFlags != (requestName | requestPath)) return false;
    const auto* items = reinterpret_cast<const Item2*>(reply.bytes.data() + sizeof(List2));
    output.clear(); output.reserve(std::min<std::size_t>(list->numItems, limit));
    for (DWORD i = 0; i < list->numItems && output.size() < limit; ++i) {
        if (items[i].flags & folderFlag) continue;
        const auto offset = static_cast<std::size_t>(items[i].dataOffset);
        if (offset >= reply.bytes.size()) continue;
        auto cursor = offset;
        auto readText = [&](std::wstring& value) {
            if (reply.bytes.size() - cursor < sizeof(DWORD)) return false;
            DWORD length = 0; std::memcpy(&length, reply.bytes.data() + cursor, sizeof(length)); cursor += sizeof(length);
            const auto bytes = static_cast<std::size_t>(length) * sizeof(wchar_t);
            if (length > 32767 || bytes + sizeof(wchar_t) > reply.bytes.size() - cursor) return false;
            value.resize(length); std::memcpy(value.data(), reply.bytes.data() + cursor, bytes);
            wchar_t terminator = 1; std::memcpy(&terminator, reply.bytes.data() + cursor + bytes, sizeof(terminator));
            cursor += bytes + sizeof(wchar_t);
            return terminator == 0 && value.find(L'\0') == std::wstring::npos;
        };
        std::wstring name, path;
        if (!(list->requestFlags & requestName) || !readText(name) || !(list->requestFlags & requestPath) || !readText(path)) continue;
        if (path.empty() || name.empty() || !std::filesystem::path(path).is_absolute()) continue;
        if (path.back() != L'\\') path.push_back(L'\\');
        output.push_back({std::move(path) + name});
    }
    return true;
}

FileSearchStatus QueryFiles(const std::wstring& query, std::vector<FileSearchResult>& output, std::stop_token cancel, std::size_t limit) {
    output.clear();
    if (query.empty() || cancel.stop_requested()) return FileSearchStatus::Idle;
    if (!RegisterReplyClass()) return FileSearchStatus::Failed;
    const HWND everything = FindEverything();
    if (!everything) return FileSearchStatus::Unavailable;
    DWORD_PTR loaded = 0;
    if (!SendMessageTimeoutW(everything, WM_USER, isDatabaseLoaded, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 250, &loaded)) return FileSearchStatus::Timeout;
    if (!loaded) return FileSearchStatus::Indexing;
    if (cancel.stop_requested()) return FileSearchStatus::Idle;
    Reply reply; reply.sender = everything;
    const HWND receiver = CreateWindowExW(0, ipcClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), &reply);
    if (!receiver) return FileSearchStatus::Failed;
    const std::size_t queryBytes = (query.size() + 1) * sizeof(wchar_t);
    std::vector<std::byte> packet(sizeof(Query2) + queryBytes);
    auto* request = reinterpret_cast<Query2*>(packet.data());
    request->replyWindow = static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(receiver)); request->replyMessageId = replyMessage;
    request->searchFlags = matchPath; request->offset = 0; request->maxResults = static_cast<DWORD>(std::min<std::size_t>(limit, 100));
    request->requestFlags = requestName | requestPath; request->sortType = sortNameAscending;
    std::memcpy(packet.data() + sizeof(Query2), query.c_str(), queryBytes);
    COPYDATASTRUCT copy{copyDataQuery2W, static_cast<DWORD>(packet.size()), packet.data()};
    DWORD_PTR accepted = 0;
    const auto sent = SendMessageTimeoutW(everything, WM_COPYDATA, reinterpret_cast<WPARAM>(receiver), reinterpret_cast<LPARAM>(&copy),
        SMTO_ABORTIFHUNG, 250, &accepted);
    const ULONGLONG deadline = GetTickCount64() + 1500;
    while (sent && accepted && !reply.failed && !cancel.stop_requested() && reply.bytes.empty() && GetTickCount64() < deadline) {
        MSG message{}; while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
        if (reply.bytes.empty()) MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    }
    DestroyWindow(receiver);
    if (cancel.stop_requested()) return FileSearchStatus::Idle;
    if (!sent || (accepted && reply.bytes.empty() && !reply.failed)) return FileSearchStatus::Timeout;
    if (!accepted || reply.failed) return FileSearchStatus::Failed;
    return ParseReply(reply, output, limit) ? FileSearchStatus::Ready : FileSearchStatus::Failed;
}
std::wstring LiteralQuery(const std::wstring& query) {
    // Quoted AND terms preserve multiword matching without enabling search operators.
    std::wistringstream input(query);
    std::wstring result = L"file:";
    for (std::wstring word; input >> word;) {
        result += L" \"";
        for (const auto character : word) {
            if (character == L'&') result += L"&#38:";
            else result += character;
        }
        result += L'"';
    }
    return result;
}
FileSearchStatus Query(const std::wstring& query, std::vector<FileSearchResult>& results, std::stop_token cancel) {
    // Windows filenames cannot contain these search metacharacters.
    if (query.find_first_of(L"*?\"|<>\r\n") != std::wstring::npos) return FileSearchStatus::Ready;
    return QueryFiles(LiteralQuery(query), results, cancel, resultLimit);
}
} // namespace

struct EverythingProvider::State {
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::mutex mutex;
    HWND receiver = nullptr;
    UINT message = 0;
    std::uint64_t generation = 0;
    std::wstring query;
    std::stop_source cancel;
    std::shared_ptr<const FileSearchSnapshot> snapshot;
    ~State() { if (wake) CloseHandle(wake); }
};

EverythingProvider::~EverythingProvider() { Stop(); }
void EverythingProvider::Stop() {
    worker_.request_stop();
    if (state_) {
        std::lock_guard lock(state_->mutex);
        state_->receiver = nullptr; state_->cancel.request_stop(); SetEvent(state_->wake);
    }
    // Never wait on another process on the input thread. The bounded IPC worker
    // owns its state and closes its message window before releasing that state.
    if (worker_.joinable()) worker_.detach();
    state_.reset();
}

std::uint64_t EverythingProvider::Search(HWND receiver, UINT message, const std::wstring& query) {
    if (!state_) {
        auto state = std::make_shared<State>();
        if (!state->wake) throw std::runtime_error("Cannot create file search event");
        state_ = state;
        worker_ = std::jthread([state](std::stop_token stop) {
            std::uint64_t processed = 0;
            while (!stop.stop_requested() && WaitForSingleObject(state->wake, INFINITE) == WAIT_OBJECT_0) {
                std::wstring text; std::stop_token cancel; std::uint64_t generation = 0;
                {
                    std::lock_guard lock(state->mutex);
                    if (!state->receiver || stop.stop_requested()) break;
                    if (state->generation == processed) continue;
                    text = state->query; generation = state->generation; cancel = state->cancel.get_token();
                }
                processed = generation;
                auto snapshot = std::make_shared<FileSearchSnapshot>(); snapshot->generation = generation;
                try { snapshot->status = Query(text, snapshot->results, cancel); }
                catch (...) { snapshot->status = FileSearchStatus::Failed; }
                std::lock_guard lock(state->mutex);
                if (state->receiver && !cancel.stop_requested() && generation == state->generation) {
                    state->snapshot = std::move(snapshot);
                    PostMessageW(state->receiver, state->message, 0, 0);
                }
            }
        });
    }
    std::lock_guard lock(state_->mutex);
    state_->cancel.request_stop(); state_->cancel = std::stop_source{};
    state_->receiver = receiver; state_->message = message; state_->query = query;
    state_->generation = ++generation_; state_->snapshot.reset();
    SetEvent(state_->wake);
    return generation_;
}
std::shared_ptr<const FileSearchSnapshot> EverythingProvider::Snapshot() {
    if (!state_) return {};
    std::lock_guard lock(state_->mutex);
    return state_->snapshot;
}
} // namespace dock
