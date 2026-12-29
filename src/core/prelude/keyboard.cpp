// Module keyboard: Ampify.keyboard, global shortcuts. Natives: src/core/natives/keyboard.cpp. The texts of
// the shortcuts are read in src/core/base/shortcut.cpp, as the settings' and the Windows host's.

namespace ampify::prelude {

extern const char kKeyboard[];
const char kKeyboard[] = R"AMPIFYJS(
  // "ctrl+alt+l" becomes "Ctrl+Alt+L", and "control+right" becomes "Ctrl+Right": the same shortcut always has the same
  // name. A RangeError when it is not a shortcut.
  const normalizeCombo = (input) => native.normalizeShortcut(text(input));

  const keyHandlers = new Map();

  Ampify.keyboard = {
    bind(combo, fn) {
      if (typeof fn !== "function") throw new TypeError("keyboard.bind expects a function");
      const normalized = normalizeCombo(combo);
      if (!native.bindKey(normalized)) throw new Error("shortcut not available: " + normalized);
      keyHandlers.set(normalized, fn);
      return normalized;
    },
    // Lets go of a shortcut this element bound, so that a later bind (or another program) can take it. False when
    // the element had not bound it.
    unbind(combo) {
      const normalized = normalizeCombo(combo);
      if (!keyHandlers.has(normalized)) return false;
      native.unbindKey(normalized);
      keyHandlers.delete(normalized);
      return true;
    },
    // The shortcut as Ampify writes it, or null when it is not one. No permission: it binds nothing.
    normalize(combo) {
      try {
        return normalizeCombo(combo);
      } catch (error) {
        return null;
      }
    },
  };

  dispatch.key = (combo) => {
    const fn = keyHandlers.get(combo);
    if (fn) runGuarded("shortcut " + combo, fn, []);
  };
)AMPIFYJS";

}  // namespace ampify::prelude
