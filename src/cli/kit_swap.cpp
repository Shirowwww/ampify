#include "kit_swap.hpp"

#include <chrono>
#include <system_error>
#include <thread>

#include "../core/base/text_util.hpp"
#include "../core/kit/saved_data.hpp"
#include "backup.hpp"
#include "internal.hpp"

namespace ampify {

namespace {

constexpr int kRenameTries = 20;
constexpr std::chrono::milliseconds kRenamePause{10};

// "extensions\demo" with ".incoming" becomes "extensions\.demo.incoming": the dot keeps it out of the kernel's lists.
std::filesystem::path Beside(const std::filesystem::path& place, const std::string& ending) {
    return place.parent_path() / Utf8ToPath("." + PathToUtf8(place.filename()) + ending);
}

bool IsThere(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::symlink_status(path, ec));
}

}  // namespace

bool RenameSoon(const std::filesystem::path& from, const std::filesystem::path& to) {
    for (int tries = 1;; tries++) {
        std::error_code ec;
        std::filesystem::rename(from, to, ec);
        if (!ec) return true;
        if (tries == kRenameTries) return false;
        std::this_thread::sleep_for(kRenamePause);
    }
}

KitSwap::~KitSwap() {
    for (const Step& step : m_steps) {
        if (!step.staged.empty()) cli::RemoveQuietly(step.staged);
    }
}

void KitSwap::AddStep(const std::filesystem::path& destination, const std::filesystem::path& staged) {
    m_steps.push_back({destination, staged, Beside(destination, ".previous")});
}

bool KitSwap::Put(const std::filesystem::path& source, const std::filesystem::path& destination, std::string& error) {
    const std::filesystem::path staged = Beside(destination, ".incoming");
    cli::RemoveQuietly(staged);
    AddStep(destination, staged);
    return CopyTree(source, staged, error);
}

bool KitSwap::PutText(const std::string& text, const std::filesystem::path& destination, std::string& error) {
    const std::filesystem::path staged = Beside(destination, ".incoming");
    AddStep(destination, staged);
    return WriteTextFile(staged, text, error);
}

void KitSwap::Remove(const std::filesystem::path& destination) {
    if (IsThere(destination)) AddStep(destination, {});
}

bool KitSwap::Make(Step& step, std::string& error) {
    if (IsThere(step.destination)) {
        // Only now: without `destination`, an earlier swap was cut short and `previous` is the last copy.
        cli::RemoveQuietly(step.previous);
        step.moved = RenameSoon(step.destination, step.previous);
        if (!step.moved) {
            error = "in use by another program: " + PathToUtf8(step.destination);
            return false;
        }
    }
    if (step.staged.empty()) return true;
    step.placed = RenameSoon(step.staged, step.destination);
    if (!step.placed) error = "cannot write: " + PathToUtf8(step.destination);
    return step.placed;
}

void KitSwap::PutBack(std::string& error) {
    for (auto step = m_steps.rbegin(); step != m_steps.rend(); ++step) {
        if (step->placed && !RenameSoon(step->destination, step->staged)) m_halfway = true;
        if (step->moved && !RenameSoon(step->previous, step->destination)) {
            m_halfway = true;
            error += " (the version before is in " + PathToUtf8(step->previous) + ")";
        }
    }
}

bool KitSwap::Commit(const std::function<bool(std::string& error)>& last, std::string& error) {
    bool made = true;
    for (Step& step : m_steps) {
        made = Make(step, error);
        if (!made) break;
    }
    if (!made || !last(error)) {
        PutBack(error);
        return false;
    }
    for (const Step& step : m_steps) {
        if (step.moved) cli::RemoveQuietly(step.previous);
    }
    return true;
}

std::string KitSwap::WhatIsLeft(std::string_view backup) const {
    return m_halfway ? ". " + std::string(kBackedUpAs) + std::string(backup) + "." : ". Nothing was changed.";
}

}  // namespace ampify
