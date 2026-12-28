#pragma once

// The interface trees an element gives, for the natives of Ampify.ui and of Ampify.React.

#include <optional>
#include <set>
#include <string>

#include "../api/bridge.hpp"
#include "../ui/ui_model.hpp"

namespace ampify::natives {

struct UiTreeBridge : ScriptBridge {
    // Parses the tree that the element built with JSON.stringify, and checks its shape. On failure, `failure`
    // holds the exception to return. An attribute no node reads is no failure, older elements have some: the journal
    // names it once, so that a slip of the pen is not looked for on screen.
    static std::optional<Json> TreeOf(JSContext* ctx, const std::string& text, JSValue* failure) {
        std::string error;
        std::optional<Json> tree = Json::Parse(text, &error);
        if (!tree || !ValidateTree(*tree, &error)) {
            *failure = Throw(ctx, "TypeError", "interface refused: " + error);
            return std::nullopt;
        }
        ScriptExtension* ext = Owner(ctx);
        std::set<std::string>& named = State<NamedAttributes>(ext).names;
        for (const std::string& name : UnknownAttributes(*tree)) {
            if (named.size() >= kMostNamed || !named.insert(name).second) continue;
            JournalOf(ext).Write("[" + ext->id() + "] ui: unknown attribute, ignored: " + name);
        }
        return tree;
    }

private:
    static constexpr std::size_t kMostNamed = 20;  // for an element that makes names up as it goes
    struct NamedAttributes {
        std::set<std::string> names;
    };
};

}  // namespace ampify::natives
