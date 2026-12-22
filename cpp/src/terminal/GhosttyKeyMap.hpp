#pragma once

#include "GhosttyHandle.hpp"

#include "qbytearray.h"
#include "qnamespace.h"
#include "qstring.h"

#include <cstdint>

namespace loaf::terminal {

    [[nodiscard]] GhosttyKey         mapQtKeyToGhostty(int qtKey, Qt::KeyboardModifiers mods) noexcept;
    [[nodiscard]] GhosttyMods        mapQtModsToGhostty(Qt::KeyboardModifiers mods) noexcept;
    [[nodiscard]] GhosttyMouseButton mapQtMouseButtonToGhostty(int qtButton) noexcept;

    [[nodiscard]] QByteArray         encodeGhosttyKey(SGhosttyTerminalState& state, int qtKey, Qt::KeyboardModifiers mods, const QString& text, bool isPress, bool isRepeat);
    [[nodiscard]] QByteArray         encodeGhosttyMouse(SGhosttyTerminalState& state, int action, int qtButton, Qt::KeyboardModifiers mods, float xPx, float yPx, uint32_t screenW,
                                                        uint32_t screenH, uint32_t cellW, uint32_t cellH, bool anyButtonPressed);
    [[nodiscard]] QByteArray         encodeGhosttyPaste(const QString& text, bool bracketed);

} // namespace loaf::terminal
